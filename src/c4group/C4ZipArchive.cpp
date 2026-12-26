/*
 * OpenClonk, http://www.openclonk.org
 *
 * Distributed under the terms of the ISC license; see accompanying file
 * "COPYING" for details.
 */

/* Random-access ZIP archive reader and canonical deterministic ZIP writer for C4Group */

#include "C4Include.h"
#include "c4group/C4ZipArchive.h"
#include "c4group/C4Group.h"
#include "platform/StdFile.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstring>
#include <limits>
#include <unordered_set>
#include <zlib.h>

#ifdef _WIN32
#include "platform/C4windowswrapper.h"
#else
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace
{
	constexpr uint32_t kSigLocalFileHeader = 0x04034b50u;
	constexpr uint32_t kSigCentralDirHeader = 0x02014b50u;
	constexpr uint32_t kSigEOCD = 0x06054b50u;
	constexpr uint32_t kSigZip64EOCD = 0x06064b50u;
	constexpr uint32_t kSigZip64Locator = 0x07064b50u;

	constexpr uint16_t kMethodStore = 0;
	constexpr uint16_t kMethodDeflate = 8;

	constexpr int kDeflateLevel = 6;

	constexpr uint16_t kFlagUtf8 = 0x0800u;
	constexpr uint16_t kCanonicalDosTime = 0x0000u; // 00:00:00
	constexpr uint16_t kCanonicalDosDate = 0x0021u; // 1980-01-01
	constexpr uint16_t kExtraIdAlign = 0x434fu;     // 'OC' private extra field for 4-byte STORE alignment
	constexpr uint64_t kMaxCentralDirBytes = 256ull * 1024ull * 1024ull;
	constexpr uint64_t kMaxEntryUncompressedBytes = 512ull * 1024ull * 1024ull;
	constexpr uint64_t kMaxDeflateRatio = 1032ull;  // Theoretical max deflate expansion ratio

	// Sample for recognizing our own compressor, see C4ZipArchive::CheckCanCopyDeflated
	constexpr uint64_t kProbeMinEntryBytes = 16ull * 1024ull;
	constexpr uint64_t kProbeMaxEntryBytes = 64ull * 1024ull;
	constexpr uint64_t kProbeTotalBytes = 256ull * 1024ull;

	struct FileStamp
	{
		uint64_t size = 0;
		uint64_t mtime = 0;
		uint64_t mtime_ns = 0;
		uint64_t dev = 0;
		uint64_t ino = 0;
		bool operator==(const FileStamp &o) const
		{
			return size == o.size && mtime == o.mtime && mtime_ns == o.mtime_ns && dev == o.dev && ino == o.ino;
		}
	};

	bool GetFileStamp(const char *path, FileStamp &out)
	{
#ifdef _WIN32
		WIN32_FILE_ATTRIBUTE_DATA fad{};
		if (!GetFileAttributesExW(GetWideChar(path), GetFileExInfoStandard, &fad)) return false;
		if (fad.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) return false;
		out.size = (static_cast<uint64_t>(fad.nFileSizeHigh) << 32) | fad.nFileSizeLow;
		out.mtime = (static_cast<uint64_t>(fad.ftLastWriteTime.dwHighDateTime) << 32) | fad.ftLastWriteTime.dwLowDateTime;
		return true;
#else
		struct stat st{};
		if (stat(path, &st) != 0 || S_ISDIR(st.st_mode)) return false;
		out.size = static_cast<uint64_t>(st.st_size);
		out.mtime = static_cast<uint64_t>(st.st_mtime);
#if defined(__APPLE__)
		out.mtime_ns = static_cast<uint64_t>(st.st_mtimespec.tv_nsec);
#elif defined(__linux__) || defined(_POSIX_C_SOURCE)
		out.mtime_ns = static_cast<uint64_t>(st.st_mtim.tv_nsec);
#endif
		out.dev = static_cast<uint64_t>(st.st_dev);
		out.ino = static_cast<uint64_t>(st.st_ino);
		return true;
#endif
	}

	std::string NormalizeCachePath(const char *path)
	{
		if (!path || !*path) return {};
		std::string out(path);
		std::replace(out.begin(), out.end(), '\\', '/');
		while (out.size() > 1 && out.back() == '/') out.pop_back();
#ifdef _WIN32
		for (char &c : out)
		{
			if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
		}
#endif
		return out;
	}

	struct CachedZipEntry
	{
		// weak_ptr so the OS file handle / memory mapping is released immediately when the last C4Group closes
		std::weak_ptr<C4ZipArchive> archive;
		FileStamp stamp;
	};

	struct ZipArchiveCache
	{
		std::mutex mutex;
		std::unordered_map<std::string, CachedZipEntry> entries;
	};

	ZipArchiveCache &GetZipCache()
	{
		static ZipArchiveCache cache;
		return cache;
	}

	constexpr uint16_t ReadU16LE(const uint8_t *p)
	{
		return static_cast<uint16_t>(p[0]) | (static_cast<uint16_t>(p[1]) << 8);
	}

	constexpr uint32_t ReadU32LE(const uint8_t *p)
	{
		return static_cast<uint32_t>(p[0])
			| (static_cast<uint32_t>(p[1]) << 8)
			| (static_cast<uint32_t>(p[2]) << 16)
			| (static_cast<uint32_t>(p[3]) << 24);
	}

	constexpr uint64_t ReadU64LE(const uint8_t *p)
	{
		return static_cast<uint64_t>(ReadU32LE(p))
			| (static_cast<uint64_t>(ReadU32LE(p + 4)) << 32);
	}

	void WriteU16LE(uint8_t *p, uint16_t v)
	{
		p[0] = static_cast<uint8_t>(v & 0xffu);
		p[1] = static_cast<uint8_t>((v >> 8) & 0xffu);
	}

	void WriteU32LE(uint8_t *p, uint32_t v)
	{
		p[0] = static_cast<uint8_t>(v & 0xffu);
		p[1] = static_cast<uint8_t>((v >> 8) & 0xffu);
		p[2] = static_cast<uint8_t>((v >> 16) & 0xffu);
		p[3] = static_cast<uint8_t>((v >> 24) & 0xffu);
	}

	void WriteU64LE(uint8_t *p, uint64_t v)
	{
		WriteU32LE(p, static_cast<uint32_t>(v & 0xffffffffu));
		WriteU32LE(p + 4, static_cast<uint32_t>((v >> 32) & 0xffffffffu));
	}

	FILE *OpenFileRead(const char *path)
	{
#ifdef _WIN32
		return _wfopen(GetWideChar(path), L"rb");
#else
		return std::fopen(path, "rb");
#endif
	}

	FILE *OpenFileWrite(const char *path)
	{
#ifdef _WIN32
		return _wfopen(GetWideChar(path), L"wb");
#else
		return std::fopen(path, "wb");
#endif
	}

	bool SeekFile64(FILE *fp, uint64_t offset, int origin)
	{
#ifdef _WIN32
		return _fseeki64(fp, static_cast<__int64>(offset), origin) == 0;
#else
		return fseeko(fp, static_cast<off_t>(offset), origin) == 0;
#endif
	}

	bool GetFileSize64(FILE *fp, uint64_t &size_out)
	{
#ifdef _WIN32
		if (_fseeki64(fp, 0, SEEK_END) != 0) return false;
		__int64 pos = _ftelli64(fp);
		if (pos < 0) return false;
		size_out = static_cast<uint64_t>(pos);
		return _fseeki64(fp, 0, SEEK_SET) == 0;
#else
		if (fseeko(fp, 0, SEEK_END) != 0) return false;
		off_t pos = ftello(fp);
		if (pos < 0) return false;
		size_out = static_cast<uint64_t>(pos);
		return fseeko(fp, 0, SEEK_SET) == 0;
#endif
	}

	std::string AsciiLower(std::string_view sv)
	{
		std::string out;
		out.reserve(sv.size());
		for (unsigned char c : sv)
		{
			if (c >= 'A' && c <= 'Z')
				out.push_back(static_cast<char>(c - 'A' + 'a'));
			else
				out.push_back(static_cast<char>(c));
		}
		return out;
	}

	bool ReadEntireDiskFile(const char *path, std::vector<uint8_t> &out, std::string *error)
	{
		FILE *fp = OpenFileRead(path);
		if (!fp)
		{
			if (error) *error = std::string("Cannot open file for reading: ") + path;
			return false;
		}
		uint64_t sz = 0;
		if (!GetFileSize64(fp, sz))
		{
			std::fclose(fp);
			if (error) *error = std::string("Cannot determine file size: ") + path;
			return false;
		}
		if (sz > static_cast<uint64_t>(std::numeric_limits<size_t>::max()))
		{
			std::fclose(fp);
			if (error) *error = std::string("File too large: ") + path;
			return false;
		}
		out.resize(static_cast<size_t>(sz));
		if (sz > 0)
		{
			size_t got = std::fread(out.data(), 1, static_cast<size_t>(sz), fp);
			if (got != static_cast<size_t>(sz))
			{
				std::fclose(fp);
				out.clear();
				if (error) *error = std::string("Short read on file: ") + path;
				return false;
			}
		}
		std::fclose(fp);
		return true;
	}

	uint32_t ComputeCrc32(const uint8_t *data, size_t size)
	{
		uLong crc = crc32(0L, Z_NULL, 0);
		size_t offset = 0;
		while (offset < size)
		{
			const uInt chunk = static_cast<uInt>(std::min<size_t>(size - offset, 0x40000000u));
			crc = crc32(crc, data + offset, chunk);
			offset += chunk;
		}
		return static_cast<uint32_t>(crc);
	}

	bool DeflateRaw(const uint8_t *src, size_t src_size, std::vector<uint8_t> &dst, int level)
	{
		z_stream zs{};
		if (deflateInit2(&zs, level, Z_DEFLATED, -MAX_WBITS, 8, Z_DEFAULT_STRATEGY) != Z_OK)
		{
			return false;
		}

		dst.clear();
		// Upper bound for deflated data + small margin.
		size_t bound = static_cast<size_t>(deflateBound(&zs, static_cast<uLong>(std::min<size_t>(src_size, 0x40000000u))));
		if (src_size > 0x40000000u)
		{
			bound = src_size + (src_size >> 3) + 64;
		}
		dst.resize(std::max<size_t>(bound, 64));

		size_t in_pos = 0;
		size_t out_pos = 0;
		int ret = Z_OK;
		while (ret != Z_STREAM_END)
		{
			if (zs.avail_in == 0 && in_pos < src_size)
			{
				const uInt chunk = static_cast<uInt>(std::min<size_t>(src_size - in_pos, 0x40000000u));
				zs.next_in = const_cast<Bytef *>(reinterpret_cast<const Bytef *>(src + in_pos));
				zs.avail_in = chunk;
				in_pos += chunk;
			}
			if (zs.avail_out == 0)
			{
				if (out_pos == dst.size())
				{
					dst.resize(dst.size() + std::max<size_t>(dst.size() / 2, 4096));
				}
				const uInt avail = static_cast<uInt>(std::min<size_t>(dst.size() - out_pos, 0x40000000u));
				zs.next_out = reinterpret_cast<Bytef *>(dst.data() + out_pos);
				zs.avail_out = avail;
			}

			const int flush = (in_pos == src_size) ? Z_FINISH : Z_NO_FLUSH;
			const uInt before_out = zs.avail_out;
			ret = deflate(&zs, flush);
			out_pos += (before_out - zs.avail_out);
			if (ret != Z_OK && ret != Z_STREAM_END && ret != Z_BUF_ERROR)
			{
				deflateEnd(&zs);
				dst.clear();
				return false;
			}
		}

		deflateEnd(&zs);
		dst.resize(out_pos);
		return true;
	}

	bool InflateRaw(const uint8_t *src, size_t src_size, uint64_t expected_size, std::vector<uint8_t> &dst, size_t &src_used)
	{
		if (expected_size > static_cast<uint64_t>(std::numeric_limits<size_t>::max()))
		{
			return false;
		}
		z_stream zs{};
		if (inflateInit2(&zs, -MAX_WBITS) != Z_OK)
		{
			return false;
		}

		dst.resize(static_cast<size_t>(expected_size));
		size_t in_pos = 0;
		size_t out_pos = 0;
		int ret = Z_OK;
		while (ret != Z_STREAM_END)
		{
			if (zs.avail_in == 0 && in_pos < src_size)
			{
				const uInt chunk = static_cast<uInt>(std::min<size_t>(src_size - in_pos, 0x40000000u));
				zs.next_in = const_cast<Bytef *>(reinterpret_cast<const Bytef *>(src + in_pos));
				zs.avail_in = chunk;
				in_pos += chunk;
			}
			if (zs.avail_out == 0)
			{
				if (out_pos < dst.size())
				{
					const uInt avail = static_cast<uInt>(std::min<size_t>(dst.size() - out_pos, 0x40000000u));
					zs.next_out = reinterpret_cast<Bytef *>(dst.data() + out_pos);
					zs.avail_out = avail;
				}
				else
				{
					// Unexpected extra uncompressed data past expected_size
					uint8_t scratch = 0;
					zs.next_out = &scratch;
					zs.avail_out = 1;
					ret = inflate(&zs, Z_NO_FLUSH);
					if (ret == Z_STREAM_END && zs.avail_out == 1)
					{
						break;
					}
					inflateEnd(&zs);
					dst.clear();
					return false;
				}
			}

			const uInt before_out = zs.avail_out;
			ret = inflate(&zs, Z_NO_FLUSH);
			out_pos += (before_out - zs.avail_out);
			if (ret == Z_STREAM_END)
			{
				break;
			}
			if (ret != Z_OK)
			{
				inflateEnd(&zs);
				dst.clear();
				return false;
			}
		}

		src_used = in_pos - zs.avail_in;
		inflateEnd(&zs);
		return out_pos == static_cast<size_t>(expected_size);
	}

	// Hot-first deterministic ordering: group startup/menu metadata and scripts at the front
	// of the archive for contiguous cold reads, then sort by UTF-8 path within each tier.
	int CanonicalTier(std::string_view path)
	{
		const size_t slash = path.rfind('/');
		const std::string base = AsciiLower(slash == std::string_view::npos ? path : path.substr(slash + 1));
		if (base == "scenario.txt" || base == "folder.txt" || base == "title.txt" ||
		    base == "defcore.txt" || base == "parameterdefs.txt" || base == "teams.txt" ||
		    base == "version.txt" || base == "texmap.txt" ||
		    (base.size() > 4 && base.compare(base.size() - 4, 4, ".ocm") == 0))
		{
			return 0;
		}
		if (base.rfind("desc", 0) == 0 || base.rfind("stringtbl", 0) == 0 || base.rfind("language", 0) == 0)
		{
			return 1;
		}
		if (base == "icon.png" || base == "title.png" || base == "title.jpg" || base == "title.jpeg")
		{
			return 2;
		}
		const size_t dot = base.rfind('.');
		if (dot != std::string::npos)
		{
			const std::string_view ext(base.data() + dot + 1, base.size() - dot - 1);
			if (ext == "c" || ext == "glsl" || ext == "material")
			{
				return 3;
			}
		}
		return 4;
	}

	bool CanonicalLess(const std::string &a, const std::string &b)
	{
		const int ta = CanonicalTier(a);
		const int tb = CanonicalTier(b);
		if (ta != tb) return ta < tb;
		return a < b;
	}

	// Everything the canonical writer puts around an entry's payload
	struct CanonicalEntry
	{
		std::string path; // with trailing '/' for empty directories
		uint64_t local_offset = 0;
		uint64_t comp_size = 0;
		uint64_t uncomp_size = 0;
		uint32_t crc32 = 0;
		uint16_t method = kMethodStore;
		bool is_dir = false;
		bool is_executable = false;
	};

	void Append(std::vector<uint8_t> &out, const void *data, size_t size)
	{
		const auto *bytes = static_cast<const uint8_t *>(data);
		out.insert(out.end(), bytes, bytes + size);
	}

	// Local File Header including path and extra fields; the payload follows directly
	std::vector<uint8_t> BuildLocalHeader(const CanonicalEntry &ent)
	{
		const bool need_z64_sizes = (ent.comp_size >= 0xffffffffu || ent.uncomp_size >= 0xffffffffu);
		const bool need_z64_offset = (ent.local_offset >= 0xffffffffu);

		// Align STORE'd non-empty payloads to a 4-byte boundary via a standard private extra field
		uint8_t align_extra[8] = {};
		uint16_t align_extra_len = 0;
		const uint16_t z64_extra_len = need_z64_sizes ? 20u : 0u;
		if (ent.method == kMethodStore && ent.comp_size > 0)
		{
			const uint64_t unaligned_end = ent.local_offset + 30u + ent.path.size() + z64_extra_len;
			const uint16_t rem = static_cast<uint16_t>(unaligned_end & 3u);
			if (rem != 0)
			{
				const uint16_t pad_bytes = static_cast<uint16_t>(4u - rem);
				WriteU16LE(align_extra + 0, kExtraIdAlign);
				WriteU16LE(align_extra + 2, pad_bytes);
				align_extra_len = static_cast<uint16_t>(4u + pad_bytes);
			}
		}

		uint8_t lfh[30] = {};
		WriteU32LE(lfh + 0, kSigLocalFileHeader);
		WriteU16LE(lfh + 4, (need_z64_sizes || need_z64_offset) ? 45u : 20u);
		WriteU16LE(lfh + 6, kFlagUtf8);
		WriteU16LE(lfh + 8, ent.method);
		WriteU16LE(lfh + 10, kCanonicalDosTime);
		WriteU16LE(lfh + 12, kCanonicalDosDate);
		WriteU32LE(lfh + 14, ent.crc32);
		WriteU32LE(lfh + 18, need_z64_sizes ? 0xffffffffu : static_cast<uint32_t>(ent.comp_size));
		WriteU32LE(lfh + 22, need_z64_sizes ? 0xffffffffu : static_cast<uint32_t>(ent.uncomp_size));
		WriteU16LE(lfh + 26, static_cast<uint16_t>(ent.path.size()));
		WriteU16LE(lfh + 28, static_cast<uint16_t>(z64_extra_len + align_extra_len));

		std::vector<uint8_t> out;
		out.reserve(sizeof(lfh) + ent.path.size() + z64_extra_len + align_extra_len);
		Append(out, lfh, sizeof(lfh));
		Append(out, ent.path.data(), ent.path.size());
		if (need_z64_sizes)
		{
			uint8_t lfh_z64[20] = {};
			WriteU16LE(lfh_z64 + 0, 0x0001u);
			WriteU16LE(lfh_z64 + 2, 16u);
			WriteU64LE(lfh_z64 + 4, ent.uncomp_size);
			WriteU64LE(lfh_z64 + 12, ent.comp_size);
			Append(out, lfh_z64, sizeof(lfh_z64));
		}
		Append(out, align_extra, align_extra_len);
		return out;
	}

	// Everything after the last payload: Central Directory, ZIP64 records if needed, and EOCD
	std::vector<uint8_t> BuildCentralDirectory(const std::vector<CanonicalEntry> &entries, uint64_t cd_offset)
	{
		std::vector<uint8_t> out;
		for (const CanonicalEntry &ent : entries)
		{
			const bool z64_uncomp = (ent.uncomp_size >= 0xffffffffu);
			const bool z64_comp = (ent.comp_size >= 0xffffffffu);
			const bool z64_off = (ent.local_offset >= 0xffffffffu);

			uint8_t extra[28] = {};
			uint16_t extra_len = 0;
			if (z64_uncomp || z64_comp || z64_off)
			{
				uint16_t payload_len = 0;
				if (z64_uncomp) { WriteU64LE(extra + 4 + payload_len, ent.uncomp_size); payload_len += 8; }
				if (z64_comp) { WriteU64LE(extra + 4 + payload_len, ent.comp_size); payload_len += 8; }
				if (z64_off) { WriteU64LE(extra + 4 + payload_len, ent.local_offset); payload_len += 8; }
				WriteU16LE(extra + 0, 0x0001u);
				WriteU16LE(extra + 2, payload_len);
				extra_len = static_cast<uint16_t>(4u + payload_len);
			}

			uint32_t ext_attr = 0100644u << 16;
			if (ent.is_dir)
				ext_attr = (0040755u << 16) | 0x10u; // Unix dir + DOS dir bit
			else if (ent.is_executable)
				ext_attr = 0100755u << 16;

			uint8_t hdr[46] = {};
			const uint16_t ver = (extra_len > 0) ? 45u : 20u;
			WriteU32LE(hdr + 0, kSigCentralDirHeader);
			WriteU16LE(hdr + 4, static_cast<uint16_t>((3u << 8) | ver)); // Unix + version
			WriteU16LE(hdr + 6, ver);
			WriteU16LE(hdr + 8, kFlagUtf8);
			WriteU16LE(hdr + 10, ent.method);
			WriteU16LE(hdr + 12, kCanonicalDosTime);
			WriteU16LE(hdr + 14, kCanonicalDosDate);
			WriteU32LE(hdr + 16, ent.crc32);
			WriteU32LE(hdr + 20, z64_comp ? 0xffffffffu : static_cast<uint32_t>(ent.comp_size));
			WriteU32LE(hdr + 24, z64_uncomp ? 0xffffffffu : static_cast<uint32_t>(ent.uncomp_size));
			WriteU16LE(hdr + 28, static_cast<uint16_t>(ent.path.size()));
			WriteU16LE(hdr + 30, extra_len);
			WriteU16LE(hdr + 32, 0u); // comment len
			WriteU16LE(hdr + 34, 0u); // disk number start
			WriteU16LE(hdr + 36, 0u); // internal attr
			WriteU32LE(hdr + 38, ext_attr);
			WriteU32LE(hdr + 42, z64_off ? 0xffffffffu : static_cast<uint32_t>(ent.local_offset));

			Append(out, hdr, sizeof(hdr));
			Append(out, ent.path.data(), ent.path.size());
			Append(out, extra, extra_len);
		}

		const uint64_t cd_size = out.size();
		const uint64_t total_entries = entries.size();
		const bool need_z64_eocd = (total_entries >= 0xffffu || cd_size >= 0xffffffffu || cd_offset >= 0xffffffffu);

		if (need_z64_eocd)
		{
			uint8_t z64[56] = {};
			WriteU32LE(z64 + 0, kSigZip64EOCD);
			WriteU64LE(z64 + 4, 44u);
			WriteU16LE(z64 + 12, static_cast<uint16_t>((3u << 8) | 45u));
			WriteU16LE(z64 + 14, 45u);
			WriteU32LE(z64 + 16, 0u);
			WriteU32LE(z64 + 20, 0u);
			WriteU64LE(z64 + 24, total_entries);
			WriteU64LE(z64 + 32, total_entries);
			WriteU64LE(z64 + 40, cd_size);
			WriteU64LE(z64 + 48, cd_offset);

			uint8_t locator[20] = {};
			WriteU32LE(locator + 0, kSigZip64Locator);
			WriteU32LE(locator + 4, 0u);
			WriteU64LE(locator + 8, cd_offset + cd_size);
			WriteU32LE(locator + 16, 1u);

			Append(out, z64, sizeof(z64));
			Append(out, locator, sizeof(locator));
		}

		uint8_t eocd[22] = {};
		WriteU32LE(eocd + 0, kSigEOCD);
		WriteU16LE(eocd + 4, 0u);
		WriteU16LE(eocd + 6, 0u);
		WriteU16LE(eocd + 8, total_entries >= 0xffffu ? 0xffffu : static_cast<uint16_t>(total_entries));
		WriteU16LE(eocd + 10, total_entries >= 0xffffu ? 0xffffu : static_cast<uint16_t>(total_entries));
		WriteU32LE(eocd + 12, cd_size >= 0xffffffffu ? 0xffffffffu : static_cast<uint32_t>(cd_size));
		WriteU32LE(eocd + 16, cd_offset >= 0xffffffffu ? 0xffffffffu : static_cast<uint32_t>(cd_offset));
		WriteU16LE(eocd + 20, 0u);
		Append(out, eocd, sizeof(eocd));
		return out;
	}
}

