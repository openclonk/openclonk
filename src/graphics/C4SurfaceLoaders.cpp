/*
 * OpenClonk, http://www.openclonk.org
 *
 * Copyright (c) 1998-2000, Matthes Bender
 * Copyright (c) 2001-2009, RedWolf Design GmbH, http://www.clonk.de/
 * Copyright (c) 2009-2016, The OpenClonk Team and contributors
 *
 * Distributed under the terms of the ISC license; see accompanying file
 * "COPYING" for details.
 *
 * "Clonk" is a registered trademark of Matthes Bender, used with permission.
 * See accompanying file "TRADEMARK" for details.
 *
 * To redistribute this file separately, substitute the full license texts
 * for the above references.
 */

/* Extension to C4Surface that handles bitmaps in C4Group files */

#include "C4Include.h"
#include "game/C4Application.h"
#include "c4group/C4Language.h"
#include "graphics/C4Surface.h"

#include "c4group/C4GroupSet.h"
#include "c4group/C4Group.h"
#include "c4group/C4Components.h"
#include "graphics/C4Draw.h"
#include "graphics/StdPNG.h"
#include "lib/StdColors.h"
#include <algorithm>
#include <atomic>
#include <cctype>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <system_error>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#ifndef _WIN32
#include <dirent.h>
#include <sys/stat.h>
#endif

bool C4Surface::LoadAny(C4Group &hGroup, const char *szName, bool fOwnPal, bool fNoErrIfNotFound, int iFlags)
{
	// Entry name
	std::string szFilename = szName ? szName : "";
	if (!*GetExtension(szFilename.c_str()))
	{
		// no extension: Default to extension that is found as file in group
		const char * const extensions[] = { "png", "bmp", "jpeg", "jpg", nullptr };
		int i = 0; const char *szExt;
		while ((szExt = extensions[i++]))
		{
			EnforceExtension(&szFilename, szExt);
			if (hGroup.FindEntry(szFilename.c_str())) break;
		}
	}
	// Load surface
	return Load(hGroup,szFilename.c_str(),fOwnPal,fNoErrIfNotFound,iFlags);
}


bool C4Surface::LoadAny(C4GroupSet &hGroupset, const char *szName, bool fOwnPal, bool fNoErrIfNotFound, int iFlags)
{
	// Entry name
	std::string szFilename = szName ? szName : "";
	C4Group * pGroup;
	if (!*GetExtension(szFilename.c_str()))
	{
		// no extension: Default to extension that is found as file in group
		const char * const extensions[] = { "png", "bmp", "jpeg", "jpg", nullptr };
		int i = 0; const char *szExt;
		while ((szExt = extensions[i++]))
		{
			EnforceExtension(&szFilename, szExt);
			pGroup = hGroupset.FindEntry(szFilename.c_str());
			if (pGroup) break;
		}
	}
	else
		pGroup = hGroupset.FindEntry(szFilename.c_str());
	if (!pGroup) return false;
	// Load surface
	return Load(*pGroup,szFilename.c_str(),fOwnPal,fNoErrIfNotFound,iFlags);
}

int C4Surface::PreferredScale = 0;

bool C4Surface::Load(C4Group &hGroup, const char *szFilename, bool, bool fNoErrIfNotFound, int iFlags)
{
	int ScaleToSet = 1;
	// Image is scaled?
	std::string strFilename;
	std::string strBasename = szFilename ? szFilename : ""; RemoveExtension(&strBasename);
	size_t extpos; int scale;
	if (((extpos = strBasename.rfind('.')) != std::string::npos) && (sscanf(strBasename.c_str()+extpos+1, "%d", &scale) == 1))
	{
		// Filename with scale information was passed. Just store scale.
		ScaleToSet = scale;
	}
	else
	{
		// a filename with out scale information was passed in
		// Look for scaled images
		const size_t base_length = strBasename.size();
		std::string strExtension(GetExtension(szFilename));
		// the plain image is enough for the preferred scale?
		const bool fPlainIsEnough = PreferredScale > 0 && PreferredScale <= 1 && hGroup.FindEntry(szFilename);
		if (!strExtension.empty() && !fPlainIsEnough)
		{
			std::string scaled_name;
			std::string wildcard(strBasename.c_str());
			wildcard += ".*.";
			wildcard += strExtension;
			// take the largest version, or with a preferred scale the smallest one that reaches it
			int best_scale = -1;
			auto is_better = [](int scale, int best) {
				if (best < 0) return true;
				if (PreferredScale <= 0) return scale > best;
				const bool fReaches = scale >= PreferredScale, fBestReaches = best >= PreferredScale;
				if (fReaches != fBestReaches) return fReaches;
				return fReaches ? scale < best : scale > best;
			};
			if (hGroup.FindEntry(wildcard.c_str(), &scaled_name))
			{
				do
				{
					int scale = -1;
					if (sscanf(scaled_name.c_str() + base_length + 1, "%d", &scale) == 1 && scale > 0)
						if (is_better(scale, best_scale))
						{
							best_scale = scale;
							ScaleToSet = best_scale;
							strFilename = scaled_name;
						}
				}
				while (hGroup.FindNextEntry(wildcard.c_str(), &scaled_name));
				if (best_scale > 0) szFilename = strFilename.c_str();
			}
		}
	}
	// Fast path: check if an active parallel C4ImagePreloader has already decoded this image on a worker thread
	if (auto *preloader = C4ImagePreloader::GetActive())
	{
		const char *ext = GetExtension(szFilename);
		if (SEqualNoCase(ext, "png") || SEqualNoCase(ext, "jpg") || SEqualNoCase(ext, "jpeg"))
		{
			std::string preload_key = C4ImagePreloader::MakeKey(hGroup.GetFullName(), szFilename);
			C4DecodedImage decoded;
			if (preloader->Take(preload_key, decoded))
			{
				bool fSuccess = CreateFromPixels(decoded.Wdt, decoded.Hgt, iFlags, decoded.Pixels.get());
				if (!fSuccess)
					LogF("%s: %s%c%s", LoadResStr("IDS_ERR_NOFILE"), hGroup.GetFullName().c_str(), (char) DirectorySeparator, szFilename);
				Scale = ScaleToSet;
				return fSuccess;
			}
			// Mark key consumed so background scanner does not decode it later after we load it synchronously
			preloader->MarkConsumed(preload_key);
		}
	}
	// Access entry
	if (!hGroup.AccessEntry(szFilename))
	{
		// file not found
		if (!fNoErrIfNotFound) LogF("%s: %s%c%s", LoadResStr("IDS_PRC_FILENOTFOUND"), hGroup.GetFullName().c_str(), (char) DirectorySeparator, szFilename);
		return false;
	}
	bool fSuccess = Read(hGroup, GetExtension(szFilename), iFlags);
	// loading error? log!
	if (!fSuccess)
		LogF("%s: %s%c%s", LoadResStr("IDS_ERR_NOFILE"), hGroup.GetFullName().c_str(), (char) DirectorySeparator, szFilename);
	// Work around the broken Default()-convention
	Scale = ScaleToSet;
	// done, success
	return fSuccess;
}

