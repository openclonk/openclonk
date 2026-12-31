/*
 * OpenClonk, http://www.openclonk.org
 *
 * Distributed under the terms of the ISC license; see accompanying file
 * "COPYING" for details.
 */

/* Read-only in-memory cache for immutable unpacked base packs (Objects.ocd, Material.ocg, System.ocg) */

#include "C4Include.h"
#include "c4group/C4PackCache.h"
#include "c4group/C4ZipArchive.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <condition_variable>
#include <cstdio>
#include <mutex>
#include <shared_mutex>
#include <thread>
#include <unordered_map>
#include <unordered_set>

#ifdef _WIN32
#include "platform/C4windowswrapper.h"
#else
#include <dirent.h>
#include <sys/stat.h>
#endif

namespace
{
	constexpr size_t kMaxCachedFileSize = 2u * 1024u * 1024u;
	constexpr size_t kMaxTotalCachedBytes = 64u * 1024u * 1024u;

	struct CachedDirListing
	{
		// Sorted by relative filename, matching DirectoryIterator::Read before search_path prepend.
		std::vector<std::pair<std::string, size_t>> entries;
	};

	std::string NormalizeCacheKey(const char *path)
	{
		if (!path || !*path) return {};
		std::string out;
		out.reserve(std::strlen(path));
		bool prev_sep = false;
		for (const unsigned char *p = reinterpret_cast<const unsigned char *>(path); *p; ++p)
		{
			unsigned char c = *p;
			if (c == '/' || c == '\\')
			{
				if (!prev_sep)
				{
					out.push_back(DirectorySeparator);
					prev_sep = true;
				}
			}
			else
			{
#ifdef _WIN32
				if (c >= 'A' && c <= 'Z') c = static_cast<unsigned char>(c - 'A' + 'a');
#endif
				out.push_back(static_cast<char>(c));
				prev_sep = false;
			}
		}
		while (out.size() > 1 && out.back() == DirectorySeparator)
		{
#ifdef _WIN32
			if (out.size() == 3 && out[1] == ':') break;
#endif
			out.pop_back();
		}
		return out;
	}

	bool ShouldCacheFileExt(const char *filename)
	{
		const char *ext = GetExtension(filename);
		if (!ext || !*ext) return false;
		return SEqualNoCase(ext, "txt")
			|| SEqualNoCase(ext, "c")
			|| SEqualNoCase(ext, "material")
			|| SEqualNoCase(ext, "mesh")
			|| SEqualNoCase(ext, "skeleton")
			|| SEqualNoCase(ext, "glsl")
			|| SEqualNoCase(ext, "ocm")
			|| SEqualNoCase(ext, "bmp");
	}

	bool ReadFileSilent(const std::string &full_path, size_t expected_size, std::vector<uint8_t> &out)
	{
#ifdef _WIN32
		FILE *fp = _wfopen(GetWideChar(full_path.c_str()), L"rb");
#else
		FILE *fp = std::fopen(full_path.c_str(), "rb");
#endif
		if (!fp) return false;
		out.resize(expected_size);
		size_t got = 0;
		if (expected_size > 0)
			got = std::fread(out.data(), 1, expected_size, fp);
		std::fclose(fp);
		if (got != expected_size)
		{
			out.clear();
			return false;
		}
		return true;
	}

	struct PackCacheState
	{
		std::atomic<bool> enabled{false};
		std::atomic<bool> stop_requested{false};
		std::atomic<bool> paused{false};
		std::atomic<size_t> total_bytes{0};

		std::mutex pause_mutex;
		std::condition_variable pause_cv;

		mutable std::shared_mutex map_mutex;
		std::unordered_map<std::string, std::shared_ptr<const CachedDirListing>> dirs;
		std::unordered_map<std::string, std::shared_ptr<const std::vector<uint8_t>>> files;

		std::mutex worker_mutex;
		std::unordered_set<std::string> started_roots;
		std::vector<std::thread> workers;

		~PackCacheState()
		{
			StopWorkers();
		}

		bool WaitIfPaused()
		{
			if (!paused.load(std::memory_order_acquire))
				return !stop_requested.load(std::memory_order_acquire);
			std::unique_lock<std::mutex> lk(pause_mutex);
			pause_cv.wait(lk, [this]() {
				return stop_requested.load(std::memory_order_acquire) || !paused.load(std::memory_order_acquire);
			});
			return !stop_requested.load(std::memory_order_acquire);
		}

		void StopWorkers()
		{
			stop_requested.store(true, std::memory_order_release);
			{
				std::lock_guard<std::mutex> lk(pause_mutex);
				paused.store(false, std::memory_order_release);
			}
			pause_cv.notify_all();
			std::vector<std::thread> to_join;
			{
				std::lock_guard<std::mutex> lock(worker_mutex);
				to_join.swap(workers);
			}
			for (auto &t : to_join)
			{
				if (t.joinable()) t.join();
			}
		}

