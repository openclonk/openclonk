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

/* Handles group files */

/* Needs to be compilable as Objective C++ on OS X */

#include "C4Include.h"
#include "c4group/C4Group.h"
#include "c4group/C4PackCache.h"
#include "c4group/C4ZipArchive.h"

#include "c4group/C4Components.h"
#include "lib/C4InputValidation.h"
#include <zlib.h>

#ifdef _WIN32
#include "platform/C4windowswrapper.h"
#endif

namespace
{
	bool HasC4GroupExtension(const std::string &name)
	{
		const char *ext = GetExtension(name.c_str());
		if (!ext || !*ext) return false;
		return SEqualNoCase(ext, "ocs") || SEqualNoCase(ext, "ocd") || SEqualNoCase(ext, "ocf")
			|| SEqualNoCase(ext, "ocg") || SEqualNoCase(ext, "ocp") || SEqualNoCase(ext, "ocr")
			|| SEqualNoCase(ext, "ocu");
	}

	bool IsLegacyC4GroupMagic(const uint8_t *data, size_t size)
	{
		return data && size >= 2 &&
		       ((data[0] == 0x1eu && data[1] == 0x8cu) || (data[0] == 0x1fu && data[1] == 0x8bu));
	}

	bool GunzipC4GroupBlob(const std::vector<uint8_t> &src, std::vector<uint8_t> &dst)
	{
		if (!IsLegacyC4GroupMagic(src.data(), src.size())) return false;
		std::vector<uint8_t> gz = src;
		gz[0] = 0x1fu;
		gz[1] = 0x8bu;

		z_stream zs{};
		if (inflateInit2(&zs, 16 + MAX_WBITS) != Z_OK) return false;
		zs.next_in = gz.data();
		zs.avail_in = static_cast<uInt>(gz.size());
		dst.clear();
		constexpr size_t kChunk = 65536;
		constexpr size_t kMaxOut = 256u * 1024u * 1024u;
		int ret = Z_OK;
		while (ret != Z_STREAM_END)
		{
			const size_t prev = dst.size();
			if (prev >= kMaxOut) { inflateEnd(&zs); dst.clear(); return false; }
			dst.resize(prev + kChunk);
			zs.next_out = dst.data() + prev;
			zs.avail_out = static_cast<uInt>(kChunk);
			ret = inflate(&zs, Z_NO_FLUSH);
			dst.resize(prev + (kChunk - zs.avail_out));
			if (ret != Z_OK && ret != Z_STREAM_END)
			{
				inflateEnd(&zs);
				dst.clear();
				return false;
			}
		}
		inflateEnd(&zs);
		return true;
	}

	bool AtomicReplaceFile(const char *src_temp, const char *dst_target)
	{
#ifdef _WIN32
		return MoveFileExW(GetWideChar(src_temp), GetWideChar(dst_target), MOVEFILE_REPLACE_EXISTING) != 0;
#else
		return std::rename(src_temp, dst_target) == 0;
#endif
	}
}


//------------------------------ File Sort Lists -------------------------------------------

const char *C4CFN_FLS[] =
{
	C4CFN_System,           C4FLS_System,
	C4CFN_Material,         C4FLS_Material,
	C4CFN_Graphics,         C4FLS_Graphics,
	C4CFN_DefFiles,         C4FLS_Def,
	C4CFN_PlayerFiles,      C4FLS_Player,
	C4CFN_ObjectInfoFiles,  C4FLS_Object,
	C4CFN_ScenarioFiles,    C4FLS_Scenario,
	C4CFN_FolderFiles,      C4FLS_Folder,
	C4CFN_ScenarioSections, C4FLS_Section,
	C4CFN_Sound,            C4FLS_Sound,
	C4CFN_Music,            C4FLS_Music,
	nullptr, nullptr
};

#ifdef _DEBUG
const char *szCurrAccessedEntry = nullptr;
int iC4GroupRewindFilePtrNoWarn = 0;
#endif

#ifdef _DEBUG
//#define C4GROUP_DUMP_ACCESS
#endif

//---------------------------- Global C4Group_Functions -------------------------------------------

static std::string C4Group_TempPath;
static const char *const C4Group_Ignore = "cvs;CVS;Thumbs.db;.orig;.svn";
const char **C4Group_SortList = nullptr;
bool (*C4Group_ProcessCallback)(const char *, int) = nullptr;

void C4Group_SetProcessCallback(bool (*callback)(const char *, int))
{
	C4Group_ProcessCallback = callback;
}

void C4Group_SetSortList(const char **sort_list)
{
	C4Group_SortList = sort_list;
}

void C4Group_SetTempPath(const char *path)
{
	if (!path || !path[0])
	{
		C4Group_TempPath.clear();
	}
	else
	{
		C4Group_TempPath = path;
		if (C4Group_TempPath.back() != DirectorySeparator)
		{
			C4Group_TempPath += DirectorySeparator;
		}
	}
}

const char *C4Group_GetTempPath()
{
	return C4Group_TempPath.c_str();
}

std::optional<std::string> C4Group_GetSegment(const char *list, int index, char separator)
{
	if (!list || index < 0)
	{
		return std::nullopt;
	}
	std::optional<std::string_view> segment = GetSection(list, index, separator);
	if (!segment)
	{
		return std::nullopt;
	}
	return std::string(*segment);
}

// Parent path of filename (see GetParentPath). If there is none, the filename itself.
static std::string C4Group_GetParentPath(const char *filename)
{
	return GetParentPath(filename).value_or(filename);
}

// Sets the entry's file name field of the group file format, cut to _MAX_FNAME
// characters like before
static void C4Group_SetEntryFileName(C4GroupEntryCore *entry, std::string_view name)
{
	static_assert(_MAX_FNAME < sizeof(entry->FileName), "file name field too small");
	size_t length = std::min<size_t>(name.size(), _MAX_FNAME);
	std::memcpy(entry->FileName, name.data(), length);
	entry->FileName[length] = '\0';
}

// Temporary file name for the given file name in the C4Group temp path
static std::string C4Group_MakeTempFilename(const char *filename)
{
	std::string temp_filename = C4Group_TempPath + filename;
	MakeTempFilename(&temp_filename);
	return temp_filename;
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
		 || IsModule(C4Group_Ignore, name); //not on Blacklist
}

bool C4Group_IsGroup(const char *filename)
{
	C4Group group;
	if (group.Open(filename))
	{
		group.Close();
		return true;
	}
	return false;
}

bool C4Group_CopyItem(const char *source, const char *target, bool no_sorting, bool reset_attributes)
{
	// Parameter check
	if (!source || !target || !source[0] || !target[0])
	{
		return false;
	}
	std::string target_path(target);

	// Backslash terminator indicates target is a path only (append filename)
	if (target_path.back() == DirectorySeparator)
	{
		target_path += GetFilename(source);
	}

	// Check for identical source and target
	// Note that attributes aren't reset here
	if (ItemIdentical(source, target_path.c_str()))
	{
		return true;
	}

	// Source and target are simple items
	if (ItemExists(source) && CreateItem(target_path.c_str()))
	{
		return CopyItem(source, target_path.c_str(), reset_attributes);
	}

	// For items within groups, attribute resetting isn't needed, because packing/unpacking will kill all
	// attributes anyway

	// Source & target
	C4Group source_parent;
	C4Group target_parent;
	std::string source_parent_path = C4Group_GetParentPath(source);
	std::string target_parent_path = C4Group_GetParentPath(target_path.c_str());

	// Temp filename
	std::string temp_filename = C4Group_MakeTempFilename(GetFilename(source));

	// Extract source to temp file
	if ( !source_parent.Open(source_parent_path.c_str())
	  || !source_parent.Extract(GetFilename(source), temp_filename.c_str())
	  || !source_parent.Close())
	{
		return false;
	}

	// Move temp file to target
	if ( !target_parent.Open(target_parent_path.c_str())
	  || !target_parent.SetNoSort(no_sorting)
	  || !target_parent.Move(temp_filename.c_str(), GetFilename(target_path.c_str()))
	  || !target_parent.Close())
	{
		EraseItem(temp_filename.c_str());
		return false;
	}

	return true;
}

bool C4Group_MoveItem(const char *source, const char *target, bool no_sorting)
{
	// Parameter check
	if (!source || !target || !source[0] || !target[0])
	{
		return false;
	}
	std::string target_path(target);

	// Backslash terminator indicates target is a path only (append filename)
	if (target_path.back() == DirectorySeparator)
	{
		target_path += GetFilename(source);
	}

	// Check for identical source and target
	if (ItemIdentical(source, target_path.c_str()))
	{
		return true;
	}

	// Source and target are simple items
	if (ItemExists(source) && CreateItem(target_path.c_str()))
	{
		C4ZipArchive::InvalidateCache(source);
		C4ZipArchive::InvalidateCache(target_path.c_str());
		// erase test file, because it may block moving a directory
		EraseItem(target_path.c_str());
		return MoveItem(source, target_path.c_str());
	}

	// Source & target
	C4Group source_parent;
	C4Group target_parent;
	std::string source_parent_path = C4Group_GetParentPath(source);
	std::string target_parent_path = C4Group_GetParentPath(target_path.c_str());

	// Temp filename
	std::string temp_filename = C4Group_MakeTempFilename(GetFilename(source));

	// Extract source to temp file
	if ( !source_parent.Open(source_parent_path.c_str())
	  || !source_parent.Extract(GetFilename(source),temp_filename.c_str())
	  || !source_parent.Close())
	{
		return false;
	}

	// Move temp file to target_path
	if ( !target_parent.Open(target_parent_path.c_str())
	  || !target_parent.SetNoSort(no_sorting)
	  || !target_parent.Move(temp_filename.c_str(), GetFilename(target_path.c_str()))
	  || !target_parent.Close())
	{
		EraseItem(temp_filename.c_str());
		return false;
	}

	// Delete original file
	if ( !source_parent.Open(source_parent_path.c_str())
	  || !source_parent.DeleteEntry(GetFilename(source))
	   || !source_parent.Close() )
	{
		return false;
	}

	return true;
}

bool C4Group_DeleteItem(const char *item_name, bool do_recycle)
{
	// Parameter check
	if (!item_name || !item_name[0])
	{
		return false;
	}

	// simple item?
	if (ItemExists(item_name))
	{
		C4ZipArchive::InvalidateCache(item_name);
		if (do_recycle)
		{
			return EraseItemSafe(item_name);
		}
		else
		{
			return EraseItem(item_name);
		}
	}

	// delete from mother
	C4Group parent;
	std::string parent_path = C4Group_GetParentPath(item_name);

	// Delete original file
	if ( !parent.Open(parent_path.c_str())
	  || !parent.DeleteEntry(GetFilename(item_name), do_recycle)
	  || !parent.Close() )
	{
		return false;
	}

	return true;
}

bool C4Group_PackDirectoryTo(const char *filename, const char *to_filename)
{
	// Check file type
	if (!DirectoryExists(filename))
	{
		return false;
	}
	// Target must not exist
	if (FileExists(to_filename))
	{
		return false;
	}
	// Ignore
	if (C4Group_TestIgnore(filename))
	{
		return true;
	}
	// Process message
	if (C4Group_ProcessCallback)
	{
		C4Group_ProcessCallback(filename, 0);
	}
	// Create group file
	C4Group group;
	if (!group.Open(to_filename, true))
	{
		return false;
	}
	// Add folder contents to group
	DirectoryIterator i(filename);
	for (; *i; i++)
	{
		// Ignore
		if (C4Group_TestIgnore(*i))
		{
			continue;
		}
		// Must pack?
		if (DirectoryExists(*i))
		{
			// Find temporary filename at C4Group temp path
			std::string temp_filename = C4Group_MakeTempFilename(GetFilename(*i));
			// Pack and move into group
			if (!C4Group_PackDirectoryTo(*i, temp_filename.c_str()))
			{
				break;
			}
			if (!group.Move(temp_filename.c_str(), GetFilename(*i)))
			{
				EraseFile(temp_filename.c_str());
				break;
			}
		}
		// Add normally otherwise
		else if (!group.Add(*i, nullptr))
		{
			break;
		}
	}
	// Something went wrong?
	if (*i)
	{
		// Close group and remove temporary file
		group.Close();
		EraseItem(to_filename);
		return false;
	}
	// Reset iterator
	i.Reset();
	// Close group
	group.SortByList(C4Group_SortList, filename);
	return group.Close();
}