bool C4Surface::Read(CStdStream &hGroup, const char * extension, int iFlags)
{
	// determine file type by file extension and load accordingly
	if (SEqualNoCase(extension, "png"))
		return ReadPNG(hGroup, iFlags);
	else if (SEqualNoCase(extension, "jpeg")
	         || SEqualNoCase(extension, "jpg"))
		return ReadJPEG(hGroup, iFlags);
	else if (SEqualNoCase(extension, "bmp"))
		return ReadBMP(hGroup, iFlags);
	else
		return false;
}

static bool DecodePNGFromMemory(const uint8_t *pData, size_t iSize, C4DecodedImage &rOut)
{
	if (!pData || !iSize) return false;
	CPNGFile png;
	if (!png.Load(const_cast<unsigned char *>(pData), static_cast<int>(iSize))) return false;
	if (png.iWdt <= 0 || png.iHgt <= 0) return false;
	auto pixels = std::make_unique<uint32_t[]>(static_cast<size_t>(png.iWdt) * png.iHgt);
	for (unsigned long iY = 0; iY < png.iHgt; ++iY)
	{
		uint32_t *pRow = pixels.get() + static_cast<size_t>(iY) * png.iWdt;
#ifndef __BIG_ENDIAN__
		if (png.iClrType == PNG_COLOR_TYPE_RGB_ALPHA)
		{
			memcpy(pRow, png.GetRow(iY), static_cast<size_t>(png.iWdt) * sizeof(uint32_t));
			for (unsigned long iX = 0; iX < png.iWdt; ++iX)
			{
				if ((pRow[iX] >> 24) == 0x00) pRow[iX] = 0x00000000;
			}
		}
		else
#endif
		{
			for (unsigned long iX = 0; iX < png.iWdt; ++iX)
			{
				uint32_t dwCol = png.GetPix(iX, iY);
				if ((dwCol >> 24) == 0x00) dwCol = 0x00000000;
				pRow[iX] = dwCol;
			}
		}
	}
	rOut.Wdt = png.iWdt;
	rOut.Hgt = png.iHgt;
	rOut.Pixels = std::move(pixels);
	return true;
}

bool C4Surface::ReadPNG(CStdStream &hGroup, int iFlags)
{
	// create mem block
	size_t iSize = hGroup.AccessedEntrySize();
	if (!iSize) return false;
	std::unique_ptr<uint8_t[]> pData(new uint8_t[iSize]);
	// load file into mem
	hGroup.Read((void *) pData.get(), iSize);
	// decode PNG to RGBA buffer
	C4DecodedImage decoded;
	bool fSuccess = DecodePNGFromMemory(pData.get(), iSize, decoded);
	pData.reset();
	if (!fSuccess) return false;
	return CreateFromPixels(decoded.Wdt, decoded.Hgt, iFlags, decoded.Pixels.get());
}

bool C4Surface::SavePNG(C4Group &hGroup, const char *szFilename, bool fSaveAlpha, bool fSaveOverlayOnly)
{
	// Using temporary file at C4Group temp path
	std::string szTemp = C4Group_GetTempPath();
	szTemp += GetFilename(szFilename);
	MakeTempFilename(&szTemp);
	// Save to temporary file
	if (!C4Surface::SavePNG(szTemp.c_str(), fSaveAlpha, fSaveOverlayOnly, false)) return false;
	// Move temp file to group
	if (!hGroup.Move(szTemp.c_str(),GetFilename(szFilename))) return false;
	// Success
	return true;
}

/* JPEG loading */

// Some distributions ship jpeglib.h with extern "C", others don't - gah.
extern "C"
{
/* avoid conflict with conflicting FAR typedefs */
#undef FAR
#include <jpeglib.h>
}
#include <csetjmp>

// Straight from the libjpeg example
struct my_error_mgr
{
	struct jpeg_error_mgr pub;  /* "public" fields */
	jmp_buf setjmp_buffer;  /* for return to caller */
};

