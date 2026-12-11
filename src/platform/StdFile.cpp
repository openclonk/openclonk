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

/* Lots of file helpers */

#include "C4Include.h"
#include <format>
#include "platform/StdFile.h"
#include "c4group/C4PackCache.h"

#ifdef HAVE_IO_H
#include <io.h>
#endif
#ifdef _WIN32
#include "platform/C4windowswrapper.h"
#endif
#include <filesystem>
#include <sys/types.h>
#include <sys/stat.h>
#include <zlib.h>

namespace fs = std::filesystem;

static fs::path Utf8ToPath(const char *szPath)
{
	if (!szPath) return {};
#ifdef _WIN32
	return fs::path(GetWideChar(szPath).p);
#else
	return fs::path(szPath);
#endif
}

static std::string PathToUtf8(const fs::path &p)
{
#ifdef _WIN32
	return WStrToString(p.c_str());
#else
	return p.string();
#endif
}

/* Path & Filename */

// Return path with terminating backslash appended if not present (like AppendBackslash).
static std::string PathWithBackslash(const char *szPath)
{
	std::string path(szPath);
	if (path.empty() || path.back() != DirectorySeparator) path += DirectorySeparator;
	return path;
}

// Return pointer to position after last backslash.

char *GetFilename(char *szPath)
{
	if (!szPath) return nullptr;
	char *pPos,*pFilename=szPath;
	for (pPos=szPath; *pPos; pPos++) if (*pPos==DirectorySeparator || *pPos=='/') pFilename = pPos+1;
	return pFilename;
}
const char *GetFilename(const char *szPath)
{
	if (!szPath) return nullptr;
	const char *pPos,*pFilename=szPath;
	for (pPos=szPath; *pPos; pPos++) if (*pPos==DirectorySeparator || *pPos=='/') pFilename = pPos+1;
	return pFilename;
}

bool C4Group_TestIgnore(const char *filename)
{
	if (!*filename)
	{
		return true; //poke out empty strings
	}
	const char* name = GetFilename(filename);
	return *name == '.' //no hidden files and the directory itself
		 || (*name && name[strlen(name) - 1] == '~') //no temp files (name is empty for paths ending with a separator)
		 || IsModule("cvs;CVS;Thumbs.db;.orig;.svn", name); //not on Blacklist
}

const char* GetFilenameOnly(const char *strFilename)
{
	// Get filename to static buffer
	// (built in a local first, because strFilename may point into the static buffer)
	static std::string strBuffer;
	std::string filename(GetFilename(strFilename));
	// Truncate extension
	const char *ext = GetExtension(filename.c_str());
	if (*ext) filename.resize(ext - filename.c_str() - 1);
	strBuffer = filename;
	// Return buffer
	return strBuffer.c_str();
}

const char *GetC4Filename(const char *szPath)
{
	// returns path to file starting at first .c4*-directory.
	if (!szPath) return nullptr;
	const char *pPos,*pFilename=szPath;
	for (pPos=szPath; *pPos; pPos++)
	{
		if (*pPos==DirectorySeparator || *pPos=='/')
		{
			if (pPos >= szPath+4 && SEqual2NoCase(pPos-4, ".oc")) return pFilename;
			pFilename = pPos+1;
		}
	}
	return pFilename;
}

int GetTrailingNumber(const char *strString)
{
	// Default
	int iNumber = 0;
	// Start from end
	const char *cpPos = strString + std::strlen(strString);
	// Walk back while number
	while ((cpPos > strString) && Inside(*(cpPos - 1), '0', '9')) cpPos--;
	// Scan number
	sscanf(cpPos, "%d", &iNumber);
	// Return result
	return iNumber;
}

// Like GetFilename, but searches for a slash instead of a backslash
// (unix-style paths)

