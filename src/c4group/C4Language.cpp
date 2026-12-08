/*
 * OpenClonk, http://www.openclonk.org
 *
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

/*
   Language module
   - handles external language packs
   - provides info on selectable languages by scanning string tables
   - loads and sets a language string table (ResStrTable) based on a specified language sequence

*/

#include "C4Include.h"
#include "config/C4Config.h"
#include "game/C4Game.h"
#include "config/C4Reloc.h"
#include "c4group/C4Language.h"

#include "game/C4Application.h"
#include "c4group/C4Components.h"

static bool GetRelativePath(const char *strPath, const char *strRelativeTo, std::string &strBuffer)
{
	// Specified path is relative to base path
	// Copy relative section
	const char *szCpy;
	strBuffer = (szCpy = GetRelativePathS(strPath, strRelativeTo));
	// return whether it was made relative
	return szCpy != strPath;
}

C4Language::C4Language() = default;

C4Language::~C4Language()
{
	Clear();
}

bool C4Language::Init(const C4Reloc &reloc)
{
	// Clear (to allow clean re-init)
	Clear();

	// Make sure Language.ocg is unpacked (TODO: This won't work properly if Language.ocg is in system data path)
	// Assume for now that Language.ocg is either at a writable location or unpacked already.
	// TODO: Use all Language.c4gs that we find, and merge them.
	// TODO: Use gettext instead?
	std::string langPath;
	C4Reloc::iterator iter;
	for(iter = reloc.begin(); iter != reloc.end(); ++iter)
	{
		langPath = iter->strBuf + DirSep + C4CFN_Languages;
		if(ItemExists(langPath.c_str()))
		{
			if(DirectoryExists(langPath.c_str()))
				break;
			if(C4Group_UnpackDirectory(langPath.c_str()))
				break;
		}
	}

	// Break if no language.ocg found
	if(iter != reloc.end())
	{
		// Look for available language packs in Language.ocg
		C4Group *pPack;
		std::string strEntry;
		if (PackDirectory.Open(langPath.c_str()))
		{
			while (PackDirectory.FindNextEntry("*.ocg", &strEntry))
			{
				std::string strPackFilename = FormatString("%s" DirSep "%s", C4CFN_Languages, strEntry.c_str());
				auto pNewPack = std::make_unique<C4Group>();
				if (pNewPack->Open(strPackFilename.c_str()))
				{
					Packs.RegisterGroup(*pNewPack.release(), true, C4GSCnt_Language, false);
				}
			}
		}

		// Now create a pack group for each language pack (these pack groups are child groups
		// that browse along each pack to access requested data)
		for (int iPack = 0; (pPack = Packs.GetGroup(iPack)); iPack++)
			PackGroups.RegisterGroup(*(new C4Group), true, C4GSPrio_Base, C4GSCnt_Language);
	}

	// Load language infos by scanning string tables (the engine doesn't really need this at the moment)
	InitInfos(reloc);

	// Done
	return true;
}

void C4Language::Clear()
{
	// Clear pack groups
	PackGroups.Clear();
	// Clear packs
	Packs.Clear();
	// Close pack directory
	PackDirectory.Close();
	// Clear infos
	while (Infos)
		Infos = std::move(Infos->Next);
}

int C4Language::GetPackCount()
{
	return Packs.GetGroupCount();
}

int C4Language::GetInfoCount()
{
	int iCount = 0;
	for (C4LanguageInfo *pInfo = Infos.get(); pInfo; pInfo = pInfo->Next.get())
		iCount++;
	return iCount;
}

// Returns a set of groups at the specified relative path within all open language packs.