typedef struct my_error_mgr * my_error_ptr;

static void my_error_exit (j_common_ptr cinfo)
{
	/* cinfo->err really points to a my_error_mgr struct, so coerce pointer */
	my_error_ptr myerr = (my_error_ptr) cinfo->err;
	/* Always display the message. */
	/* We could postpone this until after returning, if we chose. */
	(*cinfo->err->output_message) (cinfo);
	/* Return control to the setjmp point */
	longjmp(myerr->setjmp_buffer, 1);
}
static void my_output_message (j_common_ptr cinfo)
{
	char buffer[JMSG_LENGTH_MAX];
	(*cinfo->err->format_message) (cinfo, buffer);
	LogF("libjpeg: %s", buffer);
}
static void jpeg_noop (j_decompress_ptr cinfo) {}
static const unsigned char end_of_input = JPEG_EOI;
static boolean fill_input_buffer (j_decompress_ptr cinfo)
{
	// The doc says to give fake end-of-inputs if there is no more data
	cinfo->src->next_input_byte = &end_of_input;
	cinfo->src->bytes_in_buffer = 1;
	return (boolean)true;
}
static void skip_input_data (j_decompress_ptr cinfo, long num_bytes)
{
	cinfo->src->next_input_byte += num_bytes;
	cinfo->src->bytes_in_buffer -= num_bytes;
	if (cinfo->src->bytes_in_buffer <= 0)
	{
		cinfo->src->next_input_byte = &end_of_input;
		cinfo->src->bytes_in_buffer = 1;
	}
}

static void my_output_message_silent (j_common_ptr) {}

static bool DecodeJPEGFromMemory(const uint8_t *pData, size_t size, C4DecodedImage &rOut, bool log_errors)
{
	if (!pData || !size) return false;
	struct jpeg_decompress_struct cinfo;
	struct my_error_mgr jerr;
	JSAMPARRAY buffer;
	int row_stride;
	cinfo.err = jpeg_std_error(&jerr.pub);
	jerr.pub.error_exit = my_error_exit;
	jerr.pub.output_message = log_errors ? my_output_message : my_output_message_silent;
	// Keep pixel buffer as a raw pointer declared before setjmp so longjmp from libjpeg
	// never skips a C++ destructor (no UB or leak on corrupt JPEGs).
	uint32_t * volatile raw_pixels = nullptr;
	if (setjmp(jerr.setjmp_buffer))
	{
		delete[] raw_pixels;
		jpeg_destroy_decompress(&cinfo);
		return false;
	}
	jpeg_create_decompress(&cinfo);

	jpeg_source_mgr blub;
	cinfo.src = &blub;
	blub.next_input_byte = pData;
	blub.bytes_in_buffer = size;
	blub.init_source = jpeg_noop;
	blub.fill_input_buffer = fill_input_buffer;
	blub.skip_input_data = skip_input_data;
	blub.resync_to_restart = jpeg_resync_to_restart;
	blub.term_source = jpeg_noop;

	jpeg_read_header(&cinfo, (boolean)true);
	cinfo.out_color_space = JCS_RGB;
	jpeg_start_decompress(&cinfo);

	const unsigned int w = cinfo.output_width;
	const unsigned int h = cinfo.output_height;
	if (!w || !h)
	{
		jpeg_destroy_decompress(&cinfo);
		return false;
	}
	raw_pixels = new uint32_t[static_cast<size_t>(w) * h];
	row_stride = w * cinfo.output_components;
	buffer = (*cinfo.mem->alloc_sarray)
	         ((j_common_ptr) &cinfo, JPOOL_IMAGE, row_stride, 1);
	while (cinfo.output_scanline < h)
	{
		jpeg_read_scanlines(&cinfo, buffer, 1);
		uint32_t *pRow = raw_pixels + static_cast<size_t>(cinfo.output_scanline - 1) * w;
		const unsigned char *src = buffer[0];
		for (unsigned int i = 0; i < w; ++i, src += cinfo.output_components)
		{
			pRow[i] = C4RGB(src[0], src[1], src[2]);
		}
	}
	jpeg_finish_decompress(&cinfo);
	jpeg_destroy_decompress(&cinfo);
	rOut.Wdt = static_cast<int>(w);
	rOut.Hgt = static_cast<int>(h);
	rOut.Pixels.reset(raw_pixels);
	return true;
}

bool C4Surface::ReadJPEG(CStdStream &hGroup, int iFlags)
{
	// create mem block
	size_t size = hGroup.AccessedEntrySize();
	if (!size) return false;
	std::unique_ptr<uint8_t[]> pData(new uint8_t[size]);
	// load file into mem
	hGroup.Read(pData.get(), size);
	C4DecodedImage decoded;
	bool ok = DecodeJPEGFromMemory(pData.get(), size, decoded, true);
	pData.reset();
	if (!ok) return false;
	return CreateFromPixels(decoded.Wdt, decoded.Hgt, iFlags, decoded.Pixels.get());
}

uint32_t C4DecodedImage::ComputeAverageColor() const
{
	if (!Pixels || Wdt <= 0 || Hgt <= 0) return 0;
	uint64_t avg_c[4] = { 0, 0, 0, 0 };
	const size_t count = static_cast<size_t>(Wdt) * Hgt;
	const uint32_t *p = Pixels.get();
	for (size_t i = 0; i < count; ++i)
	{
		const uint32_t c = p[i];
		avg_c[0] += c & 0xff;
		avg_c[1] += (c >> 8) & 0xff;
		avg_c[2] += (c >> 16) & 0xff;
		avg_c[3] += (c >> 24) & 0xff;
	}
	const double dcount = static_cast<double>(count);
	const uint32_t c0 = static_cast<uint32_t>(avg_c[0] / dcount + 0.5);
	const uint32_t c1 = static_cast<uint32_t>(avg_c[1] / dcount + 0.5);
	const uint32_t c2 = static_cast<uint32_t>(avg_c[2] / dcount + 0.5);
	const uint32_t c3 = static_cast<uint32_t>(avg_c[3] / dcount + 0.5);
	return c0 | (c1 << 8) | (c2 << 16) | (c3 << 24);
}