char *GetFilenameWeb(char *szPath)
{
	if (!szPath) return nullptr;
	char *pPos, *pFilename=szPath;
	for (pPos=szPath; *pPos; pPos++) if (*pPos == '/') pFilename = pPos+1;
	return pFilename;
}
const char *GetFilenameWeb(const char *szPath)
{
	if (!szPath) return nullptr;
	const char *pPos, *pFilename=szPath;
	for (pPos=szPath; *pPos; pPos++) if (*pPos == '/') pFilename = pPos+1;
	return pFilename;
}

// Return pointer to last file extension.

char *GetExtension(char *szFilename)
{
	int pos, end;
	for (end=0; szFilename[end]; end++) {}
	pos = end;
	while ((pos > 0) && (szFilename[pos-1] != '.') && (szFilename[pos-1] != DirectorySeparator)) --pos;
	if ((pos > 0) && szFilename[pos-1] == '.') return szFilename + pos;
	return szFilename + end;
}
const char *GetExtension(const char *szFilename)
{
	int pos, end;
	for (end=0; szFilename[end]; end++) {}
	pos = end;
	while ((pos>0) && (szFilename[pos-1] != '.') && (szFilename[pos-1] != DirectorySeparator)) pos--;
	if ((pos > 0) && szFilename[pos-1] == '.') return szFilename+pos;
	return szFilename+end;
}


static std::string RealPath(const char *szFilename)
{
#ifdef _WIN32
	wchar_t *wpath = _wfullpath(nullptr, GetWideChar(szFilename), 0);
	std::string path = wpath ? WStrToString(wpath) : std::string();
	free(wpath);
	return path;
#else
	std::string path(szFilename);
	// Position of the '/' at which the path has been cut off (npos: not cut)
	size_t cut = std::string::npos;
	for (;;)
	{
		// Try to convert to full filename. Note this might fail if the given file doesn't exist
		std::string prefix = (cut == std::string::npos) ? path : path.substr(0, cut);
		if (char *full = realpath(prefix.c_str(), nullptr))
		{
			std::string result(full);
			free(full);
			// Append suffix
			if (cut != std::string::npos)
				result.append(path, cut, std::string::npos);
			return result;
		}
		// ... which is undesired behaviour here. Try to reduce the filename until it works.
		size_t end = (cut == std::string::npos) ? path.size() : cut;
		size_t pos = end ? path.rfind('/', end - 1) : std::string::npos;
		if (pos == std::string::npos || pos == 0)
		{
			// Give up: Just return whatever we got
			return path;
		}
		cut = pos;
	}
#endif
}

// Get (extended) parent path (without backslash). On failure, path is the (extended) filename.
static bool GetParentPath(const char *szFilename, std::string &path)
{
	// Prepare filename
	path = szFilename;
	// Extend relative single filenames
	if (!std::strchr(szFilename, DirectorySeparator))
	{
#ifdef _WIN32
		if (char *full = _fullpath(nullptr, szFilename, 0))
		{
			path = full;
			free(full);
		}
#else
		path = RealPath(szFilename);
#endif
	}
	// Truncate path
	return TruncatePath(&path);
}

// Copy (extended) parent path (without backslash) to target buffer.

std::optional<std::string> GetParentPath(const char *filename)
{
	std::string path;
	if (!GetParentPath(filename, path)) return std::nullopt;
	return path;
}

const char *GetRelativePathS(const char *strPath, const char *strRelativeTo)
{
	// Specified path is relative to base path
#ifdef _WIN32
	if (SEqual2NoCase(strPath, strRelativeTo))
#else
	if (SEqual2(strPath, strRelativeTo))
#endif
	{
		// return relative section
		size_t len = std::strlen(strRelativeTo);
		return strPath + len + ((strPath[len] == DirectorySeparator) ? +1 : 0);
	}
	// Not relative: return full path
	return strPath;
}

bool IsGlobalPath(const char *szPath)
{
#ifdef _WIN32
	// C:\...
	if (*szPath && szPath[1] == ':') return true;
#endif
	// /usr/bin, \Temp\, ...
	if (*szPath == DirectorySeparator) return true;
	return false;
}