C4GroupSet C4Language::GetPackGroups(C4Group & hGroup)
{
	// Build a group set containing the provided group and
	// alternative groups for cross-loading from a language pack
	std::string strRelativePath;
	std::string strTargetLocation;
	std::string strPackPath;
	std::string strPackGroupLocation;
	std::string strAdvance;

	// Store wanted target location
	strRelativePath = C4Config::Active().AtRelativePath(hGroup.GetFullName().c_str());
	strTargetLocation = strRelativePath;

	// Adjust location by scenario origin
	if (!C4Game::Active().C4S.Head.Origin.empty() && SEqualNoCase(GetExtension(C4Game::Active().C4S.Head.Origin.c_str()), "ocs"))
	{
		const char *szScenarioRelativePath = GetRelativePathS(strRelativePath.c_str(), C4Config::Active().AtRelativePath(C4Game::Active().ScenarioFilename.c_str()));
		if (szScenarioRelativePath != strRelativePath.c_str())
		{
			// this is a path within the scenario! Change to origin.
			strTargetLocation = C4Game::Active().C4S.Head.Origin;
			if (*szScenarioRelativePath)
			{
				strTargetLocation += DirectorySeparator;
				strTargetLocation += szScenarioRelativePath;
			}
		}
	}

	// Process all language packs (and their respective pack groups)
	C4Group *pPack, *pPackGroup;
	for (int iPack = 0; (pPack = Packs.GetGroup(iPack)) && (pPackGroup = PackGroups.GetGroup(iPack)); iPack++)
	{
		// Get current pack group position within pack
		strPackPath = pPack->GetFullName().c_str();
		GetRelativePath(pPackGroup->GetFullName().c_str(), strPackPath.c_str(), strPackGroupLocation);

		// Pack group is at correct position within pack: continue with next pack
		if (SEqualNoCase(strPackGroupLocation.c_str(), strTargetLocation.c_str()))
			continue;

		// Try to backtrack until we can reach the target location as a relative child
		while ( !strPackGroupLocation.empty()
		        && !GetRelativePath(strTargetLocation.c_str(), strPackGroupLocation.c_str(), strAdvance)
		        && pPackGroup->OpenMother() )
		{
			// Update pack group location
			GetRelativePath(pPackGroup->GetFullName().c_str(), strPackPath.c_str(), strPackGroupLocation);
		}

		// We can reach the target location as a relative child
		if (!strPackGroupLocation.empty() && GetRelativePath(strTargetLocation.c_str(), strPackGroupLocation.c_str(), strAdvance))
		{
			// Advance pack group to relative child
			pPackGroup->OpenChild(strAdvance.c_str());
		}

		// Cannot reach by advancing: need to close and reopen (rewinding group file)
		else
		{
			// Close pack group (if it is open at all)
			pPackGroup->Close();
			// Reopen pack group to relative position in language pack if possible
			pPackGroup->OpenAsChild(pPack, strTargetLocation.c_str());
		}

	}

	// Store new target location
	PackGroupLocation = strTargetLocation;

	C4GroupSet r;
	// Provided group gets highest priority
	r.RegisterGroup(hGroup, false, 1000, C4GSCnt_Component);
	// register currently open pack groups
	r.RegisterGroups(PackGroups, C4GSCnt_Language);
	return r;
}

bool C4Language::LoadComponentHost(C4ComponentHost *host, C4Group &hGroup, const char *szFilename, const char *szLanguage)
{
	assert(host);
	if (!host) return false;
	C4GroupSet hGroups = GetPackGroups(hGroup);
	return host->Load(hGroups, szFilename, szLanguage);
}

void C4Language::InitInfos(const C4Reloc &reloc)
{
	C4Group hGroup;
	// First, look in System.ocg
	if (reloc.Open(hGroup, C4CFN_System))
	{
		LoadInfos(hGroup);
		hGroup.Close();
	}
	// Now look through the registered packs
	C4Group *pPack;
	for (int iPack = 0; (pPack = Packs.GetGroup(iPack)); iPack++)
		// Does it contain a System.ocg child group?
		if (hGroup.OpenAsChild(pPack, C4CFN_System))
		{
			LoadInfos(hGroup);
			hGroup.Close();
		}
}

namespace
{
	std::string GetResStr(const char *id, const char *stringtbl)
	{
		// The C++11 standard does not specify whether $ and ^ match
		// the beginning or end of a line, respectively, and it seems
		// like in some implementations they only match the beginning
		// or end of the whole string. See also #1127.
		static std::regex line_pattern("(?:\n|^)([^=]+)=(.*?)\r?(?=\n|$)", static_cast<std::regex::flag_type>(std::regex_constants::optimize | std::regex_constants::ECMAScript));

		assert(stringtbl);
		if (!stringtbl)
		{
			return std::string();
		}

		// Get beginning and end iterators of stringtbl
		const char *begin = stringtbl;
		const char *end = begin + std::char_traits<char>::length(begin);

		for (auto it = std::cregex_iterator(begin, end, line_pattern); it != std::cregex_iterator(); ++it)
		{
			assert(it->size() == 3);
			if (it->size() != 3)
				continue;

			std::string key = (*it)[1];
			if (key != id)
				continue;

			std::string val = (*it)[2];
			return val;
		}

		// If we get here, there was no such string in the string table
		// return the input string so there's at least *something*
		return id;
	}
}