uint64_t C4DecodedImage::ComputePixelFingerprint() const
{
	if (!Pixels || Wdt <= 0 || Hgt <= 0) return 0;
	uint64_t h = 14695981039346656037ull;
	auto mix64 = [&h](uint64_t v)
	{
		h ^= v;
		h *= 1099511628211ull;
	};
	mix64(static_cast<uint64_t>(static_cast<uint32_t>(Wdt)) | (static_cast<uint64_t>(static_cast<uint32_t>(Hgt)) << 32));
	const size_t count = static_cast<size_t>(Wdt) * static_cast<size_t>(Hgt);
	const uint32_t *p = Pixels.get();
	size_t i = 0;
	for (; i + 1 < count; i += 2)
	{
		uint64_t pair = static_cast<uint64_t>(p[i]) | (static_cast<uint64_t>(p[i + 1]) << 32);
		mix64(pair);
	}
	if (i < count)
		mix64(static_cast<uint64_t>(p[i]));
	return h ? h : 1ull;
}

bool C4Surface::DecodeImageFromMemory(const uint8_t *pData, size_t iSize, const char *szExt, C4DecodedImage &rOut)
{
	if (!szExt) return false;
	if (SEqualNoCase(szExt, "png"))
		return DecodePNGFromMemory(pData, iSize, rOut);
	if (SEqualNoCase(szExt, "jpeg") || SEqualNoCase(szExt, "jpg"))
		return DecodeJPEGFromMemory(pData, iSize, rOut, false);
	return false;
}

bool C4Surface::DecodeImageFromFile(const char *szPath, const char *szExt, C4DecodedImage &rOut)
{
	if (!szPath || !*szPath) return false;
	StdBuf buf;
	if (!buf.LoadFromFile(szPath)) return false;
	return DecodeImageFromMemory(static_cast<const uint8_t *>(buf.getData()), buf.getSize(), szExt, rOut);
}

namespace
{
	C4ImagePreloader *g_active_preloader = nullptr;

	std::string NormalizeImageKey(const std::string &path)
	{
		std::string key;
		key.reserve(path.size());
		for (unsigned char ch : path)
		{
			if (ch == '/' || ch == '\\') ch = static_cast<unsigned char>(DirectorySeparator);
			key.push_back(static_cast<char>(std::tolower(ch)));
		}
		return key;
	}

	bool IsPreloadableImageExt(const char *ext)
	{
		return ext && (SEqualNoCase(ext, "png") || SEqualNoCase(ext, "jpg") || SEqualNoCase(ext, "jpeg"));
	}

	// Filter out scenario/preview/shape images that are never loaded through C4Surface def/material loaders
	bool ShouldSkipPreloadFilename(const char *fn)
	{
		if (!fn || !*fn) return true;
		if (WildcardMatch("*" C4CFN_MaterialShapeFiles, fn)) return true;
		if (WildcardMatch("Title.*", fn) || WildcardMatch("Loader*.*", fn) ||
		    WildcardMatch("Landscape*.*", fn) || WildcardMatch("Map.*", fn) ||
		    WildcardMatch("MapFg.*", fn) || WildcardMatch("MapBg.*", fn) ||
		    WildcardMatch("Preview.*", fn))
			return true;
		return false;
	}

	// Silent, thread-safe directory listing that never calls C4Log / MessageBoard from background threads.
	void ListDirectorySilent(const std::string &dir, std::vector<std::string> &out_files, std::vector<std::string> &out_subdirs)
	{
#ifdef _WIN32
		std::string pattern = dir;
		AppendBackslash(pattern);
		pattern += "*";
		WIN32_FIND_DATAW ffd;
		HANDLE hFind = FindFirstFileW(GetWideChar(pattern.c_str()), &ffd);
		if (hFind == INVALID_HANDLE_VALUE) return;
		do
		{
			std::string name = WStrToString(ffd.cFileName);
			if (name == "." || name == ".." || C4Group_TestIgnore(name.c_str())) continue;
			std::string full = dir;
			AppendBackslash(full);
			full += name;
			if (ffd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
				out_subdirs.push_back(std::move(full));
			else
				out_files.push_back(std::move(full));
		} while (FindNextFileW(hFind, &ffd));
		FindClose(hFind);
#else
		DIR *d = opendir(dir.c_str());
		if (!d) return;
		while (struct dirent *ent = readdir(d))
		{
			const char *name = ent->d_name;
			if (!name || (name[0] == '.' && (name[1] == '\0' || (name[1] == '.' && name[2] == '\0')))) continue;
			if (C4Group_TestIgnore(name)) continue;
			std::string full = dir;
			AppendBackslash(full);
			full += name;
			struct stat st;
			if (stat(full.c_str(), &st) == 0)
			{
				if (S_ISDIR(st.st_mode))
					out_subdirs.push_back(std::move(full));
				else if (S_ISREG(st.st_mode))
					out_files.push_back(std::move(full));
			}
		}
		closedir(d);
#endif
		std::sort(out_subdirs.begin(), out_subdirs.end());
		std::sort(out_files.begin(), out_files.end());
	}
}

struct C4ImagePreloader::Impl
{
	static constexpr size_t kMaxDecodedBytes = 64u * 1024u * 1024u;

