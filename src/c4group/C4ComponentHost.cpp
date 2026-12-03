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
		char strCode[3] = "";
		for (int iLang = 0; SCopySegment(szLanguage ? szLanguage : "", iLang, strCode, ',', 2); iLang++)
		{
			// Insert language code
			std::string strEntryWithLanguage = FormatString(strEntry->c_str(), strCode);
			if (std::optional<std::string> loaded = hGroup.LoadEntryString(strEntryWithLanguage))
			{
				Data = std::move(*loaded);
				FinishLoad(strEntryWithLanguage, hGroup);
				// Got it
				return true;
			}
			// Couldn't insert language code anyway - no point in trying other languages
			if (!SSearch(strEntry->c_str(), "%s")) break;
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
		char strCode[3] = "";
		for (int iLang = 0; SCopySegment(szLanguage ? szLanguage : "", iLang, strCode, ',', 2); iLang++)
		{
			// Insert language code
			std::string strEntryWithLanguage = FormatString(strEntry->c_str(), strCode);
			if (std::optional<std::string> loaded = hGroupSet.LoadEntryString(strEntryWithLanguage))
			{
				Data = std::move(*loaded);
				C4Group *pGroup = hGroupSet.FindEntry(strEntryWithLanguage.c_str());
				FinishLoad(strEntryWithLanguage, *pGroup);
				// Got it
				return true;
			}
			// Couldn't insert language code anyway - no point in trying other languages
			if (!SSearch(strEntry->c_str(), "%s")) break;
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
	FilePath = Config.AtRelativePath(hGroup.GetFullName().c_str());
	AppendBackslash(FilePath);
	FilePath += Filename;
}

bool C4ComponentHost::GetLanguageString(const char *szLanguage, StdStrBuf &rTarget)
{
	std::optional<std::string> text = GetLanguageString(szLanguage);
	if (!text) return false;
	rTarget.Copy(text->c_str());
	return true;
}

std::optional<std::string> C4ComponentHost::GetLanguageString(const char *szLanguage) const
{
	const char *cptr;
	// No good parameters
	if (!szLanguage || Data.empty()) return std::nullopt;
	// Search for two-letter language identifier in text body, i.e. "DE:"
	char langindex[4] = "";
	for (int clseg=0; SCopySegment(szLanguage ? szLanguage : "", clseg, langindex, ',', 2); clseg++)
	{
		SAppend(":",langindex,sizeof(langindex)-1);
		if ((cptr = SSearch(Data.c_str(),langindex)))
		{
			// Return the according string
			int iEndPos = SCharPos('\r', cptr);
			if (iEndPos<0) iEndPos = SCharPos('\n', cptr);
			if (iEndPos<0) iEndPos = strlen(cptr);
			return std::string(cptr, iEndPos);
		}
	}
	// Language string not found
	return std::nullopt;
}