void C4Language::LoadInfos(C4Group &hGroup)
{
	std::string strEntry;
	StdBuf strTable;
	// Look for language string tables
	hGroup.ResetSearch();
	while (hGroup.FindNextEntry(C4CFN_Language, &strEntry))
	{
		// Language code: the last two characters of the file name without extension
		std::string_view strFilenameOnly = GetFilenameOnly(strEntry.c_str());
		std::string strCode(strFilenameOnly.substr(strFilenameOnly.size() >= 2 ? strFilenameOnly.size() - 2 : 0));
		// For now, we will only load info on the first string table found for a given
		// language code as there is currently no handling for selecting different string tables
		// of the same code - the system always loads the first string table found for a given code
		if (!FindInfo(strCode.c_str()))
			// Load language string table
			if (hGroup.LoadEntry(strEntry.c_str(), &strTable))
			{
				// The table may be empty, so don't use LoadEntryString
				std::string table(static_cast<const char *>(strTable.getData()), strTable.getSize());
				// New language info
				auto pInfo = std::make_unique<C4LanguageInfo>();
				// Get language code by entry name
				pInfo->Code = strCode;
				ToUpperCase(pInfo->Code);
				// Get language name, info, fallback from table
				pInfo->Name = GetResStr("IDS_LANG_NAME", table.c_str());
				pInfo->Info = GetResStr("IDS_LANG_INFO", table.c_str());
				pInfo->Fallback = GetResStr("IDS_LANG_FALLBACK", table.c_str());
				// Safety: pipe character is not allowed in any language info string
				ReplaceChar(pInfo->Name, '|', ' ');
				ReplaceChar(pInfo->Info, '|', ' ');
				ReplaceChar(pInfo->Fallback, '|', ' ');
				// Add info to list
				pInfo->Next = std::move(Infos);
				Infos = std::move(pInfo);
			}
	}
}

C4LanguageInfo* C4Language::GetInfo(int iIndex)
{
	for (C4LanguageInfo *pInfo = Infos.get(); pInfo; pInfo = pInfo->Next.get())
		if (iIndex <= 0)
			return pInfo;
		else
			iIndex--;
	return nullptr;
}

C4LanguageInfo* C4Language::FindInfo(const char *strCode)
{
	for (C4LanguageInfo *pInfo = Infos.get(); pInfo; pInfo = pInfo->Next.get())
		if (EqualsNoCase(std::string_view(pInfo->Code).substr(0, 2), std::string_view(strCode).substr(0, 2)))
			return pInfo;
	return nullptr;
}

bool C4Language::LoadLanguage(const char *strLanguages)
{
	// Clear old string table
	ClearLanguage();
	// Try to load string table according to language sequence
	for (int i = 0; std::optional<std::string_view> strSegment = GetSection(strLanguages ? strLanguages : "", i, ','); i++)
	{
		std::string_view strLanguageCode = *strSegment;
		while (!strLanguageCode.empty() && IsWhiteSpace(strLanguageCode.front())) strLanguageCode.remove_prefix(1);
		if (InitStringTable(std::string(strLanguageCode.substr(0, 2)).c_str()))
			return true;
	}
	// No matching string table found: hardcoded fallback to US
	if (InitStringTable("US"))
		return true;
	// No string table present: this is really bad
	Log("Error loading language string table.");
	return false;
}

bool C4Language::InitStringTable(const char *strCode)
{
	C4Group hGroup;
	// First, look in System.ocg
	if (LoadStringTable(C4Application::Instance().SystemGroup, strCode))
		return true;
	// Now look through the registered packs
	C4Group *pPack;
	for (int iPack = 0; (pPack = Packs.GetGroup(iPack)); iPack++)
		// Does it contain a System.ocg child group?
		if (hGroup.OpenAsChild(pPack, C4CFN_System))
		{
			if (LoadStringTable(hGroup, strCode))
				{ hGroup.Close(); return true; }
			hGroup.Close();
		}
	// No matching string table found
	return false;
}

bool C4Language::LoadStringTable(C4Group &hGroup, const char *strCode)
{
	// Compose entry name
	std::string strEntry = FormatString("Language%s.txt", strCode); // ...should use C4CFN_Language here
	// Load string table
	if (!C4LangStringTable::GetSystemStringTable().Load(hGroup, strEntry.c_str()))
		return false;
	// Success
	return true;
}

void C4Language::ClearLanguage()
{
	// Clear resource string table
	C4LangStringTable::GetSystemStringTable().Clear();
}

// Closes any open language pack that has the specified path.

bool C4Language::CloseGroup(const char *strPath)
{
	// Check all open language packs
	C4Group *pPack;
	for (int iPack = 0; (pPack = Packs.GetGroup(iPack)); iPack++)
		if (ItemIdentical(strPath, pPack->GetFullName().c_str()))
		{
			Packs.UnregisterGroup(iPack);
			return true;
		}
	// No pack of that path
	return false;
}