	struct Slot
	{
		std::string key;
		std::string file_path;
		StdBuf raw_bytes;
		std::string ext;
		std::atomic<bool> claimed{false};
		std::mutex done_mtx;
		std::condition_variable done_cv;
		bool done{false};
		bool ok{false};
		size_t accounted_bytes{0}; // guarded solely by Impl::queue_mtx
		C4DecodedImage decoded;

		void Execute(Impl *owner, bool account_budget)
		{
			C4DecodedImage result;
			bool success = false;
			if (!raw_bytes.isNull())
			{
				success = C4Surface::DecodeImageFromMemory(static_cast<const uint8_t *>(raw_bytes.getData()), raw_bytes.getSize(), ext.c_str(), result);
				raw_bytes.Clear();
			}
			else if (!file_path.empty())
			{
				success = C4Surface::DecodeImageFromFile(file_path.c_str(), ext.c_str(), result);
			}
			if (account_budget && success && owner)
			{
				const size_t bytes = static_cast<size_t>(result.Wdt) * static_cast<size_t>(result.Hgt) * sizeof(uint32_t);
				std::lock_guard<std::mutex> qlk(owner->queue_mtx);
				// Only charge the budget if this slot hasn't already been marked consumed while decoding
				if (!owner->consumed_keys.count(key))
				{
					accounted_bytes = bytes;
					owner->decoded_bytes += bytes;
				}
			}
			{
				std::lock_guard<std::mutex> lk(done_mtx);
				if (success) decoded = std::move(result);
				ok = success;
				done = true;
			}
			done_cv.notify_all();
		}
	};

	std::mutex queue_mtx;
	std::condition_variable queue_cv;
	std::deque<std::shared_ptr<Slot>> queue;
	std::unordered_map<std::string, std::shared_ptr<Slot>> slots;
	std::unordered_set<std::string> consumed_keys;
	size_t decoded_bytes{0};
	std::vector<std::thread> workers;
	std::mutex scan_mtx;
	std::condition_variable scan_cv;
	std::deque<std::string> scan_roots;
	std::thread scanner;
	bool stopping{false};

	Impl()
	{
		unsigned hw = std::thread::hardware_concurrency();
		unsigned num_workers = hw > 2 ? std::min<unsigned>(8, hw - 1) : 2;
		workers.reserve(num_workers);
		for (unsigned i = 0; i < num_workers; ++i)
		{
			try
			{
				workers.emplace_back([this]() { WorkerLoop(); });
			}
			catch (const std::system_error &)
			{
				break;
			}
		}
	}

	~Impl()
	{
		{
			std::lock_guard<std::mutex> lk(scan_mtx);
			std::lock_guard<std::mutex> qlk(queue_mtx);
			stopping = true;
			scan_roots.clear();
			queue.clear();
		}
		scan_cv.notify_all();
		queue_cv.notify_all();
		if (scanner.joinable()) scanner.join();
		for (auto &t : workers)
		{
			if (t.joinable()) t.join();
		}
	}

	void ScanDirectoryTree(const std::string &root_dir)
	{
		if (root_dir.empty()) return;
		std::vector<std::string> dirs;
		dirs.push_back(root_dir);
		while (!dirs.empty())
		{
			{
				std::lock_guard<std::mutex> lk(queue_mtx);
				if (stopping) return;
			}
			std::string cur = std::move(dirs.back());
			dirs.pop_back();
			std::vector<std::string> files, subdirs;
			ListDirectorySilent(cur, files, subdirs);
			for (const auto &full : files)
			{
				const char *fn = GetFilename(full.c_str());
				if (ShouldSkipPreloadFilename(fn)) continue;
				const char *ext = GetExtension(fn);
				if (IsPreloadableImageExt(ext))
				{
					auto slot = std::make_shared<Slot>();
					slot->file_path = full;
					slot->ext = ext;
					EnqueueSlot(NormalizeImageKey(full), std::move(slot));
				}
			}
			// Push subdirs in reverse so LIFO traversal visits directories in C4Group order
			for (auto rit = subdirs.rbegin(); rit != subdirs.rend(); ++rit)
			{
				dirs.push_back(std::move(*rit));
			}
		}
	}

	void ScannerLoop()
	{
		for (;;)
		{
			std::string root;
			{
				std::unique_lock<std::mutex> lk(scan_mtx);
				scan_cv.wait(lk, [this]() { return stopping || !scan_roots.empty(); });
				if (stopping) return;
				root = std::move(scan_roots.front());
				scan_roots.pop_front();
			}
			ScanDirectoryTree(root);
		}
	}

	void EnqueueRootAsync(const char *szRootDir)
	{
		if (!szRootDir || !*szRootDir) return;
		{
			std::lock_guard<std::mutex> lk(scan_mtx);
			if (stopping) return;
			if (!scanner.joinable())
			{
				try
				{
					scanner = std::thread([this]() { ScannerLoop(); });
				}
				catch (const std::system_error &)
				{
					return;
				}
			}
			scan_roots.emplace_back(szRootDir);
		}
		scan_cv.notify_one();
	}