bool C4Group_PackDirectory(const char *filename)
{
	// Make temporary filename
	std::string temp_filename(filename);
	MakeTempFilename(&temp_filename);

	// Pack directory
	if (!C4Group_PackDirectoryTo(filename, temp_filename.c_str()))
	{
		return false;
	}

	// Rename folder
	std::string temp_filename2(filename);
	MakeTempFilename(&temp_filename2);
	if (!RenameFile(filename, temp_filename2.c_str()))
	{
		return false;
	}
	// Name group file
	if (!RenameFile(temp_filename.c_str(), filename))
	{
		return false;
	}
	// Last: Delete folder
	return EraseDirectory(temp_filename2.c_str());
}

bool C4Group_PackDirectoryToZip(const char *filename, const char *to_filename)
{
	return C4Zip_PackDirectoryTo(filename, to_filename, C4Group_ProcessCallback);
}

bool C4Group_PackDirectoryZip(const char *filename)
{
	std::string temp_filename(filename);
	MakeTempFilename(&temp_filename);

	if (!C4Group_PackDirectoryToZip(filename, temp_filename.c_str()))
	{
		return false;
	}

	std::string temp_filename2(filename);
	MakeTempFilename(&temp_filename2);
	if (!RenameFile(filename, temp_filename2.c_str()))
	{
		EraseFile(temp_filename.c_str());
		return false;
	}
	if (!RenameFile(temp_filename.c_str(), filename))
	{
		RenameFile(temp_filename2.c_str(), filename);
		EraseFile(temp_filename.c_str());
		return false;
	}
	return EraseDirectory(temp_filename2.c_str());
}

bool C4Group_UnpackDirectory(const char *filename)
{
	// Already unpacked: success
	if (DirectoryExists(filename))
	{
		return true;
	}

	// Not a real file: unpack mother directory first
	std::optional<std::string> parent_filename;
	if (!FileExists(filename)
	 && (parent_filename = GetParentPath(filename))
	 && !C4Group_UnpackDirectory(parent_filename->c_str()))
	{
		return false;
	}

	// Open group
	C4Group group;
	if (!group.Open(filename))
	{
		return false;
	}

	// Process message
	if (C4Group_ProcessCallback)
	{
		C4Group_ProcessCallback(filename, 0);
	}

	// Create target directory
	std::string target_directory(filename);
	MakeTempFilename(&target_directory);
	if (!CreatePath(target_directory.c_str()))
	{
		group.Close();
		return false;
	}

	// Extract files to folder
	if (!group.Extract("*",target_directory.c_str()))
	{
		group.Close();
		return false;
	}

	// Close group
	group.Close();
	C4ZipArchive::InvalidateCache(filename);

	// Rename group file
	std::string temp_filename(filename);
	MakeTempFilename(&temp_filename);
	if (!RenameFile(filename, temp_filename.c_str()))
	{
		return false;
	}

	// Rename target directory
	if (!RenameFile(target_directory.c_str(), filename))
	{
		return false;
	}

	// Delete renamed group file
	return EraseItem(temp_filename.c_str());
}

bool C4Group_ExplodeDirectory(const char *filename)
{
	// Ignore
	if (C4Group_TestIgnore(filename))
	{
		return true;
	}

	// Unpack this directory
	if (!C4Group_UnpackDirectory(filename))
	{
		return false;
	}

	// Explode all children
	ForEachFile(filename, C4Group_ExplodeDirectory);

	// Success
	return true;
}

bool C4Group_ReadFile(const char *filename, StdBuf *data)
{
	// security
	if (!filename || !data)
	{
		return false;
	}

	// get mother path & file name
	std::string parent_path = C4Group_GetParentPath(filename);
	const char *entry_name = GetFilename(filename);

	// open parent group
	C4Group parent_group;
	if (!parent_group.Open(parent_path.c_str()))
	{
		return false;
	}
	// access the file
	size_t filesize;
	if (!parent_group.AccessEntry(entry_name, &filesize))
	{
		return false;
	}
	// create buffer
	data->New(filesize);
	// read it
	if (!parent_group.Read(data->getMData(), filesize))
	{
		data->Clear();
		return false;
	}
	// ok
	parent_group.Close();
	return true;
}

void MemScramble(uint8_t *buffer, int size)
{
	// XOR deface
	for (int cnt = 0; cnt < size; cnt++)
	{
		buffer[cnt] ^= 237;
	}
	// BYTE swap
	for (int cnt = 0; cnt + 2 < size; cnt += 3)
	{
		uint8_t temp = buffer[cnt];
		buffer[cnt] = buffer[cnt + 2];
		buffer[cnt + 2] = temp;
	}
}

//---------------------------------- C4Group ---------------------------------------------

struct C4Group::P
{
	enum SourceType
	{
		// No source; C4Group inactive
		ST_None,
		// C4Group backed by archive file
		ST_Packed,
		// C4Group backed by raw file system
		ST_Unpacked
	};

	SourceType SourceType = ST_None;
	std::string FileName;
	// Parent status
	C4Group *Mother = nullptr;
	bool ExclusiveChild = false;
	// File & Folder
	C4GroupEntry *SearchPtr = nullptr;
	CStdFile StdFile;
	size_t iCurrFileSize = 0; // size of last accessed file
						      // File only
	int FilePtr = 0;
	int MotherOffset = 0;
	int EntryOffset = 0;
	bool Modified = false;
	C4GroupEntry *FirstEntry = nullptr;
	uint8_t *pInMemEntry = nullptr;
	size_t iInMemEntrySize = 0; // for reading from entries prefetched into memory
	std::shared_ptr<const std::vector<uint8_t>> CachedEntryBuf;
	// ZIP archive backing (when SourceType == ST_Packed && IsZip)
	std::shared_ptr<C4ZipArchive> ZipArchive;
	std::string ZipPrefix; // "" for archive root, or "SubDir/" for prefix child view
	bool IsZip = false;
	// Gunzipped legacy C4Group blob when a legacy group is nested as a file inside a ZIP
	std::shared_ptr<const std::vector<uint8_t>> LegacyMemBlob;
#ifdef _DEBUG
	std::string sPrevAccessedEntry;
#endif
	// Folder only
	DirectoryIterator FolderSearch;
	C4GroupEntry FolderSearchEntry;
	C4GroupEntry LastFolderSearchEntry;

	bool LogToStdOutput = false;
	bool(*ProcessCallback)(const char *, int) = nullptr;
	std::string ErrorString;

	bool NoSort = false; // If this flag is set, all entries will be marked NoSort in AddEntry
};

C4GroupEntry::~C4GroupEntry()
{
	if (HoldBuffer)
		if (MemoryBuffer)
		{
			if (BufferIsStdbuf)
				StdBuf::DeletePointer(MemoryBuffer);
			else
				delete [] MemoryBuffer;
		}
}

void C4GroupEntry::Set(const DirectoryIterator &directories, const char * path)
{
	InplaceReconstruct(this);

	C4Group_SetEntryFileName(this, GetFilename(*directories));
	DiskPath = *directories;
	Size = directories.GetFileSize();
	Status = C4GRES_OnDisk;
	Packed = false;
	ChildGroup = false;
	// Notice folder entries are not checked for ChildGroup status.
	// This would cause extreme performance loss and be good for
	// use in entry list display only.
}

C4Group::C4Group()
	: p(new P)
{}

void C4Group::Init()
{
	auto new_p = std::make_unique<P>();
	// Copy persistent variables
	new_p->ProcessCallback = p->ProcessCallback;
	new_p->NoSort = p->NoSort;
	new_p->LogToStdOutput = p->LogToStdOutput;

	InplaceReconstruct(&Head);
	p = std::move(new_p);
}

C4Group::~C4Group()
{
	Clear();
}

bool C4Group::Error(const char *status_message)
{
	p->ErrorString = status_message;
	return false;
}

const char *C4Group::GetError()
{
	return p->ErrorString.c_str();
}

void C4Group::SetStdOutput(bool log_status)
{
	p->LogToStdOutput = log_status;
}

bool C4Group::Open(const char *group_name, bool do_create)
{
	if (!group_name)
	{
		return Error("Open: Null filename");
	}
	if (!group_name[0])
	{
		return Error("Open: Empty filename");
	}

	std::string group_name_native(group_name);
	// Convert to native path
	std::replace(group_name_native.begin(), group_name_native.end(), AltDirectorySeparator, DirectorySeparator);

	// Real reference
	if (FileExists(group_name_native.c_str()))
	{
		Init();
		return OpenReal(group_name_native.c_str());
	}

	// If requested, try creating a new group file
	if (do_create)
	{
		CStdFile temp;
		if (temp.Create(group_name_native.c_str(), false))
		{
			// Temporary file has been created
			temp.Close();
			Init();
			p->SourceType = P::ST_Packed; p->Modified = true;
			p->FileName = group_name_native;
			return true;
		}
	}

	// While not a real reference (child group), trace back to mother group or folder.
	// Open mother and child in exclusive mode.
	std::string group_name_real(group_name_native);
	do
	{
		if (!TruncatePath(&group_name_real))
		{
			return Error(FormatString(R"(Open("%s"): File not found)", group_name_native.c_str()).c_str());
		}
	}
	while (!FileExists(group_name_real.c_str()));

	// Open mother and child in exclusive mode
	auto mother = std::make_unique<C4Group>();
	mother->SetStdOutput(p->LogToStdOutput);
	if (!mother->Open(group_name_real.c_str()))
	{
		Clear();
		Error(mother->GetError());
		return false;
	}
	if (!OpenAsChild(mother.release(), group_name_native.c_str() + group_name_real.length() + 1, true))
	{
		Clear();
		return false;
	}

	// Success
	return true;
}

bool C4Group::OpenReal(const char *filename)
{
	// Get original filename
	if (!filename)
	{
		return false;
	}
	p->FileName = filename;

	// Folder
	if (C4PackCache::HasDirectory(GetName()) || DirectoryExists(GetName()))
	{
		// Ignore
		if (C4Group_TestIgnore(filename))
		{
			return Error(FormatString("OpenReal: filename '%s' ignored", filename).c_str());
		}
		// OpenReal: Simply set status and return
		p->SourceType = P::ST_Unpacked;
		ResetSearch();
		// Success
		return true;
	}

	// File: Try reading header and entries
	if (OpenRealGrpFile())
	{
		p->SourceType = P::ST_Packed;
		ResetSearch();
		return true;
	}
	else
	{
		return false;
	}

	return Error("OpenReal: Not a valid group");
}

bool C4Group::OpenRealGrpFile()
{
	// Auto-detect ZIP archive format by magic bytes
	if (C4ZipArchive::IsZipFile(GetName()))
	{
		std::string zip_err;
		auto zip = C4ZipArchive::OpenCached(GetName(), &zip_err);
		if (!zip)
		{
			return Error(zip_err.empty() ? "OpenRealGrpFile: Invalid ZIP archive" : zip_err.c_str());
		}
		p->ZipArchive = std::move(zip);
		p->ZipPrefix.clear();
		p->IsZip = true;
		return PopulateEntriesFromZip();
	}

	// Open StdFile
	if (!p->StdFile.Open(GetName(), true))
	{
		return Error("OpenRealGrpFile: Cannot open standard file");
	}

	// Read header
	if (!p->StdFile.Read((uint8_t*)&Head, sizeof(C4GroupHeader)))
	{
		return Error("OpenRealGrpFile: Error reading header");
	}
	MemScramble((uint8_t*)&Head, sizeof(C4GroupHeader));
	p->EntryOffset += sizeof(C4GroupHeader);

	// Check Header
	if (!SEqual(Head.Id, C4GroupFileID)
	|| (Head.Ver1 != C4GroupFileVer1)
	|| (Head.Ver2 > C4GroupFileVer2))
	{
		return Error("OpenRealGrpFile: Invalid header");
	}

	// Read Entries
	int file_entries = Head.Entries;
	Head.Entries = 0; // Reset, will be recounted by AddEntry
	C4GroupEntryCore corebuf;
	for (int cnt = 0; cnt<file_entries; cnt++)
	{
		if (!p->StdFile.Read((uint8_t*)&corebuf, sizeof(C4GroupEntryCore)))
		{
			return Error("OpenRealGrpFile: Error reading entries");
		}
		// New C4Groups have filenames in UTF-8
		std::string entryname(corebuf.FileName);
		EnsureUnicode(entryname);
		// Prevent overwriting of user stuff by malicuous groups
		C4InVal::ValidateFilename(&entryname[0],entryname.size());
		entryname.resize(std::strlen(entryname.c_str()));
		p->EntryOffset+=sizeof(C4GroupEntryCore);
		if (!AddEntry(C4GroupEntry::C4GRES_InGroup,
				      !!corebuf.ChildGroup,
		              corebuf.FileName,
					  corebuf.Size,
		              entryname.c_str(),
		              nullptr,
					  false,
					  false,
		              !!corebuf.Executable))
		{
			return Error("OpenRealGrpFile: Cannot add entry");
		}
	}

	return true;
}