// Truncate string before last backslash.

bool TruncatePath(std::string *path)
{
	size_t pos = path->rfind(DirectorySeparator);
#ifndef _WIN32
	size_t pos2 = path->rfind('\\');
	if (pos2 != std::string::npos && (pos == std::string::npos || pos2 > pos)) fprintf(stderr, "Warning: TruncatePath with a \\ (%s)\n", path->c_str());
#endif
	if (pos == std::string::npos) return false;
	path->resize(pos);
	return true;
}

// Append extension if no extension.

void DefaultExtension(std::string *filename, const char *extension)
{
	assert(filename);
	if (!(*GetExtension(filename->c_str())))
		{ *filename += '.'; *filename += extension; }
}

// Append or overwrite extension.

void EnforceExtension(std::string *filename, const char *extension)
{
	assert(filename);
	const char *ext = GetExtension(filename->c_str());
	if (ext[0]) { filename->replace(ext - filename->c_str(), std::string::npos, extension); }
	else { *filename += '.'; *filename += extension; }
}

// remove extension

void RemoveExtension(std::string *filename)
{
	if (filename && !filename->empty())
	{
		const char *ext = GetExtension(filename->c_str());
		if (ext[0]) filename->resize(ext - 1 - filename->c_str());
	}
}

// Enforce indexed extension until item does not exist.

void MakeTempFilename(std::string *filename)
{
	assert(filename);
	if (filename->empty()) *filename = "temp.tmp";
	EnforceExtension(filename, "tmp");
	size_t ext_pos = GetExtension(filename->c_str()) - filename->c_str();
	int cnum=-1;
	do
	{
		cnum++;
		filename->replace(ext_pos, std::string::npos, std::format("{:03}", cnum));
	}
	while (FileExists(filename->c_str()) && (cnum<999));
}


bool WildcardListMatch(const char *szWildcardList, const char *szString)
{
	// safety
	if (!szString || !szWildcardList) return false;
	// match any item in list
	int32_t i=0;
	while (std::optional<std::string_view> wildcard = GetSection(szWildcardList, i++, '|'))
	{
		if (!wildcard->empty() && WildcardMatch(std::string(*wildcard).c_str(), szString)) return true;
	}
	// none matched
	return false;
}

bool IsWildcardString(const char *szString)
{
	// safety
	if (!szString) return false;
	// known wildcard characters: *?[
	return std::strpbrk(szString, "?*[") != nullptr;
}

// Parses a character class, skips over it and returns whether it matches the given character.
static bool WildcardMatchCharacterClass(const char **charclass, char matchchar)
{
	const char *cc = *charclass;
	if (*cc++ != '[') return false;
	bool match = false;
	// ] is allowed as first character, e.g. []]
	do
	{
		// range, e.g. [a-z]
		if (cc[1] == '-' && cc[2] != ']')
		{
			if (matchchar >= cc[0] && matchchar <= cc[2])
				match = true;
			cc += 2;
		}
		// single character
		else if (*cc == matchchar)
			match = true;
	}
	while (*++cc && *cc != ']');
	*charclass = cc;
	return match;
}

bool WildcardMatch(const char *szWildcard, const char *szString)
{
	// safety
	if (!szString || !szWildcard) return false;
	// match char-wise
	const char *pWild = szWildcard, *pPos = szString;
	const char *pLWild = nullptr, *pLPos = nullptr; // backtracking
	while (*pWild || pLWild)
		// string wildcard?
		if (*pWild == '*')
			{ pLWild = ++pWild; pLPos = pPos; }
	// nothing left to match?
		else if (!*pPos)
			break;
	// character class, equal or one-character-wildcard? proceed
		else if ((*pWild == '[' && WildcardMatchCharacterClass(&pWild, *pPos))
				|| *pWild == '?'
				|| tolower(*pWild) == tolower(*pPos))
			{ pWild++; pPos++; }
	// backtrack possible?
		else if (pLPos)
			{ pWild = pLWild; pPos = ++pLPos; }
	// match failed
		else
			return false;
	// match complete if both strings are fully matched
	return !*pWild && !*pPos;
}