	void WorkerLoop()
	{
		for (;;)
		{
			std::shared_ptr<Slot> slot;
			{
				std::unique_lock<std::mutex> lk(queue_mtx);
				queue_cv.wait(lk, [this]() {
					return stopping || (!queue.empty() && decoded_bytes < kMaxDecodedBytes);
				});
				if (stopping) return;
				slot = std::move(queue.front());
				queue.pop_front();
			}
			if (slot && !slot->claimed.exchange(true, std::memory_order_acq_rel))
			{
				slot->Execute(this, true);
			}
		}
	}

	void EnqueueSlot(const std::string &key, std::shared_ptr<Slot> slot)
	{
		{
			std::lock_guard<std::mutex> lk(queue_mtx);
			if (stopping || consumed_keys.count(key) || slots.find(key) != slots.end()) return;
			slot->key = key;
			slots.emplace(key, slot);
			queue.push_back(std::move(slot));
		}
		queue_cv.notify_one();
	}

	void MarkConsumed(const std::string &key)
	{
		bool freed = false;
		{
			std::lock_guard<std::mutex> lk(queue_mtx);
			consumed_keys.insert(key);
			auto it = slots.find(key);
			if (it != slots.end())
			{
				auto slot = std::move(it->second);
				slots.erase(it);
				// Prevent any worker from decoding this slot if not yet claimed
				slot->claimed.exchange(true, std::memory_order_acq_rel);
				if (slot->accounted_bytes)
				{
					if (decoded_bytes >= slot->accounted_bytes) decoded_bytes -= slot->accounted_bytes;
					else decoded_bytes = 0;
					slot->accounted_bytes = 0;
					freed = true;
				}
			}
		}
		if (freed) queue_cv.notify_all();
	}

	bool Take(const std::string &key, C4DecodedImage &rOut)
	{
		std::shared_ptr<Slot> slot;
		{
			std::lock_guard<std::mutex> lk(queue_mtx);
			consumed_keys.insert(key);
			auto it = slots.find(key);
			if (it == slots.end()) return false;
			slot = std::move(it->second);
			slots.erase(it);
		}
		// If no worker has claimed this slot yet, decode inline immediately (zero head-of-line wait)
		if (!slot->claimed.exchange(true, std::memory_order_acq_rel))
		{
			slot->Execute(this, false);
		}
		else
		{
			{
				std::unique_lock<std::mutex> lk(slot->done_mtx);
				slot->done_cv.wait(lk, [&slot]() { return slot->done; });
			}
			bool freed = false;
			{
				std::lock_guard<std::mutex> qlk(queue_mtx);
				if (slot->accounted_bytes)
				{
					if (decoded_bytes >= slot->accounted_bytes) decoded_bytes -= slot->accounted_bytes;
					else decoded_bytes = 0;
					slot->accounted_bytes = 0;
					freed = true;
				}
			}
			if (freed) queue_cv.notify_all();
		}
		if (!slot->ok) return false;
		rOut = std::move(slot->decoded);
		return true;
	}
};

C4ImagePreloader::C4ImagePreloader() : p(std::make_unique<Impl>())
{
	pPrevActive = g_active_preloader;
	g_active_preloader = this;
}

C4ImagePreloader::~C4ImagePreloader()
{
	assert(g_active_preloader == this);
	if (g_active_preloader == this)
		g_active_preloader = pPrevActive;
}

bool C4ImagePreloader::CanPreload()
{
#ifdef USE_CONSOLE
	return false;
#else
	return C4Application::Instance().pDraw && C4Application::Instance().pDraw->DeviceReady();
#endif
}

C4ImagePreloader *C4ImagePreloader::GetActive()
{
	return g_active_preloader;
}

bool C4ImagePreloader::TryTakeActive(const std::string &key, C4DecodedImage &rOut)
{
	return g_active_preloader ? g_active_preloader->Take(key, rOut) : false;
}

void C4ImagePreloader::MarkConsumed(const std::string &key)
{
	p->MarkConsumed(NormalizeImageKey(key));
}

std::string C4ImagePreloader::MakeKey(const std::string &group_full_name, const char *entry_name)
{
	std::string full = group_full_name;
	AppendBackslash(full);
	if (entry_name) full += entry_name;
	return NormalizeImageKey(full);
}

void C4ImagePreloader::EnqueueMemory(const std::string &key, StdBuf raw_bytes, std::string ext)
{
	auto slot = std::make_shared<Impl::Slot>();
	slot->raw_bytes = std::move(raw_bytes);
	slot->ext = std::move(ext);
	p->EnqueueSlot(NormalizeImageKey(key), std::move(slot));
}

void C4ImagePreloader::EnqueueDirectoryTree(const char *szRootDir)
{
	if (!szRootDir) return;
	p->ScanDirectoryTree(szRootDir);
}

void C4ImagePreloader::EnqueueDirectoryTreeAsync(const char *szRootDir)
{
	p->EnqueueRootAsync(szRootDir);
}

void C4ImagePreloader::EnqueueGroupImages(C4Group &hGroup)
{
	if (!hGroup.IsPacked()) return;
	std::vector<std::string> names;
	std::string name;
	hGroup.ResetSearch();
	while (hGroup.FindNextEntry("*", &name))
	{
		if (IsPreloadableImageExt(GetExtension(name.c_str())))
			names.push_back(name);
	}
	if (names.size() < 2) return;
	const std::string group_full = hGroup.GetFullName();
	for (const auto &entry : names)
	{
		StdBuf buf;
		if (hGroup.LoadEntry(entry.c_str(), &buf))
		{
			EnqueueMemory(MakeKey(group_full, entry.c_str()), std::move(buf), GetExtension(entry.c_str()));
		}
	}
}

bool C4ImagePreloader::Take(const std::string &key, C4DecodedImage &rOut)
{
	return p->Take(NormalizeImageKey(key), rOut);
}

namespace
{
	struct MaterialTexCacheState
	{
		std::atomic<bool> enabled{false};
		std::atomic<bool> stop_requested{false};
		std::atomic<bool> paused{false};
		std::mutex pause_mtx;
		std::condition_variable pause_cv;
		std::mutex mtx;
		std::unordered_map<std::string, C4CachedMaterialTexture> entries;
		std::unordered_set<std::string> started_dirs;
		std::unordered_set<std::string> completed_dirs;
		std::mutex worker_mtx;
		std::vector<std::thread> workers;