bool C4Group::PopulateEntriesFromZip()
{
	if (!p->ZipArchive)
	{
		return Error("PopulateEntriesFromZip: No ZIP archive");
	}
	Head.Entries = 0;
	const auto &children = p->ZipArchive->ListChildren(p->ZipPrefix);
	C4GroupEntry *tail = p->FirstEntry;
	while (tail && tail->Next) tail = tail->Next;

	for (const C4ZipArchive::ChildEntry &child : children)
	{
		std::string entryname = child.name;
		EnsureUnicode(entryname);
		C4InVal::ValidateFilename(&entryname[0], entryname.size());
		entryname.resize(std::strlen(entryname.c_str()));

		// Mark nested packed group files (.ocs/.ocd/.ocf/.ocg/...) inside a ZIP as ChildGroup
		bool is_child_group = child.is_dir;
		if (!is_child_group && child.entry_index >= 0 && child.uncompressed_size >= 4 && HasC4GroupExtension(child.name))
		{
			uint8_t hdr[4] = {};
			size_t got = 0;
			if (p->ZipArchive->PeekEntryHeaderBytes(child.entry_index, hdr, sizeof(hdr), got))
			{
				if (C4ZipArchive::IsZipMagic(hdr, got) || IsLegacyC4GroupMagic(hdr, got))
				{
					is_child_group = true;
				}
			}
		}

		if (!AddEntry(C4GroupEntry::C4GRES_InGroup,
		              is_child_group,
		              child.name.c_str(),
		              static_cast<long>(child.uncompressed_size),
		              entryname.c_str(),
		              nullptr,
		              false,
		              false,
		              child.is_executable))
		{
			return Error("PopulateEntriesFromZip: Cannot add entry");
		}
		if (!tail) tail = p->FirstEntry;
		while (tail && tail->Next) tail = tail->Next;
		if (tail)
		{
			tail->ZipEntryIndex = child.entry_index;
			if (child.is_dir)
			{
				tail->ZipSourcePrefix = p->ZipPrefix + child.name + "/";
			}
		}
	}
	return true;
}

bool C4Group::AddEntry(C4GroupEntry::EntryStatus status,
                       bool add_as_child,
                       const char *filename,
                       long size,
                       const char *entry_name,
                       uint8_t *buffer,
                       bool delete_on_disk,
                       bool hold_buffer,
                       bool is_executable,
                       bool buffer_is_stdbuf)
{

	// Folder: add file to folder immediately
	if (p->SourceType == P::ST_Unpacked)
	{
		C4PackCache::InvalidatePath(GetName());
		// Close open StdFile
		p->StdFile.Close();

		// Get path to target folder file
		std::string target_folder_name(GetName());
		AppendBackslash(target_folder_name);
		if (entry_name)
		{
			target_folder_name += entry_name;
		}
		else
		{
			target_folder_name += GetFilename(filename);
		}

		switch (status)
		{

		case C4GroupEntry::C4GRES_OnDisk: // Copy/move file to folder
			if (!CopyItem(filename, target_folder_name.c_str()))
			{
				return false;
			}
			// Reset directory iterator to reflect new file
			ResetSearch(true);
			if (delete_on_disk && !EraseItem(filename))
			{
				return false;
			}
			return true;

		case C4GroupEntry::C4GRES_InMemory: { // Save buffer to file in folder
			CStdFile file;
			bool okay = false;
			if (file.Create(target_folder_name.c_str(), !!add_as_child))
			{
				okay = !!file.Write(buffer, size);
			}
			file.Close();
			ResetSearch(true);

			if (hold_buffer)
			{
				if (buffer_is_stdbuf) StdBuf::DeletePointer(buffer);
				else delete [] buffer;
			}

			return okay;
		}

		default: break; // InGrp & Deleted ignored
		}

		return Error("Add to folder: Invalid request");
	}


	// Group file: add to virtual entry list

	C4GroupEntry *next;
	C4GroupEntry *last;
	C4GroupEntry *current;

	// Delete existing entries of same name
	current = GetEntry(GetFilename(entry_name ? entry_name : filename));
	if (current)
	{
		current->Status = C4GroupEntry::C4GRES_Deleted;
		Head.Entries--;
	}

	// Allocate memory for new entry
	next = new C4GroupEntry;

	// Find end of list
	for (last = p->FirstEntry; last && last->Next; last = last->Next) {}

	// Init entry core data
	C4Group_SetEntryFileName(next, entry_name ? entry_name : GetFilename(filename));

	next->Size = size;
	next->ChildGroup = add_as_child;
	next->Offset = 0;
	next->Executable = is_executable;
	next->DeleteOnDisk = delete_on_disk;
	next->HoldBuffer = hold_buffer;
	next->BufferIsStdbuf = buffer_is_stdbuf;
	if (last)
	{
		next->Offset = last->Offset + last->Size;
	}

	// Init list entry data
	next->DiskPath = filename ? filename : "";
	next->Status = status;
	next->MemoryBuffer = buffer;
	next->Next = nullptr;
	next->NoSort = p->NoSort;

	// Append entry to list
	if (last) last->Next = next;
	else p->FirstEntry = next;

	// Increase virtual file count of group
	Head.Entries++;

	return true;
}

C4GroupEntry* C4Group::GetEntry(const char *entry_name)
{
	if (p->SourceType == P::ST_Unpacked)
	{
		return nullptr;
	}
	for (C4GroupEntry *entry = p->FirstEntry; entry; entry = entry->Next)
	{
		if (entry->Status != C4GroupEntry::C4GRES_Deleted
		&&  WildcardMatch(entry_name, entry->FileName))
		{
			return entry;
		}
	}
	return nullptr;
}

bool C4Group::Close()
{
	bool rewrite = false;

	if (p->SourceType == P::ST_None)
	{
		return false;
	}

	// Folder: just close
	if (p->SourceType == P::ST_Unpacked)
	{
		CloseExclusiveMother();
		Clear();
		return true;
	}

	// Rewrite check
	for (C4GroupEntry *entry = p->FirstEntry; entry; entry = entry->Next)
	{
		if (entry->Status != C4GroupEntry::C4GRES_InGroup)
		{
			rewrite = true;
		}
	}
	if (p->Modified)
	{
		rewrite = true;
	}

	// No rewrite: just close
	if (!rewrite)
	{
		CloseExclusiveMother();
		Clear();
		return true;
	}

	if (p->LogToStdOutput)
	{
		printf("Writing group file...\n");
	}

	// Set new version
	Head.Ver1 = C4GroupFileVer1;
	Head.Ver2 = C4GroupFileVer2;

	// Automatic sort
	SortByList(C4Group_SortList);

	// Save group contents to disk
	bool success = Save(false);

	// Close files
	CloseExclusiveMother();
	Clear();

	return !!success;
}

bool C4Group::Save(bool reopen)
{
	if (p->IsZip)
	{
		return SaveZip(reopen);
	}

	std::string temp_filename;
	std::string group_filename;

	// Create temporary core list with new actual offsets to be saved
	int32_t contents_size = 0;
	std::vector<C4GroupEntryCore> save_core(Head.Entries);
	int core_index = 0;
	for (C4GroupEntry *entry = p->FirstEntry; entry; entry = entry->Next)
	{
		if (entry->Status != C4GroupEntry::C4GRES_Deleted)
		{
			save_core[core_index]=(C4GroupEntryCore)*entry;
			// Make actual offset
			save_core[core_index].Offset = contents_size;
			contents_size += entry->Size;
			core_index++;
		}
	}

	// Hold contents in memory?
	bool hold_in_memory = !reopen && p->Mother && contents_size < C4GroupSwapThreshold;
	if (!hold_in_memory)
	{
		// Create target temp file (in temp directory!)
		group_filename = GetName();
		if (!C4Group_TempPath.empty())
		{
			temp_filename = C4Group_TempPath;
			temp_filename += GetFilename(GetName());
		}
		else
		{
			temp_filename = GetName();
		}
		MakeTempFilename(&temp_filename);
		// (Temp file must not have the same name as the group.)
		if (temp_filename == group_filename)
		{
			temp_filename += ".tmp"; // Add a second temp extension
			MakeTempFilename(&temp_filename);
		}
	}

	// Create the new (temp) group file
	// (the file name is not used if held in memory)
	CStdFile temp_file;
	if (!temp_file.Create(temp_filename.c_str(), true, false, hold_in_memory))
	{
		return Error("Close: ...");
	}

	// Save header and core list
	C4GroupHeader header_buffer = Head;
	MemScramble((uint8_t*)&header_buffer, sizeof(C4GroupHeader));
	if (!temp_file.Write((uint8_t*)&header_buffer, sizeof(C4GroupHeader))
	 || !temp_file.Write((uint8_t*)save_core.data(), Head.Entries*sizeof(C4GroupEntryCore)))
	{
		temp_file.Close();
		return Error("Close: ...");
	}

	// Save Entries to temp file
	int total_size = 0;
	for (C4GroupEntry *entry = p->FirstEntry; entry; entry = entry->Next)
	{
		total_size += entry->Size;
	}
	int size_done = 0;
	for (C4GroupEntry *entry = p->FirstEntry; entry; entry = entry->Next)
	{
		if (AppendEntry2StdFile(entry, temp_file))
		{
			size_done += entry->Size;
			if (total_size && p->ProcessCallback)
			{
				p->ProcessCallback(entry->FileName, 100 * size_done / total_size);
			}
		}
		else
		{
			temp_file.Close();
			return false;
		}
	}

	// Write
	std::unique_ptr<StdBuf> buffer;
	temp_file.Close(hold_in_memory ? &buffer : nullptr);

	// Child: move temp file to mother
	if (p->Mother)
	{
		if (hold_in_memory)
		{
			if (!p->Mother->Add(GetFilename(GetName()), *buffer, true, true))
			{
				buffer.reset();
				CloseExclusiveMother();
				Clear();
				return Error("Close: Cannot move rewritten child data to mother");
			}
			buffer.reset();
		}
		else
		{
			if (!p->Mother->Move(temp_filename.c_str(), GetFilename(GetName())))
			{
				CloseExclusiveMother();
				Clear();
				return Error("Close: Cannot move rewritten child temp file to mother");
			}
		}
		Clear();
		return true;
	}

	// Clear (close file)
	Clear();

	// Delete old group file, rename new file
	if (!EraseFile(group_filename.c_str()))
	{
		return Error("Close: Cannot erase temp file");
	}
	if (!RenameFile(temp_filename.c_str(), group_filename.c_str()))
	{
		return Error("Close: Cannot rename group file");
	}

	// Should reopen the file?
	if (reopen)
	{
		OpenReal(group_filename.c_str());
	}

	return true;
}