// ============================================================================
// C4ZipArchive
// ============================================================================

C4ZipArchive::~C4ZipArchive()
{
#ifdef _WIN32
	if (mapped_data_)
	{
		UnmapViewOfFile(mapped_data_);
		mapped_data_ = nullptr;
		mapped_size_ = 0;
	}
	if (win_map_handle_)
	{
		CloseHandle(static_cast<HANDLE>(win_map_handle_));
		win_map_handle_ = nullptr;
	}
	if (win_file_handle_)
	{
		CloseHandle(static_cast<HANDLE>(win_file_handle_));
		win_file_handle_ = nullptr;
	}
#else
	if (mapped_data_)
	{
		munmap(const_cast<uint8_t *>(mapped_data_), mapped_size_);
		mapped_data_ = nullptr;
		mapped_size_ = 0;
	}
#endif
	if (fp_)
	{
		std::fclose(fp_);
		fp_ = nullptr;
	}
}

bool C4ZipArchive::IsZipMagic(const uint8_t *data, size_t size)
{
	if (!data || size < 4) return false;
	const uint32_t sig = ReadU32LE(data);
	return sig == kSigLocalFileHeader || sig == kSigEOCD;
}

bool C4ZipArchive::IsZipFile(const char *path)
{
	if (!path || !path[0]) return false;
	FILE *fp = OpenFileRead(path);
	if (!fp) return false;
	uint8_t magic[4] = {};
	const size_t got = std::fread(magic, 1, sizeof(magic), fp);
	std::fclose(fp);
	return IsZipMagic(magic, got);
}

