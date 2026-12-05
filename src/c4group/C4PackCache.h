/*
 * OpenClonk, http://www.openclonk.org
 *
 * Distributed under the terms of the ISC license; see accompanying file
 * "COPYING" for details.
 */

/* Read-only in-memory cache for immutable unpacked base packs (Objects.ocd, Material.ocg, System.ocg) */

#ifndef INC_C4PackCache
#define INC_C4PackCache

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

class C4PackCache
{
public:
	// Enable/disable lookups (disabled in editor mode).
	static void SetEnabled(bool enabled);
	static bool IsEnabled();

	// Pause/resume background pre-warming workers (paused during active InitGame to avoid I/O contention).
	static void SetPaused(bool paused);

	// Asynchronously walk an unpacked base-pack directory tree and cache directory listings
	// and small immutable files (.txt, .c, .material, .mesh, .skeleton, .glsl, .ocm, .bmp).
	// Safe to call multiple times; already-queued roots are skipped.
	static void PrewarmPackAsync(const char *root_dir);

	// Fast lookup used by C4Group::OpenReal to avoid DirectoryExists() OS syscalls.
	static bool HasDirectory(const char *dir_path);

	// Fast lookup used by DirectoryIterator::Read (when !force_reread).
	// Populates out_files with sorted (full_path, file_size) entries matching DirectoryIterator::Read.
	static bool TryGetDirListing(const char *dir_path, std::vector<std::pair<std::string, size_t>> &out_files);

	// Fast lookup used by C4Group::SetFilePtr2Entry for unpacked files.
	static std::shared_ptr<const std::vector<uint8_t>> TryGetFile(const char *file_path);

	// Remove cached entries for a directory or file path (called if a C4Group mutates disk state).
	static void InvalidatePath(const char *path);

	// Stop background pre-warming threads cleanly and release all cached memory.
	static void Shutdown();
};

#endif