bool C4Group::SaveZip(bool reopen)
{
	// A ZIP child of an unpacked folder is a real file on disk at GetFullName(),
	// so save it atomically on disk instead of passing it through Mother->Add() (which gzips child groups).
	const bool save_to_disk = (!p->Mother || p->Mother->p->SourceType == P::ST_Unpacked);
	std::string group_filename = save_to_disk ? GetFullName() : GetName();
	std::string unpacked_mother_dir = (p->Mother && p->Mother->p->SourceType == P::ST_Unpacked) ? p->Mother->GetName() : "";
	std::string temp_filename;
	std::vector<std::string> disk_files_to_delete;

	{
		C4ZipWriter writer;

		auto add_zip_subtree = [&](const std::shared_ptr<C4ZipArchive> &src_zip,
		                           const std::string &src_prefix,
		                           const std::string &dst_prefix) -> bool
		{
			bool added_any = false;
			const auto &entries = src_zip->Entries();
			for (int i = 0; i < static_cast<int>(entries.size()); ++i)
			{
				const auto &e = entries[static_cast<size_t>(i)];
				if (src_prefix.empty() ||
				    (e.path.size() > src_prefix.size() &&
				     StartsWithNoCase(e.path, src_prefix)))
				{
					std::string rel = e.path.substr(src_prefix.size());
					if (!writer.AddArchiveEntry(dst_prefix + rel, src_zip, i, e.is_executable))
					{
						return false;
					}
					added_any = true;
				}
			}
			for (const std::string &dir : src_zip->EmptyDirs())
			{
				if (src_prefix.empty() ||
				    (dir.size() > src_prefix.size() &&
				     StartsWithNoCase(dir, src_prefix)))
				{
					std::string rel = dir.substr(src_prefix.size());
					writer.AddEmptyDir(dst_prefix + rel);
					added_any = true;
				}
			}
			if (!added_any && !dst_prefix.empty())
			{
				writer.AddEmptyDir(dst_prefix);
			}
			return true;
		};

		for (C4GroupEntry *entry = p->FirstEntry; entry; entry = entry->Next)
		{
			if (entry->Status == C4GroupEntry::C4GRES_Deleted)
			{
				continue;
			}
			switch (entry->Status)
			{
			case C4GroupEntry::C4GRES_InGroup:
				if (!p->ZipArchive)
				{
					return Error("SaveZip: Missing backing ZIP archive");
				}
				if (entry->ChildGroup && entry->ZipEntryIndex < 0)
				{
					std::string src_prefix = !entry->ZipSourcePrefix.empty()
						? entry->ZipSourcePrefix
						: (p->ZipPrefix + entry->FileName + "/");
					std::string dst_prefix = std::string(entry->FileName) + "/";
					if (!add_zip_subtree(p->ZipArchive, src_prefix, dst_prefix))
					{
						return Error("SaveZip: Cannot copy child prefix");
					}
				}
				else if (entry->ZipEntryIndex >= 0)
				{
					if (!writer.AddArchiveEntry(entry->FileName, p->ZipArchive, entry->ZipEntryIndex, !!entry->Executable))
					{
						return Error("SaveZip: Cannot add existing entry");
					}
				}
				break;

			case C4GroupEntry::C4GRES_OnDisk:
				if (DirectoryExists(entry->DiskPath.c_str()))
				{
					if (!writer.AddDirectoryTree(entry->DiskPath.c_str(), entry->FileName))
					{
						return Error("SaveZip: Cannot add directory tree");
					}
				}
				else if (entry->ChildGroup && C4ZipArchive::IsZipFile(entry->DiskPath.c_str()))
				{
					auto child_zip = C4ZipArchive::Open(entry->DiskPath.c_str());
					if (!child_zip || !add_zip_subtree(child_zip, "", std::string(entry->FileName) + "/"))
					{
						return Error("SaveZip: Cannot flatten child ZIP");
					}
				}
				else
				{
					if (!writer.AddDiskFile(entry->FileName, entry->DiskPath, !!entry->Executable))
					{
						return Error("SaveZip: Cannot add disk file");
					}
				}
				if (entry->DeleteOnDisk)
				{
					disk_files_to_delete.push_back(entry->DiskPath);
				}
				break;

			case C4GroupEntry::C4GRES_InMemory:
				if (entry->ChildGroup && entry->MemoryBuffer && C4ZipArchive::IsZipMagic(entry->MemoryBuffer, static_cast<size_t>(entry->Size)))
				{
					std::vector<uint8_t> child_bytes(entry->MemoryBuffer, entry->MemoryBuffer + entry->Size);
					auto child_zip = C4ZipArchive::OpenFromMemory(std::move(child_bytes));
					if (!child_zip || !add_zip_subtree(child_zip, "", std::string(entry->FileName) + "/"))
					{
						return Error("SaveZip: Cannot flatten in-memory child ZIP");
					}
				}
				else
				{
					std::vector<uint8_t> data;
					if (entry->Size > 0 && entry->MemoryBuffer)
					{
						data.assign(entry->MemoryBuffer, entry->MemoryBuffer + entry->Size);
					}
					if (!writer.AddMemoryEntry(entry->FileName, std::move(data), !!entry->Executable))
					{
						return Error("SaveZip: Cannot add in-memory entry");
					}
				}
				break;

			default:
				return Error("SaveZip: Unknown entry status");
			}
		}

		std::function<bool(const char *, int)> progress_cb;
		if (p->ProcessCallback)
		{
			auto cb = p->ProcessCallback;
			progress_cb = [cb](const char *name, int pct) { return cb(name, pct); };
		}

		std::string zip_err;
		if (!save_to_disk)
		{
			std::vector<uint8_t> mem_zip;
			if (!writer.WriteToMemory(mem_zip, progress_cb, &zip_err))
			{
				return Error(zip_err.empty() ? "SaveZip: Failed writing child ZIP" : zip_err.c_str());
			}
			for (const std::string &del_path : disk_files_to_delete)
			{
				EraseItem(del_path.c_str());
			}
			StdBuf buffer;
			buffer.Copy(mem_zip.data(), mem_zip.size());
			if (!p->Mother->Add(GetFilename(GetName()), buffer, true, true))
			{
				CloseExclusiveMother();
				Clear();
				return Error("SaveZip: Cannot move rewritten child data to mother");
			}
			Clear();
			return true;
		}

		// Write temp file in the same directory as group_filename so AtomicReplaceFile stays on the same filesystem
		temp_filename = group_filename;
		MakeTempFilename(&temp_filename);
		if (temp_filename == group_filename)
		{
			temp_filename += ".tmp";
			MakeTempFilename(&temp_filename);
		}

		if (!writer.WriteToFile(temp_filename.c_str(), progress_cb, &zip_err))
		{
			return Error(zip_err.empty() ? "SaveZip: Failed writing ZIP file" : zip_err.c_str());
		}
	} // Destroy writer before Clear() so all shared_ptr<C4ZipArchive> handles are released!

	for (const std::string &del_path : disk_files_to_delete)
	{
		EraseItem(del_path.c_str());
	}

	// Close backing archive handle & evict from cache before replacing file on disk (required on Windows)
	Clear();
	C4ZipArchive::InvalidateCache(group_filename.c_str());
	if (!unpacked_mother_dir.empty())
	{
		C4PackCache::InvalidatePath(unpacked_mother_dir.c_str());
	}

	if (!AtomicReplaceFile(temp_filename.c_str(), group_filename.c_str()))
	{
		// Keep temp_filename intact on failure so data is not lost
		return Error("SaveZip: Cannot replace group file");
	}

	if (reopen)
	{
		return OpenReal(group_filename.c_str());
	}
	return true;
}

void C4Group::Clear()
{
	if (p)
	{
		// Delete entries
		C4GroupEntry *next;
		while (p->FirstEntry)
		{
			next = p->FirstEntry->Next;
			delete p->FirstEntry;
			p->FirstEntry = next;
		}
		// Close std file
		p->StdFile.Close();
		// Delete mother
		if (p->Mother && p->ExclusiveChild)
		{
			delete p->Mother;
			p->Mother = nullptr;
		}
	}
	// Reset
	Init();
}

bool C4Group::AppendEntry2StdFile(C4GroupEntry *entry, CStdFile &target)
{
	CStdFile source;
	uint8_t buffer;

	switch (entry->Status)
	{

	case C4GroupEntry::C4GRES_InGroup: // Copy from group to std file
		if (!SetFilePtr(entry->Offset))
			return Error("AE2S: Cannot set file pointer");
		for (long current_size = entry->Size; current_size > 0; current_size--)
		{
			if (!Read(&buffer, 1))
			{
				return Error("AE2S: Cannot read entry from group file");
			}
			if (!target.Write(&buffer, 1))
			{
				return Error("AE2S: Cannot write to target file");
			}
		}
		break;

	case C4GroupEntry::C4GRES_OnDisk: // Copy/move from disk item to std file
	{
		std::string file_source = entry->DiskPath;

		// Disk item is a directory
		if (DirectoryExists(entry->DiskPath.c_str()))
		{
			return Error("AE2S: Cannot add directory to group file");
		}

		// Resort group if neccessary
		// (The group might be renamed by adding, forcing a resort; skip for ZIP children which are canonically sorted)
		const bool is_zip_child = entry->ChildGroup && C4ZipArchive::IsZipFile(file_source.c_str());
		bool has_temp_file = false;
		if (entry->ChildGroup
		&& !is_zip_child
		&& !entry->NoSort
		&& !SEqual(GetFilename(file_source.c_str()), entry->FileName))
		{
			// copy group
			MakeTempFilename(&file_source);
			if (!CopyItem(entry->DiskPath.c_str(), file_source.c_str()))
			{
				return Error("AE2S: Cannot copy item");
			}
			// open group and resort
			C4Group SortGrp;
			if (!SortGrp.Open(file_source.c_str()))
			{
				return Error("AE2S: Cannot open group");
			}
			if (!SortGrp.SortByList(C4Group_SortList, entry->FileName))
			{
				return Error("AE2S: Cannot resort group");
			}
			has_temp_file = true;
			// close group (won't be saved if the sort didn't change)
			SortGrp.Close();
		}

		// Append disk source to target file (open ZIP children raw; only legacy C4Group children are gzip-unwrapped)
		if (!source.Open(file_source.c_str(), entry->ChildGroup && !is_zip_child))
		{
			return Error("AE2S: Cannot open on-disk file");
		}
		for (long current_size = entry->Size; current_size > 0; current_size--)
		{
			if (!source.Read(&buffer, 1))
			{
				source.Close();
				return Error("AE2S: Cannot read on-disk file");
			}
			if (!target.Write(&buffer, 1))
			{
				source.Close();
				return Error("AE2S: Cannot write to target file");
			}
		}
		source.Close();

		// Erase temp file
		if (has_temp_file)
		{
			EraseItem(file_source.c_str());
		}
		// Erase disk source if requested
		if (entry->DeleteOnDisk)
		{
			EraseItem(entry->DiskPath.c_str());
		}

		break;
	}

	case C4GroupEntry::C4GRES_InMemory: // Copy from mem to std file
		if (!entry->MemoryBuffer)
		{
			return Error("AE2S: no buffer");
		}
		if (!target.Write(entry->MemoryBuffer, entry->Size))
		{
			return Error("AE2S: writing error");
		}
		break;

	case C4GroupEntry::C4GRES_Deleted: // Don't save
		break;

	default: // Unknown file status
		return Error("AE2S: Unknown file status");
	}

	return true;
}

void C4Group::ResetSearch(bool reload_contents)
{
	switch (p->SourceType)
	{
	case P::ST_Unpacked:
		p->SearchPtr = nullptr;
		p->FolderSearch.Reset(GetName(), reload_contents);
		if (*p->FolderSearch)
		{
			p->FolderSearchEntry.Set(p->FolderSearch, GetName());
			p->SearchPtr = &p->FolderSearchEntry;
		}
		break;
	case P::ST_Packed:
		p->SearchPtr = p->FirstEntry;
		break;
	default: break; // InGrp & Deleted ignored
	}
}

C4GroupEntry* C4Group::GetNextFolderEntry()
{
	if (*++p->FolderSearch)
	{
		p->FolderSearchEntry.Set(p->FolderSearch, GetName());
		return &p->FolderSearchEntry;
	}
	else
	{
		return nullptr;
	}
}

C4GroupEntry* C4Group::SearchNextEntry(const char *entry_name)
{
	// Wildcard "*.*" is expected to find all files: substitute correct wildcard "*"
	if (SEqual(entry_name, "*.*"))
	{
		entry_name = "*";
	}
	// Search by group type
	C4GroupEntry *pEntry;
	switch (p->SourceType)
	{
		// - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - -
	case P::ST_Packed:
		for (pEntry = p->SearchPtr; pEntry; pEntry = pEntry->Next)
			if (pEntry->Status != C4GroupEntry::C4GRES_Deleted)
				if (WildcardMatch(entry_name, pEntry->FileName))
				{
					p->SearchPtr = pEntry->Next;
					return pEntry;
				}
		break;
		// - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - -
	case P::ST_Unpacked:
		for (pEntry = p->SearchPtr; pEntry; pEntry = GetNextFolderEntry())
			if (WildcardMatch(entry_name, pEntry->FileName))
				if (!C4Group_TestIgnore(pEntry->FileName))
				{
					p->LastFolderSearchEntry=(*pEntry);
					pEntry=&p->LastFolderSearchEntry;
					p->SearchPtr = GetNextFolderEntry();
					return pEntry;
				}
		break;
		// - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - -
	default: break; // InGrp & Deleted ignored
	}
	// No entry found: reset search pointer
	p->SearchPtr = nullptr;
	return nullptr;
}

bool C4Group::SetFilePtr(int offset)
{

	if (p->SourceType == P::ST_Unpacked)
		return Error("SetFilePtr not implemented for Folders");

	// ensure mother is at correct pos
	if (p->Mother) p->Mother->EnsureChildFilePtr(this);

	// Rewind if necessary
	if (p->FilePtr>offset)
		if (!RewindFilePtr()) return false;

	// Advance to target pointer
	if (p->FilePtr<offset)
		if (!AdvanceFilePtr(offset- p->FilePtr)) return false;

	return true;
}

bool C4Group::Advance(int offset)
{
	assert(offset >= 0);
	// cached advance
	if (p->pInMemEntry)
	{
		if (p->iInMemEntrySize < size_t(offset)) return false;
		p->iInMemEntrySize -= offset;
		p->pInMemEntry += offset;
		return true;
	}
	// uncached advance
	if (p->SourceType == P::ST_Unpacked) return !!p->StdFile.Advance(offset);
	// packed: read and discard, a block at a time
	uint8_t buf[4096];
	while (offset > 0)
	{
		size_t chunk = std::min<size_t>(offset, sizeof(buf));
		if (!Read(buf, chunk)) return false;
		offset -= chunk;
	}
	return true;
}