// create a valid file name from some title
void MakeFilenameFromTitle(std::string *title)
{
	// copy all chars but those to be stripped
	std::string filename;
	for (char c : *title)
	{
		bool fStrip;
		if (IsWhiteSpace(c))
			fStrip = filename.empty();
		else if (static_cast<unsigned char>(c) > 127)
			fStrip = true;
		else
			fStrip = std::string_view(R"(!"'%&/=?+*#:;<>\.)").find(c) != std::string_view::npos;
		if (!fStrip) filename += c;
	}
	// truncate spaces from end
	while (!filename.empty() && IsWhiteSpace(filename.back())) filename.pop_back();
	// no name? (only invalid chars)
	if (filename.empty()) filename = "unnamed";
	*title = std::move(filename);
}

/* Files */

bool FileExists(const char *szFilename)
{
	if (!szFilename || !*szFilename) return false;
	std::error_code ec;
	return fs::exists(Utf8ToPath(szFilename), ec);
}

size_t FileSize(const char *szFilename)
{
	if (!szFilename || !*szFilename) return 0;
	std::error_code ec;
	const auto sz = fs::file_size(Utf8ToPath(szFilename), ec);
	return ec ? 0 : static_cast<size_t>(sz);
}

// operates on a filedescriptor from open or fileno
size_t FileSize(int fdes)
{
#ifdef _WIN32
	return _filelength(fdes);
#else
	struct stat stStats;
	if (fstat(fdes,&stStats)) return 0;
	return stStats.st_size;
#endif
}

int FileTime(const char *szFilename)
{
#ifdef _WIN32
	auto attributes = WIN32_FILE_ATTRIBUTE_DATA();
	if (GetFileAttributesEx(GetWideChar(szFilename), GetFileExInfoStandard, &attributes) == 0)
		return 0;
	int64_t ft = (static_cast<int64_t>(attributes.ftLastWriteTime.dwHighDateTime) << (sizeof(attributes.ftLastWriteTime.dwLowDateTime) * 8)) | attributes.ftLastWriteTime.dwLowDateTime;
	ft -= 116444736000000000;
	ft /= 10000000;
	return ft;
#else
	struct stat stStats;
	if (stat(szFilename,&stStats)!=0) return 0;
	return stStats.st_mtime;
#endif
}

bool EraseFile(const char *szFilename)
{
	if (!szFilename || !*szFilename) return false;
	const fs::path p = Utf8ToPath(szFilename);
	std::error_code ec;
	const fs::file_status st = fs::symlink_status(p, ec);
	if (!ec && fs::is_directory(st))
		return false;
#ifdef _WIN32
	if (!ec && !fs::is_symlink(st))
		SetFileAttributesW(p.c_str(), FILE_ATTRIBUTE_NORMAL);
#endif
	ec.clear();
	fs::remove(p, ec);
	return !ec;
}

#ifdef _WIN32
#undef CopyFile
#endif
bool CopyFile(const char *szSource, const char *szTarget, bool FailIfExists)
{
	if (!szSource || !szTarget) return false;
	std::error_code ec;
	return fs::copy_file(
		Utf8ToPath(szSource),
		Utf8ToPath(szTarget),
		FailIfExists ? fs::copy_options::none : fs::copy_options::overwrite_existing,
		ec);
}

bool RenameFile(const char *szFilename, const char *szNewFilename)
{
	if (!szFilename || !szNewFilename) return false;
	const fs::path src = Utf8ToPath(szFilename);
	const fs::path dst = Utf8ToPath(szNewFilename);
	std::error_code ec;
	fs::rename(src, dst, ec);
	if (!ec) return true;
	// Fallback for cross-device moves or existing target on Windows
	if (CopyFile(szFilename, szNewFilename, false))
		return EraseFile(szFilename);
	return false;
}

/* Directories */

const char *GetWorkingDirectory()
{
	static std::string buffer;
	std::error_code ec;
	const fs::path cwd = fs::current_path(ec);
	if (ec) return nullptr;
	buffer = PathToUtf8(cwd);
	return buffer.c_str();
}

bool SetWorkingDirectory(const char *path)
{
	if (!path) return false;
	std::error_code ec;
	fs::current_path(Utf8ToPath(path), ec);
	return !ec;
}

bool CreatePath(const std::string &path)
{
	assert(!path.empty());
	std::error_code ec;
	const fs::path p = Utf8ToPath(path.c_str());
	fs::create_directories(p, ec);
	if (ec)
	{
		LogF("CreatePath failed for \"%s\": %s", path.c_str(), ec.message().c_str());
		return false;
	}
	return true;
}

bool DirectoryExists(const char *szFilename)
{
	if (!szFilename || !*szFilename) return false;
	std::error_code ec;
	return fs::is_directory(Utf8ToPath(szFilename), ec);
}

bool CopyDirectory(const char *szSource, const char *szTarget, bool fResetAttributes)
{
	// Source check
	if (!szSource || !szTarget) return false;
	if (!DirectoryExists(szSource)) return false;
	// Do not process system navigation directories
	if (SEqual(GetFilename(szSource),".")
	    || SEqual(GetFilename(szSource),".."))
		return true;
	// Overwrite target
	if (!EraseItem(szTarget)) return false;
	// Create target directory
	std::error_code ec;
	if (!fs::create_directory(Utf8ToPath(szTarget), ec) || ec) return false;
	// Copy contents to target directory
	bool status = true;
	const std::string srcPrefix = PathWithBackslash(szSource);
	const std::string dstPrefix = PathWithBackslash(szTarget);
	fs::directory_iterator it(Utf8ToPath(szSource), ec);
	for (; !ec && it != fs::directory_iterator{}; it.increment(ec))
	{
		const auto &entry = *it;
		const std::string name = PathToUtf8(entry.path().filename());
		const std::string itemsource = srcPrefix + name;
		const std::string itemtarget = dstPrefix + name;
		if (!CopyItem(itemsource.c_str(), itemtarget.c_str(), fResetAttributes))
			status = false;
	}
	return status && !ec;
}

bool EraseDirectory(const char *szDirName)
{
	if (!szDirName || !*szDirName) return false;
	// Do not process system navigation directories
	if (SEqual(GetFilename(szDirName),".")
	    || SEqual(GetFilename(szDirName),".."))
		return true;
	const fs::path dirPath = Utf8ToPath(szDirName);
	std::error_code ec;
	if (fs::is_symlink(fs::symlink_status(dirPath, ec)))
	{
		ec.clear();
		fs::remove(dirPath, ec);
		return !ec;
	}
	ec.clear();
	fs::directory_iterator it(dirPath, ec);
	for (; !ec && it != fs::directory_iterator{}; it.increment(ec))
	{
		const auto &entry = *it;
		std::error_code item_ec;
		if (entry.is_symlink(item_ec))
		{
			fs::remove(entry.path(), item_ec);
			if (item_ec) return false;
			continue;
		}
		const std::string itemPath = PathToUtf8(entry.path());
		if (!EraseItem(itemPath.c_str()))
			return false;
	}
	if (ec) return false;
	// Check working directory
	if (const char *cwdStr = GetWorkingDirectory(); cwdStr && SEqual(szDirName, cwdStr))
	{
		// Will work only if szDirName is full path and correct case!
		std::string cwd(cwdStr);
		size_t lbacks = cwd.rfind(DirectorySeparator);
		if (lbacks != std::string::npos)
		{
			cwd.resize(lbacks); SetWorkingDirectory(cwd.c_str());
		}
	}
	// Remove directory
	ec.clear();
	fs::remove(dirPath, ec);
	return !ec;
}

/* Items */
bool RenameItem(const char *szItemName, const char *szNewItemName)
{
	// FIXME: What if the directory would have to be copied?
	return RenameFile(szItemName,szNewItemName);
}

bool EraseItem(const char *szItemName)
{
	if (!EraseFile(szItemName)) return EraseDirectory(szItemName);
	else return true;
}

bool CreateItem(const char *szItemname)
{
	// Overwrite any old item
	EraseItem(szItemname);
	// Create dummy item
	FILE *fhnd;
#ifdef _WIN32
	if (!(fhnd=_wfopen(GetWideChar(szItemname), L"wb"))) return false;
#else
	if (!(fhnd=fopen(szItemname,"wb"))) return false;
#endif
	fclose(fhnd);
	// Success
	return true;
}

bool CopyItem(const char *szSource, const char *szTarget, bool fResetAttributes)
{
	// Check for identical source and target
	if (ItemIdentical(szSource,szTarget)) return true;
	// Copy directory
	if (DirectoryExists(szSource))
		return CopyDirectory(szSource,szTarget,fResetAttributes);
	// Copy file
	if (!CopyFile(szSource,szTarget,false)) return false;
	// Reset any attributes if desired
#ifdef _WIN32
	if (fResetAttributes) if (!SetFileAttributesW(GetWideChar(szTarget), FILE_ATTRIBUTE_NORMAL)) return false;
#else
	if (fResetAttributes) if (chmod(szTarget, S_IRWXU)) return false;
#endif
	return true;
}

bool MoveItem(const char *szSource, const char *szTarget)
{
	if (ItemIdentical(szSource,szTarget)) return true;
	return RenameFile(szSource, szTarget);
}

bool ItemIdentical(const char *szFilename1, const char *szFilename2)
{
	std::string szFullFile1 = RealPath(szFilename1), szFullFile2 = RealPath(szFilename2);
#ifdef _WIN32
	if (EqualsNoCase(szFullFile1, szFullFile2)) return true;
#else
	if (szFullFile1 == szFullFile2) return true;
#endif
	return false;
}

//------------------------- Multi File Processing --------------------------------------------------------------------------------------------------------

struct DirectoryIteratorP
{
	DirectoryIteratorP() = default;
	DirectoryIterator::FileList files;
	std::string directory;
};

DirectoryIterator::DirectoryIterator()
		: p(std::make_shared<DirectoryIteratorP>()), iter(p->files.end())
{}

void DirectoryIterator::Clear()
{
	// clear cache
	if (p.use_count() > 1)
	{
		// Detach from shared memory
		p = std::make_shared<DirectoryIteratorP>();
	}
	p->directory.clear();
	p->files.clear();
	iter = p->files.end();
}

void DirectoryIterator::Reset ()
{
	iter = p->files.begin();
}

void DirectoryIterator::Reset (const char * dirname, bool force_reread)
{
	if (p->directory == dirname && !force_reread)
	{
		// Skip reinitialisation and just reset the iterator
		iter = p->files.begin();
		return;
	}
	if (p.use_count() > 1)
	{
		// Detach from shared memory
		p = std::make_shared<DirectoryIteratorP>();
	}
	p->files.clear();
	iter = p->files.end();
	if (!force_reread && dirname && *dirname && C4PackCache::TryGetDirListing(dirname, p->files))
	{
		iter = p->files.begin();
		p->directory = dirname;
		return;
	}
	Read(dirname);
}

DirectoryIterator::DirectoryIterator (const char * dirname)
		: p(std::make_shared<DirectoryIteratorP>()), iter(p->files.end())
{
	if (dirname && *dirname && C4PackCache::TryGetDirListing(dirname, p->files))
	{
		iter = p->files.begin();
		p->directory = dirname;
		return;
	}
	Read(dirname);
}

void DirectoryIterator::Read(const char *dirname)
{
	assert(dirname && *dirname);
	assert(p->files.empty());
	std::string search_path(dirname);
	if (!search_path.empty() && search_path.back() != DirectorySeparator)
		search_path.push_back(DirectorySeparator);

	std::error_code ec;
	fs::directory_iterator dirIt(Utf8ToPath(dirname), ec);
	if (ec)
	{
		if (ec != std::errc::no_such_file_or_directory && ec != std::errc::not_a_directory)
			LogF("DirectoryIterator::Read(\"%s\"): %s", dirname, ec.message().c_str());
		return;
	}
	for (; !ec && dirIt != fs::directory_iterator{}; dirIt.increment(ec))
	{
		const auto &entry = *dirIt;
		std::error_code size_ec;
		size_t size = 0;
		if (entry.is_regular_file(size_ec) && !size_ec)
		{
			auto fsz = entry.file_size(size_ec);
			if (!size_ec) size = static_cast<size_t>(fsz);
		}
		p->files.emplace_back(PathToUtf8(entry.path().filename()), size);
	}
	// Sort list
	std::sort(p->files.begin(), p->files.end());
	for (auto & file : p->files)
		file.first.insert(0, search_path); // prepend path to all file entries
	iter = p->files.begin();
	p->directory = dirname;
}

DirectoryIterator& DirectoryIterator::operator++()
{
	if (iter != p->files.end())
		++iter;
	return *this;
}

const char * DirectoryIterator::operator*() const
{
	if (iter == p->files.end())
		return nullptr;
	return iter->first.c_str();
}
DirectoryIterator DirectoryIterator::operator++(int)
{
	DirectoryIterator tmp(*this);
	++*this;
	return tmp;
}

size_t DirectoryIterator::GetFileSize() const
{
	return iter->second;
}

int ForEachFile(const char *szDirName, bool (*fnCallback)(const char *))
{
	if (!szDirName || !fnCallback)
		return 0;
	std::string szFilename(szDirName);
	bool fHasWildcard = (std::strchr(szDirName, '*') != nullptr);
	if (!fHasWildcard) // parameter without wildcard: Append "/*.*" or "\*.*"
		szFilename = PathWithBackslash(szDirName);
	int iFileCount = 0;
#ifdef _WIN32
	struct _wfinddata_t fdt; intptr_t fdthnd;
	if (!fHasWildcard) // parameter without wildcard: Append "/*.*" or "\*.*"
		szFilename += "*";
	// Directory part of the search pattern, to which the found file names are appended
	const std::string szDirectory = szFilename.substr(0, GetFilename(szFilename.c_str()) - szFilename.c_str());
	if ((fdthnd = _wfindfirst (GetWideChar(szFilename.c_str()), &fdt)) < 0)
		return 0;
	do
	{
		if (!wcscmp(fdt.name, L".") || !wcscmp(fdt.name, L"..")) continue;
		std::string item = szDirectory + WStrToString(fdt.name);
		if ((*fnCallback)(item.c_str()))
			iFileCount++;
	}
	while (_wfindnext(fdthnd,&fdt)==0);
	_findclose(fdthnd);
#else
	if (fHasWildcard) fprintf(stderr, "Warning: ForEachFile with * (%s)\n", szDirName);
	DIR * d = opendir(szDirName);
	if (!d) return 0;
	dirent * ent;
	// Directory part of the path, to which the found file names are appended
	const std::string szDirectory = szFilename.substr(0, GetFilename(szFilename.c_str()) - szFilename.c_str());
	while ((ent = readdir(d)))
	{
		std::string item = szDirectory + ent->d_name;
		if ((*fnCallback)(item.c_str()))
			iFileCount++;
	}
	closedir(d);
#endif
	return iFileCount;
}
