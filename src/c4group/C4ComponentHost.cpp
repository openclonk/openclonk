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

/* Holds a single text file component from a group */

#include "C4Include.h"
#include "c4group/C4Group.h"
#include "c4group/C4GroupSet.h"
#include "config/C4Config.h"
#include "c4group/C4ComponentHost.h"

bool C4ComponentHost::Load(C4Group &hGroup,
                           const char *fname,
                           const char *szLanguage)
{
	// Clear any old stuff
	Clear();
	// Store filename
	if (fname)
		Filename = fname;
	// Load component - try all segmented filenames
	for (int iFilename = 0; std::optional<std::string> strEntry = C4Group_GetSegment(Filename.c_str(), iFilename, '|'); iFilename++)
	{
		// Try to insert all language codes provided into the filename
		for (int iLang = 0; std::optional<std::string_view> Code = GetSection(szLanguage ? szLanguage : "", iLang, ','); iLang++)
		{
			// Insert language code
			std::string strEntryWithLanguage = FormatString(strEntry->c_str(), std::string(Code->substr(0, 2)).c_str());
			if (std::optional<std::string> loaded = hGroup.LoadEntryString(strEntryWithLanguage))
			{
				Data = std::move(*loaded);
				FinishLoad(strEntryWithLanguage, hGroup);
				// Got it
				return true;
			}
			// Couldn't insert language code anyway - no point in trying other languages
			if (strEntry->find("%s") == std::string::npos) break;
		}
	}
	// Truncate any additional segments from stored filename
	Filename = std::string(TextUntil(Filename, '|'));
	CopyFilePathFromGroup(hGroup);
	// Not loaded
	return false;
}

bool C4ComponentHost::Load(C4GroupSet &hGroupSet,
                           const char *fname,
                           const char *szLanguage)
{
	// Clear any old stuff
	Clear();
	// Store filename
	if (fname)
		Filename = fname;
	// Load component - try all segmented filenames
	for (int iFilename = 0; std::optional<std::string> strEntry = C4Group_GetSegment(Filename.c_str(), iFilename, '|'); iFilename++)
	{
		// Try to insert all language codes provided into the filename
		for (int iLang = 0; std::optional<std::string_view> Code = GetSection(szLanguage ? szLanguage : "", iLang, ','); iLang++)
		{
			// Insert language code
			std::string strEntryWithLanguage = FormatString(strEntry->c_str(), std::string(Code->substr(0, 2)).c_str());
			if (std::optional<std::string> loaded = hGroupSet.LoadEntryString(strEntryWithLanguage))
			{
				Data = std::move(*loaded);
				C4Group *pGroup = hGroupSet.FindEntry(strEntryWithLanguage.c_str());
				FinishLoad(strEntryWithLanguage, *pGroup);
				// Got it
				return true;
			}
			// Couldn't insert language code anyway - no point in trying other languages
			if (strEntry->find("%s") == std::string::npos) break;
		}
	}
	// Truncate any additional segments from stored filename
	Filename = std::string(TextUntil(Filename, '|'));
	// for error message purposes, the first group failed to provide the desired file
	CopyFilePathFromGroup(*hGroupSet.GetGroup(0));
	// Not loaded
	return false;
}

void C4ComponentHost::FinishLoad(const std::string & name, C4Group &hGroup)
{
	// Store actual filename
	hGroup.FindEntry(name.c_str(), &Filename);
	CopyFilePathFromGroup(hGroup);

	if (EnsureUnicode(Data))
	{
		LogF("WARNING: File is not encoded as UTF-8 (%s)", FilePath.c_str());
	}
	// Skip those stupid "zero width no-break spaces" (also known as Byte Order Marks)
	if (StartsWith(Data, "\xEF\xBB\xBF"))
	{
		Data.erase(0, 3);
	}
	// Notify
	OnLoad();
}

// Construct full path
void C4ComponentHost::CopyFilePathFromGroup(const C4Group &hGroup)
{
	FilePath = C4Config::HasActive() ? C4Config::Active().AtRelativePath(hGroup.GetFullName().c_str()) : hGroup.GetFullName();
	AppendBackslash(FilePath);
	FilePath += Filename;
}

std::optional<std::string> C4ComponentHost::GetLanguageString(const char *szLanguage) const
{
	// No good parameters
	if (!szLanguage || Data.empty()) return std::nullopt;
	// Search for two-letter language identifier in text body, i.e. "DE:"
	for (int clseg=0; std::optional<std::string_view> Code = GetSection(szLanguage, clseg, ','); clseg++)
	{
		std::string LangIndex = std::string(Code->substr(0, 2)) + ":";
		size_t iStartPos = Data.find(LangIndex);
		if (iStartPos != std::string::npos)
		{
			// Return the according string
			iStartPos += LangIndex.size();
			size_t iEndPos = Data.find('\r', iStartPos);
			if (iEndPos == std::string::npos) iEndPos = Data.find('\n', iStartPos);
			if (iEndPos == std::string::npos) iEndPos = Data.size();
			return Data.substr(iStartPos, iEndPos - iStartPos);
		}
	}
	// Language string not found
	return std::nullopt;
}