bool C4Group::Read(void *buffer, size_t size)
{
	// Access cached entry from memory?
	if (p->pInMemEntry)
	{
		if (p->iInMemEntrySize < size) return Error("ReadCached:");
		if (size > 0) memcpy(buffer, p->pInMemEntry, size);
		p->iInMemEntrySize -= size;
		p->pInMemEntry += size;
		return true;
	}
	// Not cached. Read from file.
	switch (p->SourceType)
	{
	case P::ST_Packed:
		// Child group: read from mother group
		if (p->Mother)
		{
			if (!p->Mother->Read(buffer, size))
				{ RewindFilePtr(); return Error("Read:"); }
		}
		// Regular group: read from standard file
		else
		{
			if (!p->StdFile.Read(buffer, size))
				{ RewindFilePtr(); return Error("Read:"); }
		}
		p->FilePtr+=size;
		break;
	case P::ST_Unpacked:
		if (!p->StdFile.Read(buffer, size)) return Error("Read: Error reading from folder contents");
		break;
	default: break; // InGrp & Deleted ignored
	}

	return true;
}

bool C4Group::AdvanceFilePtr(int offset)
{
	// Child group file: pass command to mother
	if ((p->SourceType == P::ST_Packed) && p->Mother)
	{

		// Ensure mother file ptr for it may have been moved by foreign access to mother
		if (!p->Mother->EnsureChildFilePtr(this))
			return false;

		if (!p->Mother->AdvanceFilePtr(offset))
			return false;

	}
	// Regular group
	else if (p->SourceType == P::ST_Packed)
	{
		if (!p->StdFile.Advance(offset))
			return false;
	}
	// Open folder
	else
	{
		if (!p->StdFile.Advance(offset))
			return false;
	}

	// Advanced
	p->FilePtr+=offset;

	return true;
}

bool C4Group::RewindFilePtr()
{

#ifdef _DEBUG
	if (szCurrAccessedEntry && !iC4GroupRewindFilePtrNoWarn)
	{
		LogF("C4Group::RewindFilePtr() for %s (%s) after %s", szCurrAccessedEntry ? szCurrAccessedEntry : "???", GetName(), !p->sPrevAccessedEntry.empty() ? p->sPrevAccessedEntry.c_str() : "???");
		szCurrAccessedEntry = nullptr;
	}
#endif

	// Child group file: pass command to mother
	if ((p->SourceType == P::ST_Packed) && p->Mother)
	{
		if (!p->Mother->SetFilePtr2Entry(GetName(),true)) // Set to group file start
			return false;
		if (!p->Mother->AdvanceFilePtr(p->EntryOffset)) // Advance data offset
			return false;
	}
	// Regular group or open folder: rewind standard file
	else
	{
		if (!p->StdFile.Rewind()) // Set to group file start
			return false;
		if (!p->StdFile.Advance(p->EntryOffset)) // Advance data offset
			return false;
	}

	p->FilePtr = 0;

	return true;
}

bool C4Group::Merge(const char *folders)
{
	bool move = true;

	if (p->LogToStdOutput) printf("%s...\n",move ? "Moving" : "Adding");

	// Add files & directories
	int iFileCount = 0;
	DirectoryIterator i;

	// Process segmented path & search wildcards
	char cSeparator = (SCharCount(';', folders) ? ';' : '|');
	for (int cseg = 0; std::optional<std::string> szFileName = C4Group_GetSegment(folders, cseg, cSeparator); cseg++)
	{
		i.Reset(szFileName->c_str());
		while (*i)
		{
			// File count
			iFileCount++;
			// Process output & callback
			if (p->LogToStdOutput) printf("%s\n",GetFilename(*i));
			if (p->ProcessCallback)
				p->ProcessCallback(GetFilename(*i),0); // cbytes/tbytes
			// AddEntryOnDisk
			AddEntryOnDisk(*i, nullptr, move);
			++i;
		}
	}

	if (p->LogToStdOutput) printf("%d file(s) %s.\n",iFileCount, move ? "moved" : "added");

	return true;
}

bool C4Group::AddEntryOnDisk(const char *filename,
                             const char *entry_name,
                             bool move)
{

	// Do not process yourself
	if (ItemIdentical(filename, GetName())) return true;

	// Temp filename (when packing a directory, filename is changed to point into it)
	std::string temp_filename;

	// File is a directory: copy to temp path, pack, and add packed file
	if (DirectoryExists(filename))
	{
		// Ignore
		if (C4Group_TestIgnore(filename)) return true;
		if (p->IsZip)
		{
			if (!entry_name) entry_name = GetFilename(filename);
			if (move)
			{
				if (!C4Group_TempPath.empty()) { temp_filename = C4Group_TempPath; temp_filename += GetFilename(filename); }
				else temp_filename = filename;
				MakeTempFilename(&temp_filename);
				if (!MoveItem(filename, temp_filename.c_str())) return Error("AddEntryOnDisk: Move failure");
				filename = temp_filename.c_str();
			}
			return AddEntry(C4GroupEntry::C4GRES_OnDisk,
			                true,
			                filename,
			                0,
			                entry_name,
			                nullptr,
			                move,
			                false,
			                false);
		}
		// Temp filename
		if (!C4Group_TempPath.empty()) { temp_filename = C4Group_TempPath; temp_filename += GetFilename(filename); }
		else temp_filename = filename;
		MakeTempFilename(&temp_filename);
		// Copy or move item to temp file (moved items might be killed if later process fails)
		if (move) { if (!MoveItem(filename, temp_filename.c_str())) return Error("AddEntryOnDisk: Move failure"); }
		else { if (!CopyItem(filename, temp_filename.c_str())) return Error("AddEntryOnDisk: Copy failure"); }
		// Pack temp file
		if (!C4Group_PackDirectory(temp_filename.c_str())) return Error("AddEntryOnDisk: Pack directory failure");
		// Add temp file
		if (!entry_name) entry_name = GetFilename(filename);
		filename = temp_filename.c_str();
		move = true;
	}

	// Determine size
	bool fIsZip = C4ZipArchive::IsZipFile(filename);
	bool fIsGroup = fIsZip || !!C4Group_IsGroup(filename);
	int size = (fIsGroup && !fIsZip) ? UncompressedFileSize(filename) : FileSize(filename);

	// Determine executable bit (linux only)
	bool is_executable = false;
#ifdef __linux__
	is_executable = (access(filename, X_OK) == 0);
#endif

	// AddEntry
	return AddEntry(C4GroupEntry::C4GRES_OnDisk,
	                fIsGroup,
	                filename,
	                size,
					entry_name,
	                nullptr,
	                move,
	                false,
	                is_executable);

}

bool C4Group::Add(const char *filename, const char *entry_name)
{
	bool move = false;

	if (p->LogToStdOutput)
	{
		printf("%s %s as %s...\n", move ? "Moving" : "Adding", GetFilename(filename), entry_name ? entry_name : GetFilename(filename));
	}

	return AddEntryOnDisk(filename, entry_name, move);
}

bool C4Group::Move(const char *filename, const char *entry_name)
{
	bool move = true;

	if (p->LogToStdOutput)
	{
		printf("%s %s as %s...\n", move ? "Moving" : "Adding", GetFilename(filename), entry_name ? entry_name : GetFilename(filename));
	}

	return AddEntryOnDisk(filename, entry_name, move);
}

bool C4Group::Delete(const char *files, bool recursive)
{
	int fcount = 0;
	C4GroupEntry *tentry;

	// Segmented file specs
	if (SCharCount(';', files) || SCharCount('|', files))
	{
		char cSeparator = (SCharCount(';', files) ? ';' : '|');
		bool success = true;
		for (int cseg = 0; std::optional<std::string> filespec = C4Group_GetSegment(files, cseg, cSeparator); cseg++)
			if (!Delete(filespec->c_str(), recursive))
				success = false;
		return success; // Would be nicer to return the file count and add up all counts from recursive actions...
	}

	// Delete all matching Entries
	if (p->SourceType == P::ST_Unpacked)
		C4PackCache::InvalidatePath(GetName());
	ResetSearch();
	while ((tentry = SearchNextEntry(files)))
	{
		// StdOutput
		if (p->LogToStdOutput) printf("%s\n",tentry->FileName);
		if (!DeleteEntry(tentry->FileName))
			return Error("Delete: Could not delete entry");
		fcount++;
	}

	// Recursive: process sub groups
	if (recursive)
	{
		C4Group hChild;
		ResetSearch();
		while ((tentry = SearchNextEntry("*")))
			if (tentry->ChildGroup)
				if (hChild.OpenAsChild(this, tentry->FileName))
				{
					hChild.SetStdOutput(p->LogToStdOutput);
					hChild.Delete(files, recursive);
					hChild.Close();
				}
	}

	// StdOutput
	if (p->LogToStdOutput)
		printf("%d file(s) deleted.\n",fcount);

	return true; // Would be nicer to return the file count and add up all counts from recursive actions...
}

bool C4Group::DeleteEntry(const char *filename, bool do_recycle)
{
	if (p->SourceType == P::ST_Unpacked)
		C4PackCache::InvalidatePath(GetName());
	switch (p->SourceType)
	{
	case P::ST_Packed:
		// Get entry
		C4GroupEntry *pEntry;
		if (!(pEntry = GetEntry(filename))) return false;
		// Delete moved source files
		if (pEntry->Status == C4GroupEntry::C4GRES_OnDisk)
			if (pEntry->DeleteOnDisk)
			{
				EraseItem(pEntry->DiskPath.c_str());
			}
		// (moved buffers are deleted by ~C4GroupEntry)
		// Delete status and update virtual file count
		pEntry->Status = C4GroupEntry::C4GRES_Deleted;
		Head.Entries--;
		break;
	case P::ST_Unpacked:
	{
		p->StdFile.Close();
		std::string path = FormatString("%s%c%s", GetName(),DirectorySeparator, filename);

		if (do_recycle)
		{
			if (!EraseItemSafe(path.c_str())) return false;
		}
		else
		{
			if (!EraseItem(path.c_str())) return false;
		}
		// refresh file list
		ResetSearch(true);
		break;
	}
	default: break; // InGrp & Deleted ignored
	}
	return true;
}

bool C4Group::Rename(const char *filename, const char *new_name)
{

	if (p->LogToStdOutput)
	{
		printf("Renaming %s to %s...\n",filename, new_name);
	}

	if (p->SourceType == P::ST_Unpacked)
		C4PackCache::InvalidatePath(GetName());
	switch (p->SourceType)
	{
	case P::ST_Packed:
		// Get entry
		C4GroupEntry *pEntry;
		if (!(pEntry = GetEntry(filename)))
		{
			return Error("Rename: File not found");
		}
		// Check double name
		if (GetEntry(new_name) && !SEqualNoCase(new_name, filename))
		{
			return Error("Rename: File exists already");
		}
		// Rename
		C4Group_SetEntryFileName(pEntry, new_name);
		p->Modified = true;
		break;
	case P::ST_Unpacked:
	{
		p->StdFile.Close();

		std::string path(GetName());
		AppendBackslash(path);
		path += filename;

		std::string path2(GetName());
		AppendBackslash(path2);
		path2 += new_name;

		if (!RenameFile(path.c_str(), path2.c_str()))
		{
			return Error("Rename: Failure");
		}
		// refresh file list
		ResetSearch(true);
		break;
	}
	default: break; // InGrp & Deleted ignored
	}

	return true;
}

bool C4Group_IsExcluded(const char *filename, const char *exclude_list)
{
	// No file or no exclude list
	if (!filename || !filename[0] || !exclude_list || !exclude_list[0])
	{
		return false;
	}
	// Process segmented exclude list
	char separator = (SCharCount(';', exclude_list) ? ';' : '|');
	for (int i = 0; std::optional<std::string> segment = C4Group_GetSegment(exclude_list, i, separator); i++)
	{
		if (WildcardMatch(segment->c_str(), GetFilename(filename)))
		{
			return true;
		}
	}
	// No match
	return false;
}