		void PrewarmTree(std::string root_dir)
		{
#ifdef _WIN32
			SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
#endif
			std::vector<std::string> dir_stack;
			dir_stack.push_back(std::move(root_dir));

			std::vector<std::pair<std::string, size_t>> files_to_read;
			files_to_read.reserve(2048);

			while (!dir_stack.empty() && WaitIfPaused())
			{
				std::string cur_dir = std::move(dir_stack.back());
				dir_stack.pop_back();

				std::string search_prefix = cur_dir;
				if (!search_prefix.empty() && search_prefix.back() != DirectorySeparator)
					search_prefix.push_back(DirectorySeparator);

				auto listing = std::make_shared<CachedDirListing>();
				std::vector<std::string> subdirs;

#ifdef _WIN32
				WIN32_FIND_DATAW fd{};
				HANDLE fh = FindFirstFileW(GetWideChar((search_prefix + '*').c_str()), &fd);
				if (fh == INVALID_HANDLE_VALUE)
					continue;
				do
				{
					if (fd.cFileName[0] == L'.' &&
						(fd.cFileName[1] == L'\0' || (fd.cFileName[1] == L'.' && fd.cFileName[2] == L'\0')))
						continue;
					std::string name = WStrToString(fd.cFileName);
					const size_t size = (static_cast<size_t>(fd.nFileSizeHigh) * (static_cast<size_t>(MAXDWORD) + 1)) + fd.nFileSizeLow;
					listing->entries.emplace_back(name, size);
					if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
					{
						if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT))
							subdirs.push_back(search_prefix + name);
					}
					else if (size <= kMaxCachedFileSize && ShouldCacheFileExt(name.c_str()))
					{
						files_to_read.emplace_back(search_prefix + name, size);
					}
				}
				while (FindNextFileW(fh, &fd));
				FindClose(fh);
#else
				DIR *dh = opendir(cur_dir.c_str());
				if (!dh) continue;
				dirent *ent = nullptr;
				while ((ent = readdir(dh)) != nullptr)
				{
					if (ent->d_name[0] == '.' &&
						(ent->d_name[1] == '\0' || (ent->d_name[1] == '.' && ent->d_name[2] == '\0')))
						continue;
					std::string name(ent->d_name);
					std::string full = search_prefix + name;
					struct stat lst{};
					const bool is_symlink = (lstat(full.c_str(), &lst) == 0 && S_ISLNK(lst.st_mode));
					struct stat st{};
					bool is_dir = false;
					size_t size = 0;
					if (stat(full.c_str(), &st) == 0)
					{
						is_dir = S_ISDIR(st.st_mode);
						size = is_dir ? 0 : static_cast<size_t>(st.st_size);
					}
					listing->entries.emplace_back(name, size);
					if (is_dir)
					{
						if (!is_symlink)
							subdirs.push_back(std::move(full));
					}
					else if (size <= kMaxCachedFileSize && ShouldCacheFileExt(name.c_str()))
						files_to_read.emplace_back(std::move(full), size);
				}
				closedir(dh);
#endif
				std::sort(listing->entries.begin(), listing->entries.end());

				const std::string dir_key = NormalizeCacheKey(cur_dir.c_str());
				{
					std::unique_lock<std::shared_mutex> lock(map_mutex);
					dirs.emplace(dir_key, std::move(listing));
				}

				for (auto &sd : subdirs)
					dir_stack.push_back(std::move(sd));
			}

			// Read small immutable files into RAM in batches.
			auto commit_batch = [&](std::vector<std::pair<std::string, std::shared_ptr<const std::vector<uint8_t>>>> &b) -> bool
			{
				bool cap_hit = false;
				std::unique_lock<std::shared_mutex> lock(map_mutex);
				for (auto &kv : b)
				{
					if (files.find(kv.first) != files.end())
						continue;
					const size_t sz = kv.second->size();
					const size_t cur = total_bytes.load(std::memory_order_relaxed);
					if (cur + sz > kMaxTotalCachedBytes)
					{
						cap_hit = true;
						break;
					}
					files.emplace(std::move(kv.first), std::move(kv.second));
					total_bytes.store(cur + sz, std::memory_order_relaxed);
				}
				b.clear();
				return !cap_hit;
			};

			std::vector<std::pair<std::string, std::shared_ptr<const std::vector<uint8_t>>>> batch;
			batch.reserve(64);
			for (const auto &item : files_to_read)
			{
				if (!WaitIfPaused())
					break;
				if (total_bytes.load(std::memory_order_relaxed) + item.second > kMaxTotalCachedBytes)
					break;

				auto buf = std::make_shared<std::vector<uint8_t>>();
				if (!ReadFileSilent(item.first, item.second, *buf))
					continue;
				batch.emplace_back(NormalizeCacheKey(item.first.c_str()), std::move(buf));

				if (batch.size() >= 64)
				{
					if (!commit_batch(batch))
						break;
				}
			}
			if (!batch.empty())
				commit_batch(batch);
		}
	};

	PackCacheState &GetState()
	{
		// Intentionally immortal singleton; normal teardown happens explicitly in C4PackCache::Shutdown().
		static auto *state = new PackCacheState();
		return *state;
	}
}