		~MaterialTexCacheState()
		{
			StopWorkers();
		}

		bool WaitIfPaused()
		{
			if (!paused.load(std::memory_order_acquire))
				return !stop_requested.load(std::memory_order_acquire);
			std::unique_lock<std::mutex> lk(pause_mtx);
			pause_cv.wait(lk, [this]() {
				return stop_requested.load(std::memory_order_acquire) || !paused.load(std::memory_order_acquire);
			});
			return !stop_requested.load(std::memory_order_acquire);
		}

		void StopWorkers()
		{
			stop_requested.store(true, std::memory_order_release);
			{
				std::lock_guard<std::mutex> lk(pause_mtx);
				paused.store(false, std::memory_order_release);
			}
			pause_cv.notify_all();
			std::vector<std::thread> to_join;
			{
				std::lock_guard<std::mutex> lk(worker_mtx);
				to_join.swap(workers);
			}
			for (auto &t : to_join)
			{
				if (t.joinable()) t.join();
			}
		}

		void PrewarmDir(std::string dir_path)
		{
#ifdef _WIN32
			SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
#endif
			std::vector<std::string> files;
			std::vector<std::string> subdirs;
			ListDirectorySilent(dir_path, files, subdirs);

			struct Job { std::string full_path; std::string key; std::string ext; };
			std::vector<Job> jobs;
			for (const auto &full : files)
			{
				const char *fn = GetFilename(full.c_str());
				if (ShouldSkipPreloadFilename(fn)) continue;
				const char *ext = GetExtension(fn);
				if (!IsPreloadableImageExt(ext)) continue;
				jobs.push_back({full, NormalizeImageKey(full), ext});
			}
			if (jobs.empty()) return;

			std::atomic<size_t> next_job{0};
			std::atomic<bool> all_stored{true};
			const size_t hw = std::max<size_t>(1, std::thread::hardware_concurrency());
			const size_t n_threads = std::min<size_t>(std::min<size_t>(hw, 2), jobs.size());

			auto decode_loop = [&]()
			{
#ifdef _WIN32
				SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
#endif
				for (;;)
				{
					if (!WaitIfPaused())
						return;
					const size_t idx = next_job.fetch_add(1, std::memory_order_relaxed);
					if (idx >= jobs.size()) return;
					const auto &job = jobs[idx];
					{
						std::lock_guard<std::mutex> lk(mtx);
						if (entries.find(job.key) != entries.end())
							continue;
					}
					uint64_t file_size = 0;
					int64_t file_mtime = 0;
					if (!C4MaterialTextureCache::GetFileStamp(job.full_path.c_str(), file_size, file_mtime))
					{
						all_stored.store(false, std::memory_order_relaxed);
						continue;
					}
					C4DecodedImage decoded;
					if (!C4Surface::DecodeImageFromFile(job.full_path.c_str(), job.ext.c_str(), decoded))
					{
						all_stored.store(false, std::memory_order_relaxed);
						continue;
					}
					C4CachedMaterialTexture cached;
					cached.Wdt = decoded.Wdt;
					cached.Hgt = decoded.Hgt;
					cached.AvgColor = decoded.ComputeAverageColor();
					cached.Fingerprint = decoded.ComputePixelFingerprint();
					cached.SourcePath = job.full_path;
					cached.FileSize = file_size;
					cached.FileMtime = file_mtime;
					auto shared_pixels = std::make_shared<C4SharedPixels>();
					shared_pixels->Data = std::move(decoded.Pixels);
					cached.Pixels = std::move(shared_pixels);
					{
						std::lock_guard<std::mutex> lk(mtx);
						if (entries.find(job.key) == entries.end())
						{
							if (entries.size() < 256)
								entries.emplace(job.key, std::move(cached));
							else
								all_stored.store(false, std::memory_order_relaxed);
						}
					}
				}
			};

			std::vector<std::thread> helpers;
			for (size_t i = 1; i < n_threads; ++i)
			{
				try { helpers.emplace_back(decode_loop); }
				catch (const std::system_error &) { break; }
			}
			decode_loop();
			for (auto &t : helpers)
				t.join();
			if (!stop_requested.load(std::memory_order_acquire)
				&& next_job.load(std::memory_order_relaxed) >= jobs.size()
				&& all_stored.load(std::memory_order_relaxed))
			{
				std::lock_guard<std::mutex> lk(mtx);
				completed_dirs.insert(NormalizeImageKey(dir_path));
			}
		}
	};