bool C4Group::Extract(const char *files, const char *destination, const char *exclude)
{
	// StdOutput
	if (p->LogToStdOutput)
	{
		printf("Extracting");
		if (destination)
		{
			printf(" to %s",destination);
		}
		printf("...\n");
	}

	int filecount = 0;
	int current_bytes = 0;
	int total_bytes = EntrySize();
	C4GroupEntry *entry;


	// Process segmented list
	char separator = (SCharCount(';', files) ? ';' : '|');
	for (int segment_index = 0; std::optional<std::string> filename = C4Group_GetSegment(files, segment_index, separator); segment_index++)
	{
		// Search all entries
		ResetSearch();
		while ((entry = SearchNextEntry(filename->c_str())))
		{
			// skip?
			if (C4Group_IsExcluded(entry->FileName, exclude))
			{
				continue;
			}
			// Process data & output
			if (p->LogToStdOutput)
			{
				printf("%s\n", entry->FileName);
			}
			current_bytes += entry->Size;
			if (p->ProcessCallback)
			{
				p->ProcessCallback(entry->FileName, 100 * current_bytes / std::max(total_bytes, 1));
			}

			// Extract
			if (!ExtractEntry(entry->FileName, destination))
			{
				return Error("Extract: Could not extract entry");
			}

			filecount++;
		}
	}

	if (p->LogToStdOutput)
	{
		printf("%d file(s) extracted.\n", filecount);
	}

	return true;
}

bool C4Group::ExtractEntry(const char *filename, const char *destination)
{
	CStdFile temp_file;
	CStdFile dummy;
	std::string temp_file_name;
	std::string target_file_name;

	// Target file name
	if (destination)
	{
		target_file_name = destination;
		if (DirectoryExists(target_file_name.c_str()))
		{
			AppendBackslash(target_file_name);
			target_file_name += filename;
		}
	}
	else
	{
		target_file_name = filename;
	}

	// Extract
	switch (p->SourceType)
	{
	case P::ST_Packed: // Copy entry to target
		// Get entry
		C4GroupEntry *entry;
		if (!(entry = GetEntry(filename)))
		{
			return Error("Extract: Entry not found");
		}

		// ZIP-backed prefix directory: extract recursively as a directory on disk
		if (p->IsZip && entry->ChildGroup && entry->Status == C4GroupEntry::C4GRES_InGroup && entry->ZipEntryIndex < 0)
		{
			if (!CreatePath(target_file_name.c_str()))
			{
				return Error("Extract: Cannot create target directory");
			}
			C4Group child;
			if (!child.OpenAsChild(this, entry->FileName))
			{
				return Error("Extract: Cannot open child prefix");
			}
			child.SetStdOutput(p->LogToStdOutput);
			bool ok = child.Extract("*", target_file_name.c_str());
			child.Close();
			if (!ok)
			{
				return Error("Extract: Failed extracting child directory");
			}
			break;
		}

		// ZIP-backed regular file: read directly from archive and write atomically
		if (p->IsZip && entry->Status == C4GroupEntry::C4GRES_InGroup && entry->ZipEntryIndex >= 0)
		{
			std::vector<uint8_t> data;
			std::string zip_err;
			if (!p->ZipArchive || !p->ZipArchive->ReadEntry(entry->ZipEntryIndex, data, &zip_err))
			{
				return Error(zip_err.empty() ? "Extract: Cannot read ZIP entry" : zip_err.c_str());
			}
			temp_file_name = target_file_name;
			MakeTempFilename(&temp_file_name);
			if (!temp_file.Create(temp_file_name.c_str(), false, !!entry->Executable))
			{
				return Error("Extract: Cannot create target file");
			}
			if (!data.empty() && !temp_file.Write(data.data(), data.size()))
			{
				temp_file.Close();
				EraseItem(temp_file_name.c_str());
				return Error("Extract: Cannot write target file");
			}
			temp_file.Close();
			if (FileExists(target_file_name.c_str()))
			{
				EraseItem(target_file_name.c_str());
			}
			if (!RenameItem(temp_file_name.c_str(), target_file_name.c_str()))
			{
				EraseItem(temp_file_name.c_str());
				return Error("Extract: Cannot rename temporary file");
			}
			break;
		}

		// Create dummy file to reserve target file name
		dummy.Create(target_file_name.c_str(), false);
		dummy.Write("Dummy",5);
		dummy.Close();

		// Make temp target file name
		temp_file_name = target_file_name;
		MakeTempFilename(&temp_file_name);
		// Create temp target file
		if (!temp_file.Create(temp_file_name.c_str(), !!entry->ChildGroup, !!entry->Executable))
		{
			return Error("Extract: Cannot create target file");
		}
		// Write entry file to temp target file
		if (!AppendEntry2StdFile(entry, temp_file))
		{
			// Failure: close and erase temp target file
			temp_file.Close();
			EraseItem(temp_file_name.c_str());
			// Also erase reservation target file
			EraseItem(target_file_name.c_str());
			// Failure
			return false;
		}
		// Close target file
		temp_file.Close();
		// Make temp file to original file
		if (!EraseItem(target_file_name.c_str()))
		{
			return Error("Extract: Cannot erase temporary file");
		}
		if (!RenameItem(temp_file_name.c_str(), target_file_name.c_str()))
		{
			return Error("Extract: Cannot rename temporary file");
		}
		break;
	case P::ST_Unpacked: // Copy item from folder to target
	{
		std::string path = FormatString("%s%c%s", GetName(),DirectorySeparator, filename);
		if (!CopyItem(path.c_str(), target_file_name.c_str()))
		{
			return Error("ExtractEntry: Cannot copy item");
		}
		break;
	}
	case P::ST_None:
		break;
	}
	return true;
}


bool C4Group::OpenAsChild(C4Group *mother, const char *entry_name, bool is_exclusive, bool do_create)
{

	if (!mother) return Error("OpenAsChild: No mother specified");

	if (SCharCount('*',entry_name))
	{
		return Error("OpenAsChild: No wildcards allowed");
	}

	// Open nested child group check: If entry_name is a reference to
	// a nested group, open the first mother (in specified mode), then open the child
	// in exclusive mode

	if (SCharCount(DirectorySeparator, entry_name))
	{
		std::string mothername(entry_name, SCharPos(DirectorySeparator, entry_name));

		auto mother2 = std::make_unique<C4Group>();
		mother2->SetStdOutput(p->LogToStdOutput);
		if (!mother2->OpenAsChild(mother, mothername.c_str(), is_exclusive))
		{
			return Error("OpenAsChild: Cannot open mother");
		}
		return OpenAsChild(mother2.release(), entry_name + mothername.length() + 1, true);
	}

	// Init
	Init();
	p->FileName = entry_name;
	p->Mother = mother;
	p->ExclusiveChild = is_exclusive;

	// Folder: Simply set status and return
	std::string path = GetFullName();
	if (C4PackCache::HasDirectory(path.c_str()) || DirectoryExists(path.c_str()))
	{
		p->FileName = path;
		p->SourceType = P::ST_Unpacked;
		ResetSearch();
		return true;
	}

	// Unpacked mother containing a ZIP file on disk: open directly with random access
	if (p->Mother->p->SourceType == P::ST_Unpacked && C4ZipArchive::IsZipFile(path.c_str()))
	{
		std::string zip_err;
		auto zip = C4ZipArchive::OpenCached(path.c_str(), &zip_err);
		if (!zip)
		{
			CloseExclusiveMother();
			Clear();
			return Error(zip_err.empty() ? "OpenAsChild: Invalid ZIP file" : zip_err.c_str());
		}
		p->ZipArchive = std::move(zip);
		p->ZipPrefix.clear();
		p->IsZip = true;
		p->SourceType = P::ST_Packed;
		if (!PopulateEntriesFromZip())
		{
			CloseExclusiveMother();
			Clear();
			return false;
		}
		ResetSearch();
		return true;
	}

	// ZIP-backed mother: O(1) prefix child view (no I/O, no decompression)
	if (p->Mother->p->IsZip)
	{
		C4GroupEntry *zentry = p->Mother->GetEntry(GetName());
		if (!zentry)
		{
			if (!do_create)
			{
				CloseExclusiveMother();
				Clear();
				return Error("OpenAsChild: Entry not in mother group");
			}
			p->SourceType = P::ST_Packed;
			p->IsZip = true;
			p->Modified = true;
			return true;
		}
		p->FileName = zentry->FileName;
		if (!zentry->ChildGroup)
		{
			CloseExclusiveMother();
			Clear();
			return Error("OpenAsChild: Is not a child group");
		}
		if (zentry->Status == C4GroupEntry::C4GRES_InGroup && zentry->ZipEntryIndex < 0)
		{
			p->ZipArchive = p->Mother->p->ZipArchive;
			p->ZipPrefix = !zentry->ZipSourcePrefix.empty()
				? zentry->ZipSourcePrefix
				: (p->Mother->p->ZipPrefix + zentry->FileName + "/");
			p->IsZip = true;
			p->SourceType = P::ST_Packed;
			if (!PopulateEntriesFromZip())
			{
				CloseExclusiveMother();
				Clear();
				return false;
			}
			ResetSearch();
			return true;
		}
		if (zentry->Status == C4GroupEntry::C4GRES_InGroup && zentry->ZipEntryIndex >= 0 && p->Mother->p->ZipArchive)
		{
			std::vector<uint8_t> blob;
			std::string zip_err;
			if (!p->Mother->p->ZipArchive->ReadEntry(zentry->ZipEntryIndex, blob, &zip_err))
			{
				CloseExclusiveMother();
				Clear();
				return Error("OpenAsChild: Cannot read nested entry");
			}
			if (C4ZipArchive::IsZipMagic(blob.data(), blob.size()))
			{
				auto nested_zip = C4ZipArchive::OpenFromMemory(std::move(blob), &zip_err);
				if (!nested_zip)
				{
					CloseExclusiveMother();
					Clear();
					return Error(zip_err.empty() ? "OpenAsChild: Invalid nested ZIP" : zip_err.c_str());
				}
				p->ZipArchive = std::move(nested_zip);
				p->ZipPrefix.clear();
				p->IsZip = true;
				p->SourceType = P::ST_Packed;
				if (!PopulateEntriesFromZip())
				{
					CloseExclusiveMother();
					Clear();
					return false;
				}
				ResetSearch();
				return true;
			}
			// Nested gzipped legacy C4Group file stored inside a ZIP archive
			if (IsLegacyC4GroupMagic(blob.data(), blob.size()))
			{
				auto raw = std::make_shared<std::vector<uint8_t>>();
				if (!GunzipC4GroupBlob(blob, *raw) || raw->size() < sizeof(C4GroupHeader))
				{
					CloseExclusiveMother();
					Clear();
					return Error("OpenAsChild: Invalid nested legacy group");
				}
				std::memcpy(&Head, raw->data(), sizeof(C4GroupHeader));
				MemScramble(reinterpret_cast<uint8_t *>(&Head), sizeof(C4GroupHeader));
				if (!SEqual(Head.Id, C4GroupFileID) || Head.Ver1 != C4GroupFileVer1 || Head.Ver2 > C4GroupFileVer2 || Head.Entries < 0)
				{
					CloseExclusiveMother();
					Clear();
					return Error("OpenAsChild: Invalid nested legacy header");
				}
				const size_t file_entries = static_cast<size_t>(Head.Entries);
				const size_t dir_end = sizeof(C4GroupHeader) + file_entries * sizeof(C4GroupEntryCore);
				if (dir_end > raw->size())
				{
					CloseExclusiveMother();
					Clear();
					return Error("OpenAsChild: Truncated nested legacy directory");
				}
				Head.Entries = 0;
				p->EntryOffset = static_cast<int>(dir_end);
				for (size_t cnt = 0; cnt < file_entries; ++cnt)
				{
					C4GroupEntryCore corebuf;
					std::memcpy(&corebuf, raw->data() + sizeof(C4GroupHeader) + cnt * sizeof(C4GroupEntryCore), sizeof(C4GroupEntryCore));
					if (!AddEntry(C4GroupEntry::C4GRES_InGroup,
					              !!corebuf.ChildGroup,
					              corebuf.FileName,
					              corebuf.Size,
					              nullptr,
					              nullptr,
					              false,
					              false,
					              !!corebuf.Executable))
					{
						CloseExclusiveMother();
						Clear();
						return Error("OpenAsChild: Insufficient memory");
					}
				}
				p->LegacyMemBlob = std::move(raw);
				p->SourceType = P::ST_Packed;
				ResetSearch();
				return true;
			}
		}
	}

	// Get original entry name
	C4GroupEntry *centry;
	if ((centry = p->Mother->GetEntry(GetName())))
	{
		p->FileName = centry->FileName;
	}

	// Access entry in mother group
	size_t size;
	if ((!p->Mother->AccessEntry(GetName(), &size, nullptr, true)))
	{
		if (!do_create)
		{
			CloseExclusiveMother();
			Clear();
			return Error("OpenAsChild: Entry not in mother group");
		}
		else
		{
			// Create - will be added to mother in Close()
			p->SourceType = P::ST_Packed;
			p->Modified = true;
			return true;
		}
	}

	// Child Group?
	if (centry && !centry->ChildGroup)
	{
		CloseExclusiveMother();
		Clear();
		return Error("OpenAsChild: Is not a child group");
	}

	// Read first 4 bytes to auto-detect nested ZIP archives inside legacy packed groups
	uint8_t magic[4] = {};
	if (size >= 4 && p->Mother->Read(magic, sizeof(magic)))
	{
		if (C4ZipArchive::IsZipMagic(magic, sizeof(magic)))
		{
			std::vector<uint8_t> blob(size);
			std::memcpy(blob.data(), magic, sizeof(magic));
			if (size > sizeof(magic) && !p->Mother->Read(blob.data() + sizeof(magic), size - sizeof(magic)))
			{
				CloseExclusiveMother();
				Clear();
				return Error("OpenAsChild: Entry reading error");
			}
			std::string zip_err;
			auto nested_zip = C4ZipArchive::OpenFromMemory(std::move(blob), &zip_err);
			if (!nested_zip)
			{
				CloseExclusiveMother();
				Clear();
				return Error(zip_err.empty() ? "OpenAsChild: Invalid nested ZIP" : zip_err.c_str());
			}
			p->ZipArchive = std::move(nested_zip);
			p->ZipPrefix.clear();
			p->IsZip = true;
			p->SourceType = P::ST_Packed;
			if (!PopulateEntriesFromZip())
			{
				CloseExclusiveMother();
				Clear();
				return false;
			}
			ResetSearch();
			return true;
		}
	}
	else
	{
		CloseExclusiveMother();
		Clear();
		return Error("OpenAsChild: Entry reading error");
	}

	// Read remaining legacy C4Group header
	// Do not do size checks for packed subgroups of unpacked groups (there will be no entry),
	//  because that would be the PACKED size which can actually be smaller than sizeof(C4GroupHeader)!
	if (size < sizeof(C4GroupHeader) && centry)
	{
		CloseExclusiveMother();
		Clear();
		return Error("OpenAsChild: Entry too small");
	}
	std::memcpy(&Head, magic, sizeof(magic));
	if (!p->Mother->Read(reinterpret_cast<uint8_t *>(&Head) + sizeof(magic), sizeof(C4GroupHeader) - sizeof(magic)))
	{
		CloseExclusiveMother();
		Clear();
		return Error("OpenAsChild: Entry reading error");
	}
	MemScramble((uint8_t*)&Head, sizeof(C4GroupHeader));
	p->EntryOffset += sizeof(C4GroupHeader);

	// Check Header
	if (!SEqual(Head.Id, C4GroupFileID)
	|| (Head.Ver1 != C4GroupFileVer1)
	|| (Head.Ver2 > C4GroupFileVer2))
	{
		CloseExclusiveMother();
		Clear();
		return Error("OpenAsChild: Invalid Header");
	}

	// Read Entries
	C4GroupEntryCore buffer;
	int file_entries = Head.Entries;
	Head.Entries = 0; // Reset, will be recounted by AddEntry
	for (int cnt = 0; cnt < file_entries; cnt++)
	{
		if (!p->Mother->Read(&buffer, sizeof(C4GroupEntryCore)))
		{
			CloseExclusiveMother();
			Clear();
			return Error("OpenAsChild: Entry reading error");
		}
		p->EntryOffset += sizeof(C4GroupEntryCore);
		if (!AddEntry(C4GroupEntry::C4GRES_InGroup,
				      !!buffer.ChildGroup,
		              buffer.FileName,
					  buffer.Size,
		              nullptr,
					  nullptr,
					  false,
					  false,
		              !!buffer.Executable))
		{
			CloseExclusiveMother();
			Clear();
			return Error("OpenAsChild: Insufficient memory");
		}
	}

	ResetSearch();

	// File
	p->SourceType = P::ST_Packed;

	// save position in mother group
	if (centry)
	{
		p->MotherOffset = centry->Offset;
	}

	return true;
}