bool C4ZipArchive::NormalizePath(std::string_view raw, std::string &out, bool &is_dir)
{
	out.clear();
	is_dir = false;
	if (raw.empty()) return false;

	// Reject embedded NUL bytes
	if (raw.find('\0') != std::string_view::npos) return false;

	// Convert backslashes to forward slashes
	std::string tmp(raw);
	std::replace(tmp.begin(), tmp.end(), '\\', '/');

	// Reject absolute paths or Windows drive prefixes (e.g. "C:/foo")
	if (tmp[0] == '/' || (tmp.size() >= 2 && tmp[1] == ':'))
	{
		return false;
	}

	if (!tmp.empty() && tmp.back() == '/')
	{
		is_dir = true;
	}

	// Split into segments, reject "..", skip "." and empty segments
	std::vector<std::string_view> segments;
	size_t start = 0;
	while (start < tmp.size())
	{
		size_t slash = tmp.find('/', start);
		if (slash == std::string::npos) slash = tmp.size();
		std::string_view seg(tmp.data() + start, slash - start);
		start = slash + 1;
		if (seg.empty() || seg == ".") continue;
		if (seg == "..") return false;
		segments.push_back(seg);
	}

	if (segments.empty()) return false;

	for (size_t i = 0; i < segments.size(); ++i)
	{
		if (i > 0) out.push_back('/');
		out.append(segments[i].data(), segments[i].size());
	}
	return true;
}

