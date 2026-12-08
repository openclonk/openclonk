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
// user-customizable multimedia package Extra.ocg

#include "C4Include.h"
#include "game/C4Game.h"
#include "config/C4Reloc.h"
#include "c4group/C4Language.h"
#include "c4group/C4Extra.h"

#include "c4group/C4Components.h"

C4Extra::C4Extra() = default;

C4Extra::~C4Extra() = default;

bool C4Extra::InitGroup(const C4Reloc &reloc)
{
	// register extra root into game group set
	for(const auto & iter : reloc)
	{
		auto pGroup = std::make_unique<C4Group>();
		if(pGroup->Open( (iter.strBuf + DirSep + C4CFN_Extra).c_str()))
			ExtraGroups.emplace_back(std::move(pGroup));
	}

	// done, success
	return true;
}

bool C4Extra::Init()
{
	// no group: OK
	if (ExtraGroups.empty()) return true;
	// load from all definitions that are activated
	// add first definition first, so the priority will be lowest
	// (according to definition load/overload order)
	for (int cseg=0; std::optional<std::string> szSegment = C4Group_GetSegment(C4Game::Active().DefinitionFilenames.c_str(),cseg,';'); cseg++)
	{
		for(auto & ExtraGroup : ExtraGroups)
		{
			if(LoadDef(*ExtraGroup, GetFilename(szSegment->c_str())))
			{
				break;
			}
		}
	}
	// done, success
	return true;
}

bool C4Extra::LoadDef(C4Group &hGroup, const char *szName)
{
	// check if file exists
	if (!hGroup.FindEntry(szName)) return false;
	// log that extra group is loaded
	LogF(LoadResStr("IDS_PRC_LOADEXTRA"), hGroup.GetName(), szName);
	// open and add group to set
	auto pGrp = std::make_unique<C4Group>();
	if (!pGrp->OpenAsChild(&hGroup, szName)) { Log(LoadResStr("IDS_ERR_FAILURE")); return false; }
	C4Game::Active().GroupSet.RegisterGroup(*pGrp.release(), true, C4GSPrio_Extra, C4GSCnt_Extra);
	// done, success
	return true;
}