bool C4Group::AccessEntry(const char *wildcard,
                          size_t *size,
						  std::string *filename,
                          bool needs_to_be_a_group)
{
#ifdef C4GROUP_DUMP_ACCESS
	LogF("Group access in %s: %s", GetFullName().c_str(), wildcard);
#endif
	std::string fname;
	if (!FindEntry(wildcard,&fname,&p->iCurrFileSize))
	{
		return false;
	}
#ifdef _DEBUG
	szCurrAccessedEntry = fname.c_str();
#endif
	bool okay = SetFilePtr2Entry(fname.c_str(), needs_to_be_a_group);
#ifdef _DEBUG
	// A nested access may already have reset szCurrAccessedEntry to nullptr
	p->sPrevAccessedEntry = szCurrAccessedEntry ? szCurrAccessedEntry : "";
	szCurrAccessedEntry = nullptr;
#endif
	if (!okay)
	{
		return false;
	}
	if (filename)
	{
		*filename = fname;
	}
	if (size)
	{
		*size = p->iCurrFileSize;
	}
	return true;
}

bool C4Group::AccessNextEntry(const char *wildcard,
                              size_t *size,
							  std::string *filename,
                              bool start_at_filename)
{
	// When starting at a file name, the search starts at the passed file name
	std::string entry_name(start_at_filename && filename ? *filename : "");
	if (!FindNextEntry(wildcard, &entry_name, &p->iCurrFileSize, start_at_filename))
	{
		return false;
	}
#ifdef _DEBUG
	szCurrAccessedEntry = entry_name.c_str();
#endif
	bool okay = SetFilePtr2Entry(entry_name.c_str());
#ifdef _DEBUG
	szCurrAccessedEntry = nullptr;
#endif
	if (!okay)
	{
		return false;
	}
	if (filename)
	{
		*filename = entry_name;
	}
	if (size)
	{
		*size = p->iCurrFileSize;
	}
	return true;
}

bool C4Group::SetFilePtr2Entry(const char *entry_name, bool needs_to_be_a_group)
{
	C4GroupEntry *entry = GetEntry(entry_name);
	// Read cached entries directly from memory (except child groups. that is not supported.)
	if (entry && entry->MemoryBuffer && !needs_to_be_a_group)
	{
		p->CachedEntryBuf.reset();
		p->pInMemEntry = entry->MemoryBuffer;
		p->iInMemEntrySize = entry->Size;
		return true;
	}
	else
	{
		p->CachedEntryBuf.reset();
		p->pInMemEntry = nullptr;
		p->iInMemEntrySize = 0;
	}

	// Not cached. Access from disk.
	switch (p->SourceType)
	{

	case P::ST_Packed:
		if ((!entry) || (entry->Status != C4GroupEntry::C4GRES_InGroup))
		{
			return false;
		}
		if (p->IsZip)
		{
			if (!p->ZipArchive || entry->ZipEntryIndex < 0)
			{
				return false;
			}
			static uint8_t kEmptyZipByte = 0;
			// Zero-copy fast path for STORE entries in memory-mapped or in-memory ZIP archives
			size_t view_size = 0;
			if (const uint8_t *view = p->ZipArchive->GetStoredEntryView(entry->ZipEntryIndex, view_size))
			{
				p->CachedEntryBuf.reset();
				p->pInMemEntry = view_size == 0 ? &kEmptyZipByte : const_cast<uint8_t *>(view);
				p->iInMemEntrySize = view_size;
				p->iCurrFileSize = view_size;
				return true;
			}
			auto buf = std::make_shared<std::vector<uint8_t>>();
			std::string zip_err;
			if (!p->ZipArchive->ReadEntry(entry->ZipEntryIndex, *buf, &zip_err, /*verify_stored_crc=*/false))
			{
				return false;
			}
			p->CachedEntryBuf = std::move(buf);
			p->pInMemEntry = p->CachedEntryBuf->empty() ? &kEmptyZipByte : const_cast<uint8_t *>(p->CachedEntryBuf->data());
			p->iInMemEntrySize = p->CachedEntryBuf->size();
			p->iCurrFileSize = p->iInMemEntrySize;
			return true;
		}
		if (p->LegacyMemBlob)
		{
			const size_t start = static_cast<size_t>(p->EntryOffset) + static_cast<size_t>(entry->Offset);
			const size_t len = static_cast<size_t>(entry->Size);
			if (start > p->LegacyMemBlob->size() || len > p->LegacyMemBlob->size() - start)
			{
				return false;
			}
			static uint8_t kEmptyLegacyByte = 0;
			p->CachedEntryBuf = p->LegacyMemBlob;
			p->pInMemEntry = len == 0 ? &kEmptyLegacyByte : const_cast<uint8_t *>(p->LegacyMemBlob->data() + start);
			p->iInMemEntrySize = len;
			p->iCurrFileSize = len;
			return true;
		}
		return SetFilePtr(entry->Offset);

	case P::ST_Unpacked:
	{
		p->StdFile.Close();
		p->StdFile.Name.clear();
		std::string path(GetName());
		AppendBackslash(path);
		path += entry_name;
		if (!needs_to_be_a_group)
		{
			if (auto cached = C4PackCache::TryGetFile(path.c_str()))
			{
				if (cached->size() == p->iCurrFileSize)
				{
					static uint8_t kEmptyCachedByte = 0;
					p->CachedEntryBuf = std::move(cached);
					p->pInMemEntry = p->CachedEntryBuf->empty() ? &kEmptyCachedByte : const_cast<uint8_t *>(p->CachedEntryBuf->data());
					p->iInMemEntrySize = p->CachedEntryBuf->size();
					return true;
				}
			}
		}
		return p->StdFile.Open(path.c_str(), needs_to_be_a_group);
	}

	default: break; // InGrp & Deleted ignored
	}
	return false;
}

bool C4Group::FindEntry(const char *wildcard, std::string *filename, size_t *size)
{
	ResetSearch();
	return FindNextEntry(wildcard, filename, size);
}

bool C4Group::FindNextEntry(const char *wildcard,
                            std::string *filename,
                            size_t *size,
                            bool start_at_filename)
{
	if (!wildcard)
	{
		return false;
	}

	// Reset search to specified position
	if (start_at_filename)
	{
		if (filename && !filename->empty())
		{
			FindEntry(filename->c_str());
		}
		else
		{
			ResetSearch();
		}
	}

	C4GroupEntry *entry;
	if (!(entry = SearchNextEntry(wildcard)))
	{
		return false;
	}
	if (filename)
	{
		*filename = entry->FileName;
	}
	if (size)
	{
		*size = entry->Size;
	}
	return true;
}

bool C4Group::Add(const char *entry_name, void *buffer, int size, bool add_as_child, bool hold_buffer, bool is_executable)
{
	return AddEntry(C4GroupEntry::C4GRES_InMemory,
	                add_as_child,
	                entry_name,
	                size,
	                entry_name,
	                (uint8_t*) buffer,
	                false,
	                hold_buffer,
	                is_executable);
}

bool C4Group::Add(const char *entry_name, StdBuf &buffer, bool add_as_child, bool hold_buffer, bool is_executable)
{
	bool success = AddEntry(C4GroupEntry::C4GRES_InMemory,
	                        add_as_child,
	                        entry_name,
	                        buffer.getSize(),
	                        entry_name,
	                        (uint8_t*) buffer.getMData(),
	                        false,
	                        hold_buffer,
	                        is_executable,
	                        true);
	// Pointer is now owned and released by C4Group!
	// (AddEntry also releases a held buffer when it fails)
	if (hold_buffer)
	{
		buffer.GrabPointer();
	}
	return success;
}

bool C4Group::Add(const char *entry_name, std::string_view text, bool add_as_child, bool hold_buffer, bool is_executable)
{
	// The group takes ownership of a copy
	StdBuf buffer;
	buffer.Copy(text.data(), text.size());
	return Add(entry_name, buffer, add_as_child, true, is_executable);
}

const char* C4Group::GetName() const
{
	return p->FileName.c_str();
}

int C4Group::EntryCount(const char *wildcard)
{
	// All files if no wildcard
	if (!wildcard)
	{
		wildcard = "*";
	}
	// Match wildcard
	ResetSearch();

	int filecount = 0;
	C4GroupEntry *entry;
	while ((entry = SearchNextEntry(wildcard)))
	{
		filecount++;
	}
	return filecount;
}

size_t C4Group::EntrySize(const char *wildcard)
{
	// All files if no wildcard
	if (!wildcard)
	{
		wildcard = "*";
	}
	// Match wildcard
	ResetSearch();

	int filesize = 0;
	C4GroupEntry *entry;
	while ((entry = SearchNextEntry(wildcard)))
	{
		filesize += entry->Size;
	}
	return filesize;
}

size_t C4Group::AccessedEntrySize() const { return p->iCurrFileSize; }

unsigned int C4Group::EntryCRC32(const char *wildcard)
{
	if (!wildcard)
	{
		wildcard = "*";
	}
	ResetSearch();

	// iterate thorugh child
	unsigned int CRC = 0;
	C4GroupEntry *entry;
	while ((entry = SearchNextEntry(wildcard)))
	{
		CRC ^= CalcCRC32(entry);
	}
	// return
	return CRC;
}