bool C4ZipArchive::IsJunkPath(std::string_view normalized_path)
{
	if (normalized_path.empty()) return true;
	// Check each segment for OS junk (case-insensitive)
	size_t start = 0;
	while (start < normalized_path.size())
	{
		size_t slash = normalized_path.find('/', start);
		if (slash == std::string_view::npos) slash = normalized_path.size();
		const std::string seg = AsciiLower(normalized_path.substr(start, slash - start));
		start = slash + 1;
		if (seg == "__macosx" || seg == ".ds_store" || seg == "thumbs.db" || seg == "desktop.ini")
		{
			return true;
		}
	}
	return false;
}

std::string C4ZipArchive::NormalizePrefix(std::string_view prefix)
{
	if (prefix.empty()) return {};
	std::string out(prefix);
	std::replace(out.begin(), out.end(), '\\', '/');
	while (!out.empty() && out.front() == '/') out.erase(out.begin());
	while (!out.empty() && out.back() == '/') out.pop_back();
	if (out.empty()) return {};
	out = AsciiLower(out);
	out.push_back('/');
	return out;
}

std::shared_ptr<C4ZipArchive> C4ZipArchive::Open(const char *path, std::string *error)
{
	if (!path || !path[0])
	{
		if (error) *error = "Empty ZIP path";
		return nullptr;
	}
	auto archive = std::make_shared<C4ZipArchive>();
	archive->file_path_ = path;

	// Prefer read-only memory mapping for lock-free, zero-copy reads (fallback to FILE* if unavailable)
#ifdef _WIN32
	HANDLE fh = CreateFileW(GetWideChar(path), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
	                        nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
	if (fh != INVALID_HANDLE_VALUE)
	{
		LARGE_INTEGER fsz{};
		if (GetFileSizeEx(fh, &fsz) && fsz.QuadPart > 0 &&
		    static_cast<uint64_t>(fsz.QuadPart) <= static_cast<uint64_t>(std::numeric_limits<size_t>::max()))
		{
			HANDLE mh = CreateFileMappingW(fh, nullptr, PAGE_READONLY, 0, 0, nullptr);
			if (mh)
			{
				void *view = MapViewOfFile(mh, FILE_MAP_READ, 0, 0, 0);
				if (view)
				{
					archive->win_file_handle_ = fh;
					archive->win_map_handle_ = mh;
					archive->mapped_data_ = static_cast<const uint8_t *>(view);
					archive->mapped_size_ = static_cast<size_t>(fsz.QuadPart);
					archive->total_size_ = static_cast<uint64_t>(fsz.QuadPart);
				}
				else
				{
					CloseHandle(mh);
					CloseHandle(fh);
				}
			}
			else
			{
				CloseHandle(fh);
			}
		}
		else
		{
			CloseHandle(fh);
		}
	}
#elif !defined(__EMSCRIPTEN__)
	int fd = ::open(path, O_RDONLY);
	if (fd >= 0)
	{
		struct stat st{};
		if (fstat(fd, &st) == 0 && S_ISREG(st.st_mode) && st.st_size > 0 &&
		    static_cast<uint64_t>(st.st_size) <= static_cast<uint64_t>(std::numeric_limits<size_t>::max()))
		{
			void *view = ::mmap(nullptr, static_cast<size_t>(st.st_size), PROT_READ, MAP_PRIVATE, fd, 0);
			if (view != MAP_FAILED)
			{
				archive->mapped_data_ = static_cast<const uint8_t *>(view);
				archive->mapped_size_ = static_cast<size_t>(st.st_size);
				archive->total_size_ = static_cast<uint64_t>(st.st_size);
			}
		}
		::close(fd);
	}
#endif

	if (!archive->mapped_data_)
	{
		archive->fp_ = OpenFileRead(path);
		if (!archive->fp_)
		{
			if (error) *error = std::string("Cannot open ZIP file: ") + path;
			return nullptr;
		}
		if (!GetFileSize64(archive->fp_, archive->total_size_))
		{
			if (error) *error = std::string("Cannot stat ZIP file: ") + path;
			return nullptr;
		}
	}

	if (!archive->ParseArchive(error))
	{
		return nullptr;
	}
	return archive;
}

std::shared_ptr<C4ZipArchive> C4ZipArchive::OpenCached(const char *path, std::string *error)
{
	if (!path || !path[0])
	{
		if (error) *error = "Empty ZIP path";
		return nullptr;
	}
	FileStamp stamp;
	if (!GetFileStamp(path, stamp))
	{
		return Open(path, error);
	}
	const std::string key = NormalizeCachePath(path);
	auto &cache = GetZipCache();
	{
		std::lock_guard<std::mutex> lock(cache.mutex);
		auto it = cache.entries.find(key);
		if (it != cache.entries.end())
		{
			if (auto existing = it->second.archive.lock())
			{
				if (it->second.stamp == stamp)
				{
					return existing;
				}
			}
			cache.entries.erase(it);
		}
	}

	auto archive = Open(path, error);
	if (!archive) return nullptr;

	{
		std::lock_guard<std::mutex> lock(cache.mutex);
		// Prune expired weak_ptr entries opportunistically
		if (cache.entries.size() >= 64)
		{
			for (auto it = cache.entries.begin(); it != cache.entries.end(); )
			{
				if (it->second.archive.expired()) it = cache.entries.erase(it);
				else ++it;
			}
		}
		cache.entries[key] = CachedZipEntry{archive, stamp};
	}
	return archive;
}

void C4ZipArchive::InvalidateCache(const char *path)
{
	if (!path || !path[0]) return;
	const std::string key = NormalizeCachePath(path);
	auto &cache = GetZipCache();
	std::lock_guard<std::mutex> lock(cache.mutex);
	cache.entries.erase(key);
}

void C4ZipArchive::ClearCache()
{
	auto &cache = GetZipCache();
	std::lock_guard<std::mutex> lock(cache.mutex);
	cache.entries.clear();
}

std::shared_ptr<C4ZipArchive> C4ZipArchive::OpenFromMemory(std::vector<uint8_t> data, std::string *error)
{
	auto archive = std::make_shared<C4ZipArchive>();
	archive->mem_buf_ = std::move(data);
	archive->total_size_ = archive->mem_buf_.size();
	if (!archive->ParseArchive(error))
	{
		return nullptr;
	}
	return archive;
}

bool C4ZipArchive::ReadRawBytes(uint64_t offset, void *dst, size_t size) const
{
	if (size == 0) return true;
	if (offset > total_size_ || size > total_size_ - offset) return false;
	if (mapped_data_)
	{
		std::memcpy(dst, mapped_data_ + static_cast<size_t>(offset), size);
		return true;
	}
	if (fp_)
	{
		std::lock_guard<std::mutex> lock(io_mutex_);
		if (!SeekFile64(fp_, offset, SEEK_SET)) return false;
		return std::fread(dst, 1, size, fp_) == size;
	}
	std::memcpy(dst, mem_buf_.data() + static_cast<size_t>(offset), size);
	return true;
}

const uint8_t *C4ZipArchive::GetStoredEntryView(int entry_index, size_t &size_out) const
{
	size_out = 0;
	const uint8_t *base = mapped_data_ ? mapped_data_ : (!mem_buf_.empty() ? mem_buf_.data() : nullptr);
	if (!base) return nullptr;
	if (entry_index < 0 || static_cast<size_t>(entry_index) >= entries_.size()) return nullptr;
	const Entry &ent = entries_[static_cast<size_t>(entry_index)];
	if (ent.compression_method != kMethodStore) return nullptr;
	if (ent.compressed_size != ent.uncompressed_size) return nullptr;
	if (ent.uncompressed_size > static_cast<uint64_t>(std::numeric_limits<size_t>::max())) return nullptr;
	if (ent.local_header_offset > total_size_ || total_size_ - ent.local_header_offset < 30u) return nullptr;

	const uint8_t *lfh = base + static_cast<size_t>(ent.local_header_offset);
	if (ReadU32LE(lfh) != kSigLocalFileHeader) return nullptr;
	const uint64_t hdr_size = 30u + static_cast<uint64_t>(ReadU16LE(lfh + 26)) + static_cast<uint64_t>(ReadU16LE(lfh + 28));
	if (total_size_ - ent.local_header_offset < hdr_size) return nullptr;
	const uint64_t data_offset = ent.local_header_offset + hdr_size;
	if (ent.uncompressed_size > total_size_ - data_offset) return nullptr;

	size_out = static_cast<size_t>(ent.uncompressed_size);
	return base + static_cast<size_t>(data_offset);
}

bool C4ZipArchive::PeekEntryHeaderBytes(int entry_index, uint8_t *out, size_t max_bytes, size_t &got_out) const
{
	got_out = 0;
	if (!out || max_bytes == 0) return true;
	if (entry_index < 0 || static_cast<size_t>(entry_index) >= entries_.size()) return false;
	const Entry &ent = entries_[static_cast<size_t>(entry_index)];
	if (ent.uncompressed_size == 0) return true;

	// Fast path for STORE entries: read directly without inflating
	if (ent.compression_method == kMethodStore)
	{
		if (ent.local_header_offset > total_size_ || total_size_ - ent.local_header_offset < 30u) return false;
		uint8_t lfh[30] = {};
		if (!ReadRawBytes(ent.local_header_offset, lfh, sizeof(lfh)) || ReadU32LE(lfh) != kSigLocalFileHeader) return false;
		const uint64_t hdr_size = 30u + static_cast<uint64_t>(ReadU16LE(lfh + 26)) + static_cast<uint64_t>(ReadU16LE(lfh + 28));
		if (total_size_ - ent.local_header_offset < hdr_size) return false;
		const uint64_t data_offset = ent.local_header_offset + hdr_size;
		const size_t to_read = static_cast<size_t>(std::min<uint64_t>(max_bytes, ent.uncompressed_size));
		if (to_read > total_size_ - data_offset) return false;
		if (!ReadRawBytes(data_offset, out, to_read)) return false;
		got_out = to_read;
		return true;
	}

	// For DEFLATE entries, inflate only up to max_bytes
	if (ent.compression_method == kMethodDeflate)
	{
		if (ent.local_header_offset > total_size_ || total_size_ - ent.local_header_offset < 30u) return false;
		uint8_t lfh[30] = {};
		if (!ReadRawBytes(ent.local_header_offset, lfh, sizeof(lfh)) || ReadU32LE(lfh) != kSigLocalFileHeader) return false;
		const uint64_t hdr_size = 30u + static_cast<uint64_t>(ReadU16LE(lfh + 26)) + static_cast<uint64_t>(ReadU16LE(lfh + 28));
		if (total_size_ - ent.local_header_offset < hdr_size) return false;
		const uint64_t data_offset = ent.local_header_offset + hdr_size;
		const size_t comp_read = static_cast<size_t>(std::min<uint64_t>(ent.compressed_size, 512u));
		if (comp_read > total_size_ - data_offset) return false;
		uint8_t comp_buf[512] = {};
		if (!ReadRawBytes(data_offset, comp_buf, comp_read)) return false;

		z_stream zs{};
		if (inflateInit2(&zs, -MAX_WBITS) != Z_OK) return false;
		zs.next_in = comp_buf;
		zs.avail_in = static_cast<uInt>(comp_read);
		zs.next_out = out;
		zs.avail_out = static_cast<uInt>(max_bytes);
		const int ret = inflate(&zs, Z_NO_FLUSH);
		got_out = max_bytes - zs.avail_out;
		inflateEnd(&zs);
		return (ret == Z_OK || ret == Z_STREAM_END || ret == Z_BUF_ERROR) && got_out > 0;
	}
	return false;
}

bool C4ZipArchive::ParseArchive(std::string *error)
{
	if (total_size_ < 22)
	{
		if (error) *error = "ZIP archive too small";
		return false;
	}

	// Quick magic check at offset 0
	uint8_t magic[4] = {};
	if (!ReadRawBytes(0, magic, sizeof(magic)) || !IsZipMagic(magic, sizeof(magic)))
	{
		if (error) *error = "Not a ZIP archive";
		return false;
	}

	// Search backwards for End of Central Directory (EOCD)
	const size_t tail_size = static_cast<size_t>(std::min<uint64_t>(total_size_, 65535u + 22u));
	const uint64_t tail_offset = total_size_ - tail_size;
	std::vector<uint8_t> tail(tail_size);
	if (!ReadRawBytes(tail_offset, tail.data(), tail_size))
	{
		if (error) *error = "Failed reading ZIP tail";
		return false;
	}

	size_t eocd_pos = std::string::npos;
	for (size_t i = tail_size - 22; ; --i)
	{
		if (ReadU32LE(tail.data() + i) == kSigEOCD)
		{
			const uint16_t comment_len = ReadU16LE(tail.data() + i + 20);
			if (i + 22 + comment_len == tail_size)
			{
				eocd_pos = i;
				break;
			}
		}
		if (i == 0) break;
	}

	if (eocd_pos == std::string::npos)
	{
		if (error) *error = "ZIP End of Central Directory not found";
		return false;
	}

	const uint8_t *eocd = tail.data() + eocd_pos;
	const uint16_t disk_num = ReadU16LE(eocd + 4);
	const uint16_t cd_disk = ReadU16LE(eocd + 6);
	if (disk_num != 0 || cd_disk != 0)
	{
		if (error) *error = "Multi-disk ZIP archives are not supported";
		return false;
	}

	uint64_t entry_count = ReadU16LE(eocd + 10);
	uint64_t cd_size = ReadU32LE(eocd + 12);
	uint64_t cd_offset = ReadU32LE(eocd + 16);

	// Check for ZIP64 EOCD Locator immediately preceding EOCD
	const uint64_t eocd_abs_offset = tail_offset + eocd_pos;
	if (eocd_abs_offset >= 20 &&
	    (entry_count == 0xffffu || cd_size == 0xffffffffu || cd_offset == 0xffffffffu))
	{
		uint8_t locator[20] = {};
		if (ReadRawBytes(eocd_abs_offset - 20, locator, sizeof(locator)) &&
		    ReadU32LE(locator) == kSigZip64Locator)
		{
			const uint64_t z64_offset = ReadU64LE(locator + 8);
			uint8_t z64[56] = {};
			if (!ReadRawBytes(z64_offset, z64, sizeof(z64)) || ReadU32LE(z64) != kSigZip64EOCD)
			{
				if (error) *error = "Invalid ZIP64 EOCD record";
				return false;
			}
			entry_count = ReadU64LE(z64 + 32);
			cd_size = ReadU64LE(z64 + 40);
			cd_offset = ReadU64LE(z64 + 48);
		}
	}

	if (cd_offset > total_size_ || cd_size > total_size_ - cd_offset ||
	    cd_size > kMaxCentralDirBytes ||
	    cd_size > static_cast<uint64_t>(std::numeric_limits<size_t>::max()))
	{
		if (error) *error = "ZIP Central Directory out of bounds";
		return false;
	}

	std::vector<uint8_t> cd(static_cast<size_t>(cd_size));
	if (!ReadRawBytes(cd_offset, cd.data(), static_cast<size_t>(cd_size)))
	{
		if (error) *error = "Failed reading ZIP Central Directory";
		return false;
	}

	entries_.clear();
	empty_dirs_.clear();
	entries_.reserve(static_cast<size_t>(std::min<uint64_t>(entry_count, 65536u)));

	size_t pos = 0;
	for (uint64_t i = 0; i < entry_count; ++i)
	{
		if (pos + 46 > cd.size())
		{
			if (error) *error = "Truncated ZIP Central Directory entry";
			return false;
		}
		const uint8_t *hdr = cd.data() + pos;
		if (ReadU32LE(hdr) != kSigCentralDirHeader)
		{
			if (error) *error = "Invalid ZIP Central Directory signature";
			return false;
		}

		const uint16_t version_made = ReadU16LE(hdr + 4);
		const uint16_t gp_flags = ReadU16LE(hdr + 8);
		const uint16_t method = ReadU16LE(hdr + 10);
		const uint32_t crc = ReadU32LE(hdr + 16);
		uint64_t comp_size = ReadU32LE(hdr + 20);
		uint64_t uncomp_size = ReadU32LE(hdr + 24);
		const uint16_t name_len = ReadU16LE(hdr + 28);
		const uint16_t extra_len = ReadU16LE(hdr + 30);
		const uint16_t comment_len = ReadU16LE(hdr + 32);
		const uint32_t ext_attr = ReadU32LE(hdr + 38);
		uint64_t local_offset = ReadU32LE(hdr + 42);

		pos += 46;
		if (pos + name_len + extra_len + comment_len > cd.size())
		{
			if (error) *error = "Truncated ZIP Central Directory variable fields";
			return false;
		}

		std::string_view raw_name(reinterpret_cast<const char *>(cd.data() + pos), name_len);
		const uint8_t *extra = cd.data() + pos + name_len;
		pos += name_len + extra_len + comment_len;

		// Reject encrypted entries
		if (gp_flags & 0x0001u)
		{
			if (error) *error = "Encrypted ZIP entries are not supported";
			return false;
		}

		// Parse ZIP64 extended information extra field if needed
		if (uncomp_size == 0xffffffffu || comp_size == 0xffffffffu || local_offset == 0xffffffffu)
		{
			size_t ep = 0;
			while (ep + 4 <= extra_len)
			{
				const uint16_t tag = ReadU16LE(extra + ep);
				const uint16_t len = ReadU16LE(extra + ep + 2);
				ep += 4;
				if (ep + len > extra_len) break;
				if (tag == 0x0001u)
				{
					size_t z = ep;
					if (uncomp_size == 0xffffffffu && z + 8 <= ep + len)
					{
						uncomp_size = ReadU64LE(extra + z);
						z += 8;
					}
					if (comp_size == 0xffffffffu && z + 8 <= ep + len)
					{
						comp_size = ReadU64LE(extra + z);
						z += 8;
					}
					if (local_offset == 0xffffffffu && z + 8 <= ep + len)
					{
						local_offset = ReadU64LE(extra + z);
						z += 8;
					}
					break;
				}
				ep += len;
			}
		}

		std::string norm;
		bool is_dir = false;
		if (!NormalizePath(raw_name, norm, is_dir))
		{
			if (error) *error = "Unsafe path in ZIP archive";
			return false;
		}

		if (IsJunkPath(norm))
		{
			continue;
		}

		if (is_dir)
		{
			empty_dirs_.push_back(std::move(norm));
			continue;
		}

		if (method != kMethodStore && method != kMethodDeflate)
		{
			if (error) *error = "Unsupported ZIP compression method";
			return false;
		}

		// Validate entry bounds against archive & Central Directory to prevent OOB/OOM on hostile ZIPs
		if (local_offset > cd_offset || cd_offset - local_offset < 30u ||
		    comp_size > cd_offset - local_offset - 30u)
		{
			if (error) *error = "ZIP entry offset or compressed size out of bounds";
			return false;
		}
		if (method == kMethodStore && uncomp_size != comp_size)
		{
			if (error) *error = "ZIP STORE entry size mismatch";
			return false;
		}
		if (uncomp_size > kMaxEntryUncompressedBytes ||
		    uncomp_size > static_cast<uint64_t>(std::numeric_limits<size_t>::max()))
		{
			if (error) *error = "ZIP entry uncompressed size exceeds limit";
			return false;
		}
		if (method == kMethodDeflate && uncomp_size > 0)
		{
			const uint64_t max_deflated = (comp_size <= kMaxEntryUncompressedBytes / kMaxDeflateRatio)
				? (comp_size * kMaxDeflateRatio + 64u)
				: kMaxEntryUncompressedBytes;
			if (uncomp_size > max_deflated)
			{
				if (error) *error = "ZIP entry declared uncompressed size exceeds deflate ratio limit";
				return false;
			}
		}

		Entry ent;
		ent.path = std::move(norm);
		ent.local_header_offset = local_offset;
		ent.compressed_size = comp_size;
		ent.uncompressed_size = uncomp_size;
		ent.crc32 = crc;
		ent.compression_method = method;
		// Unix external attributes: upper 16 bits hold st_mode
		if ((version_made >> 8) == 3)
		{
			ent.is_executable = (((ext_attr >> 16) & 0111u) != 0);
		}
		entries_.push_back(std::move(ent));
	}

	BuildDirectoryIndex();
	return true;
}

void C4ZipArchive::BuildDirectoryIndex()
{
	dir_index_.clear();
	// Ensure root always exists in dir_index_
	dir_index_[""];

	// Track seen child keys per directory prefix to avoid duplicates (case-insensitive)
	std::unordered_map<std::string, std::unordered_set<std::string>> seen_per_dir;

	auto add_child = [&](const std::string &dir_key, ChildEntry child)
	{
		std::string child_key = AsciiLower(child.name);
		auto &seen = seen_per_dir[dir_key];
		if (seen.insert(child_key).second)
		{
			dir_index_[dir_key].push_back(std::move(child));
		}
	};

	auto ensure_parent_dirs = [&](std::string_view full_path, bool include_leaf_as_dir)
	{
		size_t start = 0;
		std::string parent_key;
		while (start < full_path.size())
		{
			size_t slash = full_path.find('/', start);
			const bool is_leaf = (slash == std::string_view::npos);
			if (is_leaf && !include_leaf_as_dir) break;
			if (is_leaf) slash = full_path.size();

			std::string_view seg = full_path.substr(start, slash - start);
			ChildEntry dir_ent;
			dir_ent.name.assign(seg.data(), seg.size());
			dir_ent.is_dir = true;
			dir_ent.entry_index = -1;
			add_child(parent_key, std::move(dir_ent));

			parent_key.append(AsciiLower(seg));
			parent_key.push_back('/');
			dir_index_[parent_key]; // ensure directory exists even if empty

			if (is_leaf) break;
			start = slash + 1;
		}
	};

	// First register all file entries and their ancestor directories
	for (int idx = 0; idx < static_cast<int>(entries_.size()); ++idx)
	{
		const Entry &ent = entries_[idx];
		ensure_parent_dirs(ent.path, false);

		const size_t last_slash = ent.path.rfind('/');
		std::string parent_key;
		std::string_view leaf;
		if (last_slash == std::string::npos)
		{
			leaf = ent.path;
		}
		else
		{
			parent_key = AsciiLower(std::string_view(ent.path).substr(0, last_slash + 1));
			leaf = std::string_view(ent.path).substr(last_slash + 1);
		}

		ChildEntry child;
		child.name.assign(leaf.data(), leaf.size());
		child.is_dir = false;
		child.entry_index = idx;
		child.uncompressed_size = ent.uncompressed_size;
		child.is_executable = ent.is_executable;
		add_child(parent_key, std::move(child));
	}

	// Register explicit empty directories (if not already present)
	for (const std::string &dir : empty_dirs_)
	{
		ensure_parent_dirs(dir, true);
	}
}

const std::vector<C4ZipArchive::ChildEntry> &C4ZipArchive::ListChildren(std::string_view prefix) const
{
	static const std::vector<ChildEntry> kEmpty;
	const std::string key = NormalizePrefix(prefix);
	auto it = dir_index_.find(key);
	if (it == dir_index_.end()) return kEmpty;
	return it->second;
}

bool C4ZipArchive::HasDirectory(std::string_view prefix) const
{
	const std::string key = NormalizePrefix(prefix);
	return dir_index_.find(key) != dir_index_.end();
}

bool C4ZipArchive::ReadEntry(int entry_index, std::vector<uint8_t> &out, std::string *error, bool verify_stored_crc, std::vector<uint8_t> *deflated_out) const
{
	if (deflated_out) deflated_out->clear();
	if (entry_index < 0 || static_cast<size_t>(entry_index) >= entries_.size())
	{
		if (error) *error = "ZIP entry index out of range";
		return false;
	}
	const Entry &ent = entries_[static_cast<size_t>(entry_index)];

	// Read Local File Header (30 bytes) with overflow-safe bounds checks
	if (ent.local_header_offset > total_size_ || total_size_ - ent.local_header_offset < 30u)
	{
		if (error) *error = "ZIP local file header out of bounds";
		return false;
	}
	uint8_t lfh[30] = {};
	if (!ReadRawBytes(ent.local_header_offset, lfh, sizeof(lfh)) ||
	    ReadU32LE(lfh) != kSigLocalFileHeader)
	{
		if (error) *error = "Invalid ZIP local file header";
		return false;
	}
	const uint64_t hdr_size = 30u + static_cast<uint64_t>(ReadU16LE(lfh + 26)) + static_cast<uint64_t>(ReadU16LE(lfh + 28));
	if (total_size_ - ent.local_header_offset < hdr_size)
	{
		if (error) *error = "ZIP local file header variable fields out of bounds";
		return false;
	}
	const uint64_t data_offset = ent.local_header_offset + hdr_size;
	if (ent.compressed_size > total_size_ - data_offset ||
	    ent.compressed_size > static_cast<uint64_t>(std::numeric_limits<size_t>::max()) ||
	    ent.uncompressed_size > static_cast<uint64_t>(std::numeric_limits<size_t>::max()))
	{
		if (error) *error = "ZIP entry payload out of bounds";
		return false;
	}

	if (ent.uncompressed_size == 0)
	{
		out.clear();
		if (ent.crc32 != 0)
		{
			if (error) *error = "ZIP CRC-32 mismatch on empty entry";
			return false;
		}
		return true;
	}

	std::vector<uint8_t> comp;
	if (ent.compression_method == kMethodStore)
	{
		if (ent.compressed_size != ent.uncompressed_size)
		{
			if (error) *error = "ZIP STORE size mismatch";
			return false;
		}
		out.resize(static_cast<size_t>(ent.uncompressed_size));
		if (!ReadRawBytes(data_offset, out.data(), out.size()))
		{
			out.clear();
			if (error) *error = "Failed reading ZIP stored entry";
			return false;
		}
	}
	else if (ent.compression_method == kMethodDeflate)
	{
		size_t comp_used = 0;
		comp.resize(static_cast<size_t>(ent.compressed_size));
		if (!ReadRawBytes(data_offset, comp.data(), comp.size()))
		{
			if (error) *error = "Failed reading ZIP deflated entry";
			return false;
		}
		if (!InflateRaw(comp.data(), comp.size(), ent.uncompressed_size, out, comp_used))
		{
			out.clear();
			if (error) *error = "Failed inflating ZIP entry";
			return false;
		}
		// Junk behind the end of the stream is not part of it
		if (comp_used != comp.size()) comp.clear();
	}
	else
	{
		if (error) *error = "Unsupported ZIP compression method";
		return false;
	}

	if (ent.compression_method != kMethodStore || verify_stored_crc)
	{
		const uint32_t actual_crc = ComputeCrc32(out.data(), out.size());
		if (actual_crc != ent.crc32)
		{
			out.clear();
			if (error) *error = "ZIP CRC-32 mismatch";
			return false;
		}
	}
	if (deflated_out) *deflated_out = std::move(comp);
	return true;
}

bool C4ZipArchive::CanCopyDeflated() const
{
	std::call_once(can_copy_once_, [this] { can_copy_deflated_ = CheckCanCopyDeflated(); });
	return can_copy_deflated_;
}

bool C4ZipArchive::CheckCanCopyDeflated() const
{
	// Small entries often look the same from any compressor. They cannot tell who wrote the archive,
	// so leave it alone if it has nothing else.
	std::vector<int> probes;
	for (size_t i = 0; i < entries_.size(); ++i)
	{
		const Entry &ent = entries_[i];
		if (ent.compression_method == kMethodDeflate && ent.uncompressed_size >= kProbeMinEntryBytes)
		{
			probes.push_back(static_cast<int>(i));
		}
	}
	if (probes.empty()) return false;

	// Other tools hardly ever write our flags and constant date: skip the full comparison
	uint8_t first[14] = {};
	if (!ReadRawBytes(0, first, sizeof(first)) || ReadU16LE(first + 6) != kFlagUtf8 ||
	    ReadU16LE(first + 10) != kCanonicalDosTime || ReadU16LE(first + 12) != kCanonicalDosDate)
	{
		return false;
	}

	// Rebuild everything but the payloads as our writer would and compare it byte by byte.
	// This turns away archives that any other tool has created or modified.
	std::vector<CanonicalEntry> expected;
	expected.reserve(entries_.size() + empty_dirs_.size());
	for (const Entry &ent : entries_)
	{
		if (ent.compression_method == kMethodDeflate &&
		    (C4ZipWriter::ShouldStoreUncompressed(ent.path) || ent.compressed_size >= ent.uncompressed_size))
		{
			return false;
		}
		CanonicalEntry exp;
		exp.path = ent.path;
		exp.comp_size = ent.compressed_size;
		exp.uncomp_size = ent.uncompressed_size;
		exp.crc32 = ent.crc32;
		exp.method = ent.compression_method;
		exp.is_executable = ent.is_executable;
		expected.push_back(std::move(exp));
	}
	for (const std::string &dir : empty_dirs_)
	{
		CanonicalEntry exp;
		exp.path = dir + "/";
		exp.is_dir = true;
		expected.push_back(std::move(exp));
	}
	// Files are in order already if the archive is ours, only empty directories have to move between them
	auto before = [](const CanonicalEntry &a, const CanonicalEntry &b) { return CanonicalLess(a.path, b.path); };
	if (!empty_dirs_.empty()) std::sort(expected.begin(), expected.end(), before);

	std::vector<uint8_t> actual;
	auto matches = [&](uint64_t offset, const std::vector<uint8_t> &bytes)
	{
		actual.resize(bytes.size());
		return ReadRawBytes(offset, actual.data(), actual.size()) && actual == bytes;
	};
	uint64_t offset = 0;
	for (size_t i = 0; i < expected.size(); ++i)
	{
		CanonicalEntry &exp = expected[i];
		exp.local_offset = offset;
		const std::vector<uint8_t> header = BuildLocalHeader(exp);
		if (!matches(offset, header) || (i > 0 && !before(expected[i - 1], exp))) return false;
		offset += header.size() + exp.comp_size;
	}
	const std::vector<uint8_t> trailer = BuildCentralDirectory(expected, offset);
	if (offset + trailer.size() != total_size_ || !matches(offset, trailer)) return false;

	// An engine built with a different zlib writes the same headers but other payloads, so
	// compress a sample again: the biggest entries of moderate size, or a bigger one if there are none.
	std::sort(probes.begin(), probes.end(), [this](int a, int b) {
		return entries_[a].uncompressed_size > entries_[b].uncompressed_size;
	});
	auto probe = std::find_if(probes.begin(), probes.end(), [this](int i) {
		return entries_[i].uncompressed_size <= kProbeMaxEntryBytes;
	});
	if (probe == probes.end()) --probe;
	std::vector<uint8_t> raw, stored, compressed;
	for (uint64_t probed = 0; probe != probes.end() && probed < kProbeTotalBytes; ++probe)
	{
		if (!ReadEntry(*probe, raw, nullptr, true, &stored)) return false;
		if (!DeflateRaw(raw.data(), raw.size(), compressed, kDeflateLevel) || compressed != stored) return false;
		probed += raw.size();
	}
	return true;
}

// ============================================================================
// C4ZipWriter
// ============================================================================

bool C4ZipWriter::ShouldStoreUncompressed(std::string_view path)
{
	const size_t dot = path.rfind('.');
	if (dot == std::string_view::npos || dot + 1 >= path.size()) return false;
	const std::string ext = AsciiLower(path.substr(dot + 1));
	return ext == "png"
		|| ext == "jpg"
		|| ext == "jpeg"
		|| ext == "ogg"
		|| ext == "mp3"
		|| ext == "webp"
		|| ext == "zip"
		|| ext == "gz"
		|| ext == "opus"
		|| ext == "flac"
		|| ext == "aac"
		|| ext == "m4a"
		|| ext == "mp4"
		|| ext == "webm";
}

bool C4ZipWriter::AddMemoryEntry(std::string_view zip_path, std::vector<uint8_t> data, bool is_executable)
{
	std::string norm;
	bool is_dir = false;
	if (!C4ZipArchive::NormalizePath(zip_path, norm, is_dir) || is_dir) return false;
	if (C4ZipArchive::IsJunkPath(norm)) return true;

	PendingItem item;
	item.source = PendingItem::Source::Memory;
	item.path = std::move(norm);
	item.mem_data = std::move(data);
	item.is_executable = is_executable;
	items_.push_back(std::move(item));
	return true;
}

bool C4ZipWriter::AddDiskFile(std::string_view zip_path, std::string disk_path, bool is_executable)
{
	std::string norm;
	bool is_dir = false;
	if (!C4ZipArchive::NormalizePath(zip_path, norm, is_dir) || is_dir) return false;
	if (C4ZipArchive::IsJunkPath(norm)) return true;

	PendingItem item;
	item.source = PendingItem::Source::DiskFile;
	item.path = std::move(norm);
	item.disk_path = std::move(disk_path);
	item.is_executable = is_executable;
	items_.push_back(std::move(item));
	return true;
}

bool C4ZipWriter::AddArchiveEntry(std::string_view zip_path, std::shared_ptr<C4ZipArchive> archive, int entry_index, bool is_executable)
{
	if (!archive || entry_index < 0 || static_cast<size_t>(entry_index) >= archive->Entries().size()) return false;
	std::string norm;
	bool is_dir = false;
	if (!C4ZipArchive::NormalizePath(zip_path, norm, is_dir) || is_dir) return false;
	if (C4ZipArchive::IsJunkPath(norm)) return true;

	PendingItem item;
	item.source = PendingItem::Source::ArchiveEntry;
	item.path = std::move(norm);
	item.archive = std::move(archive);
	item.archive_entry_index = entry_index;
	item.is_executable = is_executable;
	items_.push_back(std::move(item));
	return true;
}

bool C4ZipWriter::AddEmptyDir(std::string_view zip_path)
{
	std::string norm;
	bool is_dir = false;
	if (!C4ZipArchive::NormalizePath(zip_path, norm, is_dir)) return false;
	if (C4ZipArchive::IsJunkPath(norm)) return true;

	PendingItem item;
	item.source = PendingItem::Source::EmptyDir;
	item.path = norm + "/";
	items_.push_back(std::move(item));
	return true;
}

bool C4ZipWriter::AddDirectoryTree(const char *disk_dir, std::string_view zip_prefix)
{
	if (!disk_dir || !DirectoryExists(disk_dir)) return false;

	std::string prefix(zip_prefix);
	std::replace(prefix.begin(), prefix.end(), '\\', '/');
	while (!prefix.empty() && prefix.front() == '/') prefix.erase(prefix.begin());
	if (!prefix.empty() && prefix.back() != '/') prefix.push_back('/');

	bool has_children = false;
	DirectoryIterator it(disk_dir);
	for (; *it; ++it)
	{
		if (C4Group_TestIgnore(*it)) continue;
		const char *base = GetFilename(*it);
		if (!base || !base[0]) continue;
		std::string rel = prefix + base;
		if (C4ZipArchive::IsJunkPath(rel)) continue;

		has_children = true;
		if (DirectoryExists(*it))
		{
			if (!AddDirectoryTree(*it, rel)) return false;
		}
		else
		{
			bool is_exec = false;
#ifndef _WIN32
			is_exec = (access(*it, X_OK) == 0);
#endif
			if (!AddDiskFile(rel, *it, is_exec)) return false;
		}
	}

	if (!has_children && !prefix.empty())
	{
		AddEmptyDir(prefix);
	}
	return true;
}

bool C4ZipWriter::WriteToSink(const std::function<bool(const void *, size_t)> &write_fn,
                              const std::function<bool(const char *, int)> &progress_cb,
                              std::string *error) const
{
	// Deduplicate (last entry for a given path wins) and sort canonically by UTF-8 path.
	std::unordered_map<std::string, size_t> last_index;
	last_index.reserve(items_.size());
	for (size_t i = 0; i < items_.size(); ++i)
	{
		last_index[items_[i].path] = i;
	}

	std::vector<std::pair<int, const PendingItem *>> sorted; // with canonical tier
	sorted.reserve(last_index.size());
	for (size_t i = 0; i < items_.size(); ++i)
	{
		if (last_index[items_[i].path] == i)
		{
			sorted.emplace_back(CanonicalTier(items_[i].path), &items_[i]);
		}
	}
	std::sort(sorted.begin(), sorted.end(), [](const auto &a, const auto &b) {
		if (a.first != b.first) return a.first < b.first;
		return a.second->path < b.second->path;
	});

	std::vector<CanonicalEntry> cd_entries;
	cd_entries.reserve(sorted.size());

	uint64_t current_offset = 0;
	auto emit = [&](const void *data, size_t size) -> bool
	{
		if (size == 0) return true;
		if (!write_fn(data, size)) return false;
		current_offset += size;
		return true;
	};

	// Entries taken from an archive of our own keep their compressed bytes: compressing them again
	// would give the same result. Not worth checking the archive if there is little to compress.
	uint64_t archived_bytes = 0;
	for (const auto &[tier, item] : sorted)
	{
		if (item->source == PendingItem::Source::ArchiveEntry && !ShouldStoreUncompressed(item->path))
		{
			archived_bytes += item->archive->Entries()[item->archive_entry_index].uncompressed_size;
		}
	}
	const bool reuse_deflated = archived_bytes > 2 * kProbeTotalBytes;

	const size_t total_items = sorted.size();
	for (size_t idx = 0; idx < total_items; ++idx)
	{
		const PendingItem &item = *sorted[idx].second;
		if (item.path.size() > 0xffffu)
		{
			if (error) *error = "ZIP entry path exceeds 65535 bytes";
			return false;
		}

		const bool store = ShouldStoreUncompressed(item.path);
		std::vector<uint8_t> raw_buf;
		std::vector<uint8_t> deflated;
		const uint8_t *raw_ptr = nullptr;
		size_t raw_size = 0;

		if (item.source == PendingItem::Source::Memory)
		{
			raw_ptr = item.mem_data.data();
			raw_size = item.mem_data.size();
		}
		else if (item.source == PendingItem::Source::DiskFile)
		{
			if (!ReadEntireDiskFile(item.disk_path.c_str(), raw_buf, error))
			{
				return false;
			}
			raw_ptr = raw_buf.data();
			raw_size = raw_buf.size();
		}
		else if (item.source == PendingItem::Source::ArchiveEntry)
		{
			// Also unpacks the data when it is not needed to detect corruption
			const bool reuse = reuse_deflated && !store && item.archive->CanCopyDeflated();
			if (!item.archive->ReadEntry(item.archive_entry_index, raw_buf, error, true, reuse ? &deflated : nullptr))
			{
				return false;
			}
			raw_ptr = raw_buf.data();
			raw_size = raw_buf.size();
		}
		// EmptyDir has raw_size == 0

		uint32_t crc = 0;
		if (item.source == PendingItem::Source::ArchiveEntry)
			crc = item.archive->Entries()[item.archive_entry_index].crc32; // just verified by ReadEntry
		else if (raw_size > 0)
			crc = ComputeCrc32(raw_ptr, raw_size);
		uint16_t method = kMethodStore;
		const uint8_t *payload_ptr = raw_ptr;
		size_t payload_size = raw_size;

		if (item.source != PendingItem::Source::EmptyDir &&
		    raw_size > 0 &&
		    !store)
		{
			if (!deflated.empty() || (DeflateRaw(raw_ptr, raw_size, deflated, kDeflateLevel) && deflated.size() < raw_size))
			{
				method = kMethodDeflate;
				payload_ptr = deflated.data();
				payload_size = deflated.size();
			}
		}

		CanonicalEntry ent;
		ent.path = item.path;
		ent.local_offset = current_offset;
		ent.comp_size = payload_size;
		ent.uncomp_size = raw_size;
		ent.crc32 = crc;
		ent.method = method;
		ent.is_dir = item.source == PendingItem::Source::EmptyDir;
		ent.is_executable = item.is_executable;

		const std::vector<uint8_t> local_header = BuildLocalHeader(ent);
		if (!emit(local_header.data(), local_header.size()))
		{
			if (error) *error = "Failed writing ZIP local header";
			return false;
		}
		if (!emit(payload_ptr, payload_size))
		{
			if (error) *error = "Failed writing ZIP entry payload";
			return false;
		}

		cd_entries.push_back(std::move(ent));

		if (progress_cb && total_items > 0)
		{
			progress_cb(item.path.c_str(), static_cast<int>((100u * (idx + 1u)) / total_items));
		}
	}

	const std::vector<uint8_t> trailer = BuildCentralDirectory(cd_entries, current_offset);
	if (!emit(trailer.data(), trailer.size()))
	{
		if (error) *error = "Failed writing ZIP Central Directory";
		return false;
	}
	return true;
}

bool C4ZipWriter::WriteToFile(const char *dst_path,
                              const std::function<bool(const char *, int)> &progress_cb,
                              std::string *error) const
{
	if (!dst_path || !dst_path[0])
	{
		if (error) *error = "Empty destination ZIP path";
		return false;
	}

	FILE *fp = OpenFileWrite(dst_path);
	if (!fp)
	{
		if (error) *error = std::string("Cannot open destination ZIP for writing: ") + dst_path;
		return false;
	}

	auto write_fn = [fp](const void *data, size_t size) -> bool
	{
		return std::fwrite(data, 1, size, fp) == size;
	};

	const bool ok = WriteToSink(write_fn, progress_cb, error);
	const bool closed = (std::fclose(fp) == 0);
	if (!ok || !closed)
	{
		EraseFile(dst_path);
		if (ok && !closed && error) *error = "Failed closing destination ZIP file";
		return false;
	}
	return true;
}

bool C4ZipWriter::WriteToMemory(std::vector<uint8_t> &out,
                                const std::function<bool(const char *, int)> &progress_cb,
                                std::string *error) const
{
	out.clear();
	auto write_fn = [&out](const void *data, size_t size) -> bool
	{
		const auto *bytes = static_cast<const uint8_t *>(data);
		out.insert(out.end(), bytes, bytes + size);
		return true;
	};
	if (!WriteToSink(write_fn, progress_cb, error))
	{
		out.clear();
		return false;
	}
	return true;
}

bool C4Zip_PackDirectoryTo(const char *src_dir,
                           const char *dst_zip,
                           bool (*progress_cb)(const char *, int),
                           std::string *error)
{
	if (!src_dir || !dst_zip || !DirectoryExists(src_dir))
	{
		if (error) *error = "Source directory does not exist";
		return false;
	}
	if (FileExists(dst_zip))
	{
		if (error) *error = "Destination ZIP already exists";
		return false;
	}
	if (C4Group_TestIgnore(src_dir))
	{
		return true;
	}

	C4ZipWriter writer;
	if (!writer.AddDirectoryTree(src_dir))
	{
		if (error) *error = "Failed scanning source directory";
		return false;
	}

	std::string tmp_path(dst_zip);
	MakeTempFilename(&tmp_path);
	std::function<bool(const char *, int)> cb;
	if (progress_cb)
	{
		cb = [progress_cb](const char *name, int pct) { return progress_cb(name, pct); };
	}
	if (!writer.WriteToFile(tmp_path.c_str(), cb, error))
	{
		return false;
	}
	if (!RenameFile(tmp_path.c_str(), dst_zip))
	{
		EraseFile(tmp_path.c_str());
		if (error) *error = "Failed renaming temporary ZIP to destination";
		return false;
	}
	return true;
}
