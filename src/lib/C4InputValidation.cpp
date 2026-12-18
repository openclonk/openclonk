/*
 * OpenClonk, http://www.openclonk.org
 *
 * Copyright (c) 2007-2009, RedWolf Design GmbH, http://www.clonk.de/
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
// user input validation functions

#include "C4Include.h"
#include "lib/C4InputValidation.h"

#include "lib/C4Markup.h"
#include "lib/StdCompiler.h"

void ValidatedStringBase::CompileFunc(StdCompiler *pComp, int iRawType)
{
	pComp->String(*this, StdCompiler::RawCompileType(iRawType));
	if (pComp->isDeserializer()) Validate();
}

namespace C4InVal
{
	bool ValidateString(char *szString, ValidationOption eOption, size_t iMaxSize)
	{
		std::string text = szString;
		bool fInvalid = ValidateString(text, eOption);
		if (fInvalid)
		{
			text.resize(std::min(std::strlen(text.c_str()), iMaxSize));
			std::memcpy(szString, text.c_str(), text.size() + 1);
		}
		return fInvalid;
	}

	bool ValidateString(std::string &rsString, ValidationOption eOption)
	{
		bool fValid = true;
		// validation depending on option
		// check min length
		if (rsString.empty())
		{
			// empty if not allowed?
			if (eOption != VAL_NameAllowEmpty && eOption != VAL_NameExAllowEmpty && eOption != VAL_Comment)
			{
				rsString = "empty";
				fValid = false;
			}
		}
		switch (eOption)
		{
		case VAL_Filename: // regular filenames only
			// absolutely no directory traversal
			if (ReplaceChar(rsString, '/', '_')) fValid = false;
			if (ReplaceChar(rsString, '\\', '_')) fValid = false;

			// fallthrough to general file name validation
			[[fallthrough]];
		case VAL_SubPathFilename: // filenames and optional subpath
			// do not traverse upwards in file hierarchy
			if (ReplaceAll(rsString, "..", "__")) fValid = false;
			if (!rsString.empty() && (rsString[0] == '/' || rsString[0] == '\\')) { rsString[0] = '_'; fValid = false; }

			// fallthrough to general file name validation
			[[fallthrough]];
		case VAL_FullPath:        // full filename paths
			// some characters are prohibited in filenames in general
			if (ReplaceChar(rsString, '*', '_')) fValid = false;
			if (ReplaceChar(rsString, '?', '_')) fValid = false;
			if (ReplaceChar(rsString, '<', '_')) fValid = false;
			if (ReplaceChar(rsString, '>', '_')) fValid = false;
			// ';' and '|' is never allowed in filenames, because it would cause problems in many engine internal file lists
			if (ReplaceChar(rsString, ';', '_')) fValid = false;
			if (ReplaceChar(rsString, '|', '_')) fValid = false;
			// the colon is generally prohibited except at pos 2 (C:\...), because it could lead to creation of (invisible) streams on NTFS
			if (ReplaceChar(rsString, ':', '_')) fValid = false;
			if (!rsString.empty() && rsString[0] == ':') { rsString[0] = '_'; fValid = false; }
			// validate drive letter
			if (rsString.size() >= 2 && rsString[1] == ':')
			{
				if (eOption != VAL_FullPath)
				{
					rsString[1] = '_'; fValid = false;
				}
				else if (!isalpha((unsigned char)rsString[0]) || rsString.size() < 3 || (rsString[2] != '\\' && rsString[2] != '/'))
				{
					rsString[0] = rsString[1] = '_'; fValid = false;
				}
			}
			break;

		case VAL_NameNoEmpty:
		case VAL_NameAllowEmpty:
			// no markup
			if (C4Markup::StripMarkup(rsString)) { fValid = false; }
			// trim spaces
			if (TrimSpaces(rsString)) fValid = false;
			// min length
			if (eOption == VAL_NameNoEmpty) if (rsString.empty()) { fValid = false; rsString = "Unknown"; }
			// max length
			if (rsString.size() > C4MaxName) { fValid = false; rsString.resize(C4MaxName); }
			break;

		case VAL_NameExNoEmpty:
		case VAL_NameExAllowEmpty:
			// trim spaces
			if (TrimSpaces(rsString)) fValid = false;
			// min length
			if (eOption == VAL_NameExNoEmpty) if (rsString.empty()) { fValid = false; rsString = "Unknown"; }
			// max length
			if (rsString.size() > C4MaxLongName) { fValid = false; rsString.resize(C4MaxLongName); }
			break;

		case VAL_IRCName: // nickname for IRC. a-z, A-Z, _^{[]} only; 0-9|- inbetween; max 30 characters
			if (rsString.size() > 30) fValid = false;
			if (rsString.size() < 2) fValid = false;
			if (!ValidateChars(rsString, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ_^{[]}", "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ_^{[]}0123456789|-")) { fValid = false; rsString = "Guest"; }
			if (EqualsNoCase(rsString, "NickServ")
			    || EqualsNoCase(rsString, "ChanServ")
			    || EqualsNoCase(rsString, "MemoServ")
			    || EqualsNoCase(rsString, "OperServ")
			    || EqualsNoCase(rsString, "HelpServ")) fValid = false;
			if (!fValid) rsString = "Guest";
			break;

		case VAL_IRCPass: // password for IRC; max 31 characters
			// max length; no spaces
			if (rsString.size() > 31) { fValid = false; rsString.resize(31); }
			if (rsString.size() < 2) { fValid = false; rsString = "secret"; }
			if (ReplaceChar(rsString, ' ', '_')) fValid = false;
			break;

		case VAL_IRCChannel: // IRC channel name
		{
			std::string channels = rsString;
			rsString.clear();
			for (size_t i = 0; std::optional<std::string_view> section = GetSection(channels, i, ','); ++i)
			{
				std::string chan(*section);
				if (chan.size() > 32) { fValid = false; chan.resize(32); }
				else if (chan.size() < 2) { fValid = false; chan.clear(); }
				else if (chan[0] != '#' && chan[0] != '+') { fValid = false; chan.insert(0, 1, '#'); }
				if (ReplaceChar(chan, ' ', '_')) fValid = false;
				if (i > 0 && !rsString.empty() && rsString.back() != ',') rsString += ',';
				rsString += chan;
			}
			if (rsString.size() < 2) rsString = "#openclonk";
			break;
		}

		case VAL_Comment: // comment - just limit length
			if (rsString.size() > C4MaxComment) { fValid = false; rsString.resize(C4MaxComment); }
			break;

		default:
			assert(!"not yet implemented");
		}
		return !fValid;
	}

	bool ValidateInt(int32_t &riVal, int32_t iMinVal, int32_t iMaxVal)
	{
		if (riVal < iMinVal) { riVal = iMinVal; return false; }
		else if (riVal > iMaxVal) { riVal = iMaxVal; return false; }
		else return true;
	}
}