bool C4Group::IsOpen() const { return p->SourceType != P::ST_None; }

bool C4Group::LoadEntry(const char *entry_name, StdBuf * buffer)
{
	size_t size;
	// Access entry, allocate buffer, read data
	if (!AccessEntry(entry_name, &size))
	{
		return Error("LoadEntry: Not found");
	}
	// Allocate memory
	buffer->New(size);
	// Load data
	if (!Read(buffer->getMData(), size))
	{
		buffer->Clear();
		return Error("LoadEntry: Reading error");
	}
	// ok
	return true;
}

std::optional<std::string> C4Group::LoadEntryString(const char *entry_name, bool allow_empty)
{
	size_t size;
	// Access entry, allocate buffer, read data
	if (!AccessEntry(entry_name, &size))
	{
		Error("LoadEntry: Not found");
		return std::nullopt;
	}
	// other parts crash when they get a zero length buffer, so fail here
	// unless the caller can handle an empty string
	if (!size)
	{
		if (allow_empty) return std::string();
		return std::nullopt;
	}
	// Load data
	std::string buffer(size, '\0');
	if (!Read(&buffer[0], size))
	{
		Error("LoadEntry: Reading error");
		return std::nullopt;
	}
	return buffer;
}

int SortRank(const char *element, const char *sort_list)
{
	for (int cnt = 0; std::optional<std::string> segment = C4Group_GetSegment(sort_list, cnt, '|'); cnt++)
	{
		if (WildcardMatch(segment->c_str(), element))
		{
			return (SCharCount('|',sort_list) + 1) - cnt;
		}
	}

	return 0;
}

bool C4Group::Sort(const char *list)
{
	// ZIP archives are canonically sorted on write; avoid marking unmodified ZIPs dirty.
	if (p->IsZip)
	{
		return true;
	}

	bool bubble;
	C4GroupEntry *current;
	C4GroupEntry *prev;
	C4GroupEntry *next;
	C4GroupEntry *nextnext;

	if (!list || !list[0])
	{
		return false;
	}

	if (p->LogToStdOutput)
	{
		printf("Sorting...\n");
	}

	do
	{
		bubble = false;

		for (prev = nullptr, current = p->FirstEntry; current; prev = current, current = next)
		{
			if ((next = current->Next))
			{
				// primary sort by file list
				int rank_a = SortRank(current->FileName, list);
				int rank_b = SortRank(next->FileName, list);
				if (rank_a > rank_b)
				{
					continue;
				}
				// secondary sort by filename
				if (rank_a == rank_b)
				{
					if (stricmp(current->FileName, next->FileName) <= 0)
					{
						continue;
					}
				}
				// wrong order: Swap!
				nextnext = next->Next;
				if (prev)
				{
					prev->Next = next;
				}
				else
				{
					p->FirstEntry = next;
				}
				next->Next = current;
				current->Next = nextnext;
				next = nextnext;

				bubble = true;
				p->Modified = true;
			}
		}

	}
	while (bubble);

	return true;
}

C4Group* C4Group::GetMother()
{
	return p->Mother;
}

bool C4Group::IsPacked() const { return p->SourceType == P::ST_Packed; }

bool C4Group::IsZip() const { return p->IsZip; }

bool C4Group::HasPackedMother() const
{
	if (!p->Mother)
	{
		return false;
	}
	return p->Mother->IsPacked();
}

bool C4Group::SetNoSort(bool no_sorting) { p->NoSort = no_sorting; return true; }

bool C4Group::CloseExclusiveMother()
{
	if (p->Mother && p->ExclusiveChild)
	{
		p->Mother->Close();
		delete p->Mother;
		p->Mother = nullptr;
		return true;
	}
	return false;
}

bool C4Group::SortByList(const char **list, const char *filename)
{
	// No sort list specified
	if (!list)
	{
		return false;
	}
	// No group name specified, use own
	if (!filename)
	{
		filename = GetName();
	}
	filename = GetFilename(filename);
	// Find matching filename entry in sort list
	const char **list_entry;
	for (list_entry = list; *list_entry; list_entry += 2)
	{
		if (WildcardMatch( *list_entry, filename ))
		{
			break;
		}
	}
	// Sort by sort list entry
	if (*list_entry && *(list_entry + 1))
	{
		Sort(*(list_entry + 1));
	}
	// Success
	return true;
}

bool C4Group::EnsureChildFilePtr(C4Group *child)
{

	// group file
	if (p->SourceType == P::ST_Packed)
	{
		// check if FilePtr has to be moved
		if (p->FilePtr != child->p->MotherOffset + child->p->EntryOffset +  child->p->FilePtr)
		{
			// move it to the position the child thinks it is
			if (!SetFilePtr(child->p->MotherOffset + child->p->EntryOffset +  child->p->FilePtr))
			{
				return false;
			}
		}
		// ok
		return true;
	}

	// Open standard file is not the child file     ...or StdFile ptr does not match child->FilePtr
	std::string child_path = FormatString("%s%c%s", GetName(), DirectorySeparator, GetFilename(child->GetName()));
	if (p->pInMemEntry || !p->StdFile.IsOpen() || !ItemIdentical(p->StdFile.Name.c_str(), child_path.c_str()))
	{
		// Reopen correct child stdfile
		if (!SetFilePtr2Entry(GetFilename(child->GetName()), true))
		{
			return false;
		}
		// Advance to child's old file ptr
		if (!AdvanceFilePtr( child->p->EntryOffset + child->p->FilePtr))
		{
			return false;
		}
	}

	// Looks okay
	return true;

}

std::string C4Group::GetFullName() const
{
	std::string name;
	for (const C4Group *pGroup = this; pGroup; pGroup = pGroup->p->Mother)
	{
		if (!name.empty())
		{
			name.insert(0, 1, DirectorySeparator);
		}
		// Avoid double slash
		if (pGroup == this || pGroup->p->FileName.length() > 1 || pGroup->p->FileName[0] != '/')
		{
			name.insert(0, pGroup->GetName());
		}
		if (pGroup->p->SourceType == P::ST_Unpacked)
		{
			break; // Folder is assumed to have full path
		}
	}
	return name;
}

uint32_t C4Group::CalcCRC32(C4GroupEntry *entry)
{
	uint32_t CRC;
	// child group?
	if (entry->ChildGroup || (entry->Status == C4GroupEntry::C4GRES_OnDisk && (DirectoryExists(entry->DiskPath.c_str()) || C4Group_IsGroup(entry->DiskPath.c_str()))))
	{
		// open
		C4Group Child;
		switch (entry->Status)
		{
		case C4GroupEntry::C4GRES_InGroup:
			if (!Child.OpenAsChild(this, entry->FileName))
			{
				return 0;
			}
			break;
		case C4GroupEntry::C4GRES_OnDisk:
			if (!Child.Open(entry->DiskPath.c_str()))
			{
				return 0;
			}
			break;
		default:
			return 0;
		}
		// get checksum
		CRC = Child.EntryCRC32();
	}
	else if (!entry->Size)
	{
		CRC = 0;
	}
	else
	{
		// Fast path for ZIP-backed file entries: combine stored Central Directory CRC32 with filename
		if (p->IsZip && entry->Status == C4GroupEntry::C4GRES_InGroup && entry->ZipEntryIndex >= 0 && p->ZipArchive)
		{
			const auto &entries = p->ZipArchive->Entries();
			if (static_cast<size_t>(entry->ZipEntryIndex) < entries.size())
			{
				uint32_t data_crc = entries[static_cast<size_t>(entry->ZipEntryIndex)].crc32;
				return static_cast<uint32_t>(crc32(data_crc, reinterpret_cast<uint8_t *>(entry->FileName), SLen(entry->FileName)));
			}
		}
		uint8_t *data = nullptr;
		std::unique_ptr<uint8_t[]> owned_data;
		CStdFile file;
		// get data
		switch (entry->Status)
		{
		case C4GroupEntry::C4GRES_InGroup:
			// create buffer
			owned_data = std::make_unique<uint8_t[]>(entry->Size);
			data = owned_data.get();
			// go to entry
			if (!SetFilePtr2Entry(entry->FileName))
			{
				return false;
			}
			// read
			if (!Read(data, entry->Size))
			{
				return false;
			}
			break;
		case C4GroupEntry::C4GRES_OnDisk:
			// create buffer
			owned_data = std::make_unique<uint8_t[]>(entry->Size);
			data = owned_data.get();
			// open
			if (!file.Open(entry->DiskPath.c_str()))
			{
				return false;
			}
			// read
			if (!file.Read(data, entry->Size))
			{
				return false;
			}
			break;
		case C4GroupEntry::C4GRES_InMemory:
			// set
			data = entry->MemoryBuffer;
			break;
		default:
			return false;
		}
		if (!data)
		{
			return false;
		}
		// calc crc
		CRC = crc32(0, data, entry->Size);
		// add file name
		CRC = crc32(CRC, reinterpret_cast<uint8_t *>(entry->FileName), SLen(entry->FileName));
	}
	// ok
	return CRC;
}

bool C4Group::OpenChild(const char* entry_name)
{
	// hack: The seach-handle would be closed twice otherwise
	p->FolderSearch.Reset();
	// Create a memory copy of ourselves
	C4Group *ourselves = new C4Group;
	*ourselves->p = *p;

	// Open a child from the memory copy
	C4Group child;
	if (!child.OpenAsChild(ourselves, entry_name, false))
	{
		// Silently delete our memory copy
		ourselves->p.reset();
		delete ourselves;
		return false;
	}

	// hack: The seach-handle would be closed twice otherwise
	p->FolderSearch.Reset();
	child.p->FolderSearch.Reset();

	// We now become our own child
	*p = *child.p;

	// Make ourselves exclusive (until we hit our memory copy mother)
	for (C4Group *group = this; group != ourselves; group = group->p->Mother)
	{
		group->p->ExclusiveChild = true;
	}

	// Reset the temporary child variable so it doesn't delete anything
	child.p.reset();

	// Yeehaw
	return true;
}

bool C4Group::OpenMother()
{
	// This only works if we are an exclusive child
	if (!p->Mother || !p->ExclusiveChild)
	{
		return false;
	}

	// Store a pointer to our mother
	C4Group *mother = p->Mother;

	// Clear ourselves without deleting our mother
	p->ExclusiveChild = false;
	Clear();

	// hack: The seach-handle would be closed twice otherwise
	mother->p->FolderSearch.Reset();
	p->FolderSearch.Reset();
	// We now become our own mother (whoa!)
	*this = std::move(*mother);

	// Now silently delete our former mother
	delete mother;

	// Yeehaw
	return true;
}

int C4Group::PreCacheEntries(const char *search_pattern, bool cache_previous)
{
	assert(search_pattern);
	// Pre-caching only exists to avoid gzip rewinds on legacy packed archives;
	// unpacked directories and ZIP archives already have O(1) random file access.
	if (p->SourceType != P::ST_Packed || p->IsZip)
	{
		return 0;
	}
	int result = 0;
	// pre-load entries to memory. return number of loaded entries.
	for (C4GroupEntry * entry = p->FirstEntry; entry; entry = entry->Next)
	{
		// is this to be cached?
		if (!WildcardListMatch(search_pattern, entry->FileName))
		{
			continue;
		}
		// if desired, cache all entries up to that one to allow rewind in unpacked memory
		// (only makes sense for groups)
		if (cache_previous && p->SourceType == P::ST_Packed)
		{
			for (C4GroupEntry * e_pre = p->FirstEntry; e_pre != entry; e_pre = e_pre->Next)
			{
				if (e_pre->Offset >= p->FilePtr)
				{
					PreCacheEntry(e_pre);
				}
			}
		}
		// cache the given entry
		PreCacheEntry(entry);
	}
	return result;
}

const C4GroupHeader &C4Group::GetHeader() const { return Head; }

const C4GroupEntry *C4Group::GetFirstEntry() const { return p->FirstEntry; }

void C4Group::PreCacheEntry(C4GroupEntry * entry)
{
	// skip some stuff that can not be cached or has already been cached
	if (entry->ChildGroup || entry->MemoryBuffer || !entry->Size)
	{
		return;
	}
	// now load it!
	StdBuf buffer;
	if (!this->LoadEntry(entry->FileName, &buffer))
	{
		return;
	}
	entry->HoldBuffer = true;
	entry->BufferIsStdbuf = true;
	entry->Size = buffer.getSize(); // update size in case group changed on disk between calls
	entry->MemoryBuffer = static_cast<uint8_t *>(buffer.GrabPointer());
}
