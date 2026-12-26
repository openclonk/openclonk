/*
 * OpenClonk, http://www.openclonk.org
 *
 * Distributed under the terms of the ISC license; see accompanying file
 * "COPYING" for details.
 */

/* Random-access ZIP archive reader and canonical deterministic ZIP writer for C4Group */

#ifndef INC_C4ZipArchive
#define INC_C4ZipArchive

#include <cstdint>
#include <cstdio>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

class C4ZipArchive
{
public:
	struct Entry
	{
		std::string path; // Normalized UTF-8 path with '/' separators, no leading/trailing '/'
		uint64_t local_header_offset = 0;
		uint64_t compressed_size = 0;
		uint64_t uncompressed_size = 0;
		uint32_t crc32 = 0;
		uint16_t compression_method = 0;
		bool is_executable = false;
	};

	struct ChildEntry
	{
		std::string name; // Direct child name (basename)
		bool is_dir = false;
		int entry_index = -1; // Index into Entries() when !is_dir, else -1
		uint64_t uncompressed_size = 0;
		bool is_executable = false;
	};

	C4ZipArchive() = default;
	~C4ZipArchive();

	C4ZipArchive(const C4ZipArchive &) = delete;
	C4ZipArchive &operator=(const C4ZipArchive &) = delete;

	static bool IsZipMagic(const uint8_t *data, size_t size);
	static bool IsZipFile(const char *path);

	static std::shared_ptr<C4ZipArchive> Open(const char *path, std::string *error = nullptr);
	static std::shared_ptr<C4ZipArchive> OpenCached(const char *path, std::string *error = nullptr);
	static std::shared_ptr<C4ZipArchive> OpenFromMemory(std::vector<uint8_t> data, std::string *error = nullptr);
	static void InvalidateCache(const char *path);
	static void ClearCache();

	// List direct children under a directory prefix ("" for root, or "SubDir/" / "SubDir").
	const std::vector<ChildEntry> &ListChildren(std::string_view prefix) const;
	bool HasDirectory(std::string_view prefix) const;

	// Zero-copy view for STORE entries when archive is memory-mapped or in-memory.
	// Returns nullptr for DEFLATE entries or non-mapped FILE* archives.
	const uint8_t *GetStoredEntryView(int entry_index, size_t &size_out) const;

	// Read raw compressed/stored bytes from the start of an entry's payload (for magic sniffing).
	bool PeekEntryHeaderBytes(int entry_index, uint8_t *out, size_t max_bytes, size_t &got_out) const;

	// Read and decompress (if needed) an entry by index.
	// When verify_stored_crc is false, CRC-32 is still verified for DEFLATE entries
	// but skipped for STORE entries (e.g. .png/.ogg that decoders verify themselves).
	// deflated_out receives the compressed bytes of a DEFLATE entry; it is left empty for all others.
	bool ReadEntry(int entry_index, std::vector<uint8_t> &out, std::string *error = nullptr, bool verify_stored_crc = true,
	               std::vector<uint8_t> *deflated_out = nullptr) const;

	// Whether this archive was written by C4ZipWriter with this zlib, so that its compressed entries can be copied
	// and still give the same bytes as compressing again. The layout is compared completely, the compressor by a
	// sample. Also false if there is nothing to tell the compressor by. Checked once, on demand.
	bool CanCopyDeflated() const;

	const std::vector<Entry> &Entries() const { return entries_; }
	const std::vector<std::string> &EmptyDirs() const { return empty_dirs_; }
	const std::string &FilePath() const { return file_path_; }

	// Normalize a ZIP-internal path to forward slashes; returns false if unsafe (traversal, absolute, NUL).
	static bool NormalizePath(std::string_view raw, std::string &out, bool &is_dir);
	static bool IsJunkPath(std::string_view normalized_path);

private:
	bool ParseArchive(std::string *error);
	bool ReadRawBytes(uint64_t offset, void *dst, size_t size) const;
	void BuildDirectoryIndex();
	bool CheckCanCopyDeflated() const;

	static std::string NormalizePrefix(std::string_view prefix);

	std::string file_path_;
	FILE *fp_ = nullptr;
	mutable std::mutex io_mutex_;
	// Optional read-only memory map (Windows MapViewOfFile / POSIX mmap) for zero-copy reads
	const uint8_t *mapped_data_ = nullptr;
	size_t mapped_size_ = 0;
#ifdef _WIN32
	void *win_file_handle_ = nullptr;
	void *win_map_handle_ = nullptr;
#endif
	std::vector<uint8_t> mem_buf_;
	uint64_t total_size_ = 0;

	std::vector<Entry> entries_;
	std::vector<std::string> empty_dirs_;
	// Map from normalized prefix ("" or "a/b/") to direct children.
	std::unordered_map<std::string, std::vector<ChildEntry>> dir_index_;

	mutable std::once_flag can_copy_once_;
	mutable bool can_copy_deflated_ = false;
};

class C4ZipWriter
{
public:
	C4ZipWriter() = default;

	// Add an entry from an in-memory buffer.
	bool AddMemoryEntry(std::string_view zip_path, std::vector<uint8_t> data, bool is_executable = false);

	// Add an entry referencing an existing file on disk (read lazily during WriteToFile).
	bool AddDiskFile(std::string_view zip_path, std::string disk_path, bool is_executable = false);

	// Add an entry referencing an existing entry in an open C4ZipArchive (read lazily during WriteToFile).
	bool AddArchiveEntry(std::string_view zip_path, std::shared_ptr<C4ZipArchive> archive, int entry_index, bool is_executable = false);

	// Add an explicit empty directory entry (trailing '/' is optional).
	bool AddEmptyDir(std::string_view zip_path);

	// Recursively add a directory on disk under zip_prefix ("" for archive root).
	bool AddDirectoryTree(const char *disk_dir, std::string_view zip_prefix = "");

	// Write a canonical deterministic ZIP archive to dst_path.
	bool WriteToFile(const char *dst_path,
	                 const std::function<bool(const char *, int)> &progress_cb = nullptr,
	                 std::string *error = nullptr) const;

	// Write a canonical deterministic ZIP archive into an in-memory byte vector.
	bool WriteToMemory(std::vector<uint8_t> &out,
	                   const std::function<bool(const char *, int)> &progress_cb = nullptr,
	                   std::string *error = nullptr) const;

	static bool ShouldStoreUncompressed(std::string_view path);

private:
	struct PendingItem
	{
		enum class Source { Memory, DiskFile, ArchiveEntry, EmptyDir };
		Source source = Source::Memory;
		std::string path; // Normalized UTF-8 path (no leading '/'; trailing '/' for EmptyDir)
		std::vector<uint8_t> mem_data;
		std::string disk_path;
		std::shared_ptr<C4ZipArchive> archive;
		int archive_entry_index = -1;
		bool is_executable = false;
	};

	bool WriteToSink(const std::function<bool(const void *, size_t)> &write_fn,
	                 const std::function<bool(const char *, int)> &progress_cb,
	                 std::string *error) const;

	std::vector<PendingItem> items_;
};

// Pack a directory on disk into a canonical deterministic ZIP file atomically.
bool C4Zip_PackDirectoryTo(const char *src_dir,
                           const char *dst_zip,
                           bool (*progress_cb)(const char *, int) = nullptr,
                           std::string *error = nullptr);

#endif // INC_C4ZipArchive