void C4PackCache::SetEnabled(bool enabled)
{
	GetState().enabled.store(enabled, std::memory_order_release);
}

bool C4PackCache::IsEnabled()
{
	return GetState().enabled.load(std::memory_order_acquire);
}

void C4PackCache::SetPaused(bool paused)
{
	auto &st = GetState();
	{
		std::lock_guard<std::mutex> lk(st.pause_mutex);
		st.paused.store(paused, std::memory_order_release);
	}
	if (!paused)
		st.pause_cv.notify_all();
}

void C4PackCache::PrewarmPackAsync(const char *root_dir)
{
	if (!root_dir || !*root_dir) return;
	auto &st = GetState();
	st.stop_requested.store(false, std::memory_order_release);
	st.enabled.store(true, std::memory_order_release);

	const std::string key = NormalizeCacheKey(root_dir);
	if (key.empty()) return;

	std::lock_guard<std::mutex> lock(st.worker_mutex);
	if (!st.started_roots.insert(key).second)
		return;

	std::string dir_copy(root_dir);
	try
	{
		st.workers.emplace_back([&st, dir = std::move(dir_copy)]() mutable {
			st.PrewarmTree(std::move(dir));
		});
	}
	catch (const std::system_error &)
	{
		st.started_roots.erase(key);
	}
}

bool C4PackCache::HasDirectory(const char *dir_path)
{
	auto &st = GetState();
	if (!st.enabled.load(std::memory_order_acquire)) return false;
	const std::string key = NormalizeCacheKey(dir_path);
	if (key.empty()) return false;
	std::shared_lock<std::shared_mutex> lock(st.map_mutex);
	return st.dirs.find(key) != st.dirs.end();
}

bool C4PackCache::TryGetDirListing(const char *dir_path, std::vector<std::pair<std::string, size_t>> &out_files)
{
	auto &st = GetState();
	if (!st.enabled.load(std::memory_order_acquire)) return false;
	const std::string key = NormalizeCacheKey(dir_path);
	if (key.empty()) return false;

	std::shared_ptr<const CachedDirListing> listing;
	{
		std::shared_lock<std::shared_mutex> lock(st.map_mutex);
		auto it = st.dirs.find(key);
		if (it == st.dirs.end()) return false;
		listing = it->second;
	}

	std::string search_path(dir_path);
	if (!search_path.empty() && search_path.back() != DirectorySeparator)
		search_path.push_back(DirectorySeparator);

	out_files.clear();
	out_files.reserve(listing->entries.size());
	for (const auto &entry : listing->entries)
	{
		out_files.emplace_back(search_path + entry.first, entry.second);
	}
	return true;
}

std::shared_ptr<const std::vector<uint8_t>> C4PackCache::TryGetFile(const char *file_path)
{
	auto &st = GetState();
	if (!st.enabled.load(std::memory_order_acquire)) return nullptr;
	const std::string key = NormalizeCacheKey(file_path);
	if (key.empty()) return nullptr;

	std::shared_lock<std::shared_mutex> lock(st.map_mutex);
	auto it = st.files.find(key);
	if (it == st.files.end()) return nullptr;
	return it->second;
}

void C4PackCache::InvalidatePath(const char *path)
{
	auto &st = GetState();
	if (!st.enabled.load(std::memory_order_acquire)) return;
	const std::string key = NormalizeCacheKey(path);
	if (key.empty()) return;

	const std::string prefix = key + DirectorySeparator;
	std::unique_lock<std::shared_mutex> lock(st.map_mutex);
	auto subtract_bytes = [&](size_t sz)
	{
		const size_t cur = st.total_bytes.load(std::memory_order_relaxed);
		st.total_bytes.store(cur > sz ? cur - sz : 0, std::memory_order_relaxed);
	};
	st.dirs.erase(key);
	auto exact_file = st.files.find(key);
	if (exact_file != st.files.end())
	{
		subtract_bytes(exact_file->second->size());
		st.files.erase(exact_file);
	}
	for (auto it = st.dirs.begin(); it != st.dirs.end(); )
	{
		if (it->first.size() >= prefix.size() && it->first.compare(0, prefix.size(), prefix) == 0)
			it = st.dirs.erase(it);
		else
			++it;
	}
	for (auto it = st.files.begin(); it != st.files.end(); )
	{
		if (it->first.size() >= prefix.size() && it->first.compare(0, prefix.size(), prefix) == 0)
		{
			subtract_bytes(it->second->size());
			it = st.files.erase(it);
		}
		else
			++it;
	}
}

void C4PackCache::Shutdown()
{
	auto &st = GetState();
	st.enabled.store(false, std::memory_order_release);
	st.StopWorkers();
	{
		std::unique_lock<std::shared_mutex> lock(st.map_mutex);
		st.dirs.clear();
		st.files.clear();
	}
	{
		std::lock_guard<std::mutex> lock(st.worker_mutex);
		st.started_roots.clear();
	}
	st.total_bytes.store(0, std::memory_order_relaxed);
	C4ZipArchive::ClearCache();
}
