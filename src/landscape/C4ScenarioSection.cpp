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

#include "C4Include.h"
#include "config/C4Config.h"
#include "game/C4Game.h"
#include "landscape/C4Scenario.h"
#include "c4group/C4Components.h"
#include "script/C4ScriptHost.h"

// scenario sections

const char *C4ScenSect_Main = "main";

C4ScenarioSection::C4ScenarioSection(const char *szName)
	: name(szName)
{
}

C4ScenarioSection::~C4ScenarioSection()
{
	// del temp file
	if (!temp_filename.empty())
	{
		EraseItem(temp_filename.c_str());
	}
}

bool C4ScenarioSection::ScenarioLoad(const char *szFilename, bool is_temp_file)
{
	// safety
	if (!filename.empty() || !szFilename) return false;
	// store name
	filename = szFilename;
	if (is_temp_file)
	{
		// temp: Remember temp filename to be deleted on destruction
		temp_filename = szFilename;
	}
	else
	{
		// non-temp: extract if it's not an open folder
		if (C4Game::Active().ScenarioFile.IsPacked()) if (!EnsureTempStore(true, true)) return false;
	}
	// load section object script
	if (!EqualsNoCase(name, C4ScenSect_Main))
	{
		C4Group GrpSect, *pGrp;
		if ((pGrp = GetGroupfile(GrpSect)) && pGrp->FindEntry(C4CFN_ScenarioObjectsScript))
		{
			pObjectScripts = new C4ScenarioObjectsScriptHost();
			pObjectScripts->Reg2List(&C4AulScriptEngine::Active());
			pObjectScripts->Load(*pGrp, C4CFN_ScenarioObjectsScript, C4Config::Active().General.LanguageEx.c_str(), &C4Game::Active().ScenarioLangStringTable);
		}
		else
		{
			pObjectScripts = nullptr;
		}
	}
	else
	{
		// Object script for main section
		pObjectScripts = C4Game::Active().pScenarioObjectsScript;
	}
	// donce, success
	return true;
}

C4Group *C4ScenarioSection::GetGroupfile(C4Group &rGrp)
{
	// check temp filename
	if (!temp_filename.empty())
	{
		if (rGrp.Open(temp_filename.c_str())) return &rGrp;
		else return nullptr;
	}
	// check filename within scenario
	if (!filename.empty())
	{
		if (rGrp.OpenAsChild(&C4Game::Active().ScenarioFile, filename.c_str())) return &rGrp;
		else return nullptr;
	}
	// unmodified main section: return main group
	if (EqualsNoCase(name, C4ScenSect_Main)) return &C4Game::Active().ScenarioFile;
	// failure
	return nullptr;
}

bool C4ScenarioSection::EnsureTempStore(bool fExtractLandscape, bool fExtractObjects)
{
	// if it's temp store already, don't do anything
	if (!temp_filename.empty()) return true;
	// make temp filename
	std::string szTmp = C4Config::Active().AtTempPath(!filename.empty() ? GetFilename(filename.c_str()) : name.c_str());
	MakeTempFilename(&szTmp);
	// main section: extract section files from main scenario group (create group as open dir)
	if (filename.empty())
	{
		if (!CreatePath(szTmp.c_str())) return false;
		C4Group hGroup;
		if (!hGroup.Open(szTmp.c_str(), true)) { EraseItem(szTmp.c_str()); return false; }
		// extract all desired section files
		C4Game::Active().ScenarioFile.ResetSearch();
		std::string fn;
		while (C4Game::Active().ScenarioFile.FindNextEntry(C4FLS_Section, &fn))
			if (fExtractLandscape || !WildcardMatch(C4FLS_SectionLandscape, fn.c_str()))
				if (fExtractObjects || !WildcardMatch(C4FLS_SectionObjects, fn.c_str()))
					C4Game::Active().ScenarioFile.ExtractEntry(fn.c_str(), szTmp.c_str());
		hGroup.Close();
	}
	else
	{
		// subsection: simply extract section from main group
		if (!C4Game::Active().ScenarioFile.ExtractEntry(filename.c_str(), szTmp.c_str())) return false;
		// delete undesired landscape/object files
		if (!fExtractLandscape || !fExtractObjects)
		{
			C4Group hGroup;
			if (hGroup.Open(filename.c_str()))
			{
				if (!fExtractLandscape) hGroup.Delete(C4FLS_SectionLandscape);
				if (!fExtractObjects) hGroup.Delete(C4FLS_SectionObjects);
			}
		}
	}
	// copy temp filename
	temp_filename = szTmp;
	// done, success
	return true;
}