	MaterialTexCacheState &GetMatTexCache()
	{
		// Intentionally immortal singleton; normal teardown happens explicitly in C4MaterialTextureCache::Shutdown().
		static auto *st = new MaterialTexCacheState();
		return *st;
	}
}

void C4MaterialTextureCache::SetEnabled(bool enabled)
{
	GetMatTexCache().enabled.store(enabled, std::memory_order_release);
}

bool C4MaterialTextureCache::IsEnabled()
{
	return GetMatTexCache().enabled.load(std::memory_order_acquire);
}

void C4MaterialTextureCache::SetPaused(bool paused)
{
	auto &st = GetMatTexCache();
	{
		std::lock_guard<std::mutex> lk(st.pause_mtx);
		st.paused.store(paused, std::memory_order_release);
	}
	if (!paused)
		st.pause_cv.notify_all();
}

void C4MaterialTextureCache::PrewarmDirectoryAsync(const char *szDir)
{
#ifndef USE_CONSOLE
	if (!szDir || !*szDir) return;
	auto &st = GetMatTexCache();
	st.stop_requested.store(false, std::memory_order_release);
	st.enabled.store(true, std::memory_order_release);
	const std::string key = NormalizeImageKey(szDir);
	{
		std::lock_guard<std::mutex> lk(st.mtx);
		if (!st.started_dirs.insert(key).second)
			return;
	}
	std::string dir_copy(szDir);
	std::lock_guard<std::mutex> lk(st.worker_mtx);
	try
	{
		st.workers.emplace_back([&st, dir = std::move(dir_copy)]() mutable {
			st.PrewarmDir(std::move(dir));
		});
	}
	catch (const std::system_error &)
	{
		std::lock_guard<std::mutex> lk2(st.mtx);
		st.started_dirs.erase(key);
	}
#else
	(void)szDir;
#endif
}

bool C4MaterialTextureCache::IsTrackedDir(const char *szDir)
{
	if (!szDir || !*szDir) return false;
	auto &st = GetMatTexCache();
	if (!st.enabled.load(std::memory_order_acquire)) return false;
	const std::string key = NormalizeImageKey(szDir);
	std::lock_guard<std::mutex> lk(st.mtx);
	return st.started_dirs.find(key) != st.started_dirs.end();
}

bool C4MaterialTextureCache::HasPrewarmedDir(const char *szDir)
{
	if (!szDir || !*szDir) return false;
	auto &st = GetMatTexCache();
	if (!st.enabled.load(std::memory_order_acquire)) return false;
	const std::string key = NormalizeImageKey(szDir);
	std::lock_guard<std::mutex> lk(st.mtx);
	return st.completed_dirs.find(key) != st.completed_dirs.end();
}

bool C4MaterialTextureCache::GetFileStamp(const char *path, uint64_t &out_size, int64_t &out_mtime)
{
	if (!path || !*path) return false;
#ifdef _WIN32
	WIN32_FILE_ATTRIBUTE_DATA fad{};
	if (!GetFileAttributesExW(GetWideChar(path), GetFileExInfoStandard, &fad))
		return false;
	if (fad.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
		return false;
	out_size = (static_cast<uint64_t>(fad.nFileSizeHigh) << 32) | fad.nFileSizeLow;
	out_mtime = (static_cast<int64_t>(fad.ftLastWriteTime.dwHighDateTime) << 32) | fad.ftLastWriteTime.dwLowDateTime;
	return true;
#else
	struct stat st{};
	if (stat(path, &st) != 0 || S_ISDIR(st.st_mode))
		return false;
	out_size = static_cast<uint64_t>(st.st_size);
	out_mtime = static_cast<int64_t>(st.st_mtime);
	return true;
#endif
}

bool C4MaterialTextureCache::TryGet(const std::string &key, C4CachedMaterialTexture &rOut)
{
	auto &st = GetMatTexCache();
	if (!st.enabled.load(std::memory_order_acquire)) return false;
	const std::string norm = NormalizeImageKey(key);
	C4CachedMaterialTexture candidate;
	{
		std::lock_guard<std::mutex> lk(st.mtx);
		auto it = st.entries.find(norm);
		if (it == st.entries.end()) return false;
		candidate = it->second;
	}
	uint64_t cur_size = 0;
	int64_t cur_mtime = 0;
	if (candidate.SourcePath.empty()
		|| !GetFileStamp(candidate.SourcePath.c_str(), cur_size, cur_mtime)
		|| cur_size != candidate.FileSize
		|| cur_mtime != candidate.FileMtime)
	{
		std::lock_guard<std::mutex> lk(st.mtx);
		auto it = st.entries.find(norm);
		if (it != st.entries.end()
			&& it->second.FileSize == candidate.FileSize
			&& it->second.FileMtime == candidate.FileMtime)
		{
			st.entries.erase(it);
		}
		return false;
	}
	rOut = std::move(candidate);
	return true;
}

void C4MaterialTextureCache::Store(const std::string &key, C4CachedMaterialTexture entry)
{
	auto &st = GetMatTexCache();
	if (!st.enabled.load(std::memory_order_acquire)) return;
	const std::string norm = NormalizeImageKey(key);
	std::lock_guard<std::mutex> lk(st.mtx);
	auto it = st.entries.find(norm);
	if (it != st.entries.end())
	{
		it->second = std::move(entry);
	}
	else if (st.entries.size() < 256)
	{
		st.entries.emplace(norm, std::move(entry));
	}
}

void C4MaterialTextureCache::ClearSurfaces()
{
	auto &st = GetMatTexCache();
	std::lock_guard<std::mutex> lk(st.mtx);
	for (auto &kv : st.entries)
		kv.second.Surface.reset();
}

void C4MaterialTextureCache::Shutdown()
{
	auto &st = GetMatTexCache();
	st.enabled.store(false, std::memory_order_release);
	st.StopWorkers();
	std::lock_guard<std::mutex> lk(st.mtx);
	st.entries.clear();
	st.started_dirs.clear();
	st.completed_dirs.clear();
}
