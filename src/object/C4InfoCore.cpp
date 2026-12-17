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

/* Structures for object and player info components */

#include "C4Include.h"
#include "lib/StdAdaptors.h"
#include "c4group/C4Language.h"
#include "object/C4InfoCore.h"

#include "c4group/C4Components.h"
#include "c4group/C4Group.h"
#include "lib/C4Markup.h"
#include "lib/C4Random.h"
#include "object/C4Def.h"
#include "object/C4DefList.h"
#include "object/C4GameObjects.h"
#include "player/C4RankSystem.h"

// Cuts text to at most max_length characters
static void LimitLength(std::string &text, size_t max_length)
{
	if (text.size() > max_length) text.resize(max_length);
}


//------------------------------- Player Info ----------------------------------------

C4PlayerInfoCore::C4PlayerInfoCore()
{
	Default();
}

void C4PlayerInfoCore::Default(C4RankSystem *pRanks)
{
	Comment.clear();
	RankName.clear();
	TotalScore = 0;
	Rounds = 0;
	RoundsWon = 0;
	RoundsLost = 0;
	TotalPlayingTime = 0;
	LeagueName.clear();
	LastRound.Default();
	ExtraData = C4ValueMapData();
	PrefControl.clear();
	Rank = 0;
	PrefName = "Neuling";
	if (pRanks)
	{
		RankName = pRanks->GetRankName(Rank, false).value_or("").substr(0, C4MaxName);
	}
	else
	{
		RankName = "Rang";
	}
	PrefClonkSkin = 0;
	PrefColor = 0;
	PrefColorDw = 0xff;
	PrefColor2Dw = 0;
	OldPrefControl = 0;
	PrefMouse = 1;
	PrefMouseDevice.clear();
	OldPrefControlStyle = 0;
	OldPrefAutoContextMenu = 0;
	PrefControl.clear();
	ExtraData.Reset();
}

uint32_t C4PlayerInfoCore::GetPrefColorValue(int32_t iPrefColor)
{
	uint32_t valRGB[12] = { 0xFF0000E8, 0xFFF40000, 0xFF00C800, 0xFFFCF41C,
	                     0xFFC48444, 0xFF784830, 0xFFA04400, 0xFFF08050,
	                     0xFF848484, 0xFFFFFFFF, 0xFF0094F8, 0xFFBC00C0
	                   };
	if (Inside<int32_t>(iPrefColor, 0, 11))
	{
		return valRGB[iPrefColor];
	}
	return 0xFFAAAAAA;
}

bool C4PlayerInfoCore::Load(C4Group &hGroup)
{
	// New version
	if (std::optional<std::string> Source = hGroup.LoadEntryString(C4CFN_PlayerInfoCore))
	{
		// Compile
		std::string GrpName = hGroup.GetFullName();
		GrpName += DirSep C4CFN_PlayerInfoCore;
		if (!CompileFromBuf_LogWarn<StdCompilerINIRead>(*this, *Source, GrpName.c_str()))
		{
			return false;
		}
		// Pref for AutoContextMenus is still undecided: default by player's control style
		if (OldPrefAutoContextMenu == -1)
		{
			OldPrefAutoContextMenu = OldPrefControlStyle;
		}
		// Determine true color from indexed pref color
		if (!PrefColorDw)
		{
			PrefColorDw = GetPrefColorValue(PrefColor);
		}
		// Validate colors
		PrefColorDw &= 0xffffff;
		PrefColor2Dw &= 0xffffff;
		// Validate name
		C4Markup::StripMarkup(PrefName);
		// Success
		return true;
	}

	// Old version no longer supported - sorry
	return false;
}

bool C4PlayerInfoCore::Save(C4Group &hGroup)
{
	std::string Source;
	std::string Name = hGroup.GetFullName(); Name += DirSep C4CFN_PlayerInfoCore;
	if (!DecompileToBuf_Log<StdCompilerINIWrite>(*this, &Source, Name.c_str()))
	{
		return false;
	}
	if (!hGroup.Add(C4CFN_PlayerInfoCore, Source, false, true))
	{
		return false;
	}
	hGroup.Delete("C4Player.ocb");
	return true;
}

void C4PlayerInfoCore::Promote(int32_t iRank, C4RankSystem &rRanks)
{
	Rank = iRank;
	RankName = rRanks.GetRankName(Rank, true).value_or("").substr(0, C4MaxName);
}

bool C4PlayerInfoCore::CheckPromotion(C4RankSystem &rRanks)
{
	if (TotalScore >= rRanks.Experience(Rank + 1))
	{
		Promote(Rank + 1,rRanks);
		return true;
	}
	return false;
}

void C4PlayerInfoCore::CompileFunc(StdCompiler *pComp)
{
	C4ValueNumbers numbers;
	pComp->Name("Player");
	pComp->Value(mkNamingAdapt(toC4CStrBuf(PrefName),           "Name",                 "Neuling"));
	pComp->Value(mkNamingAdapt(toC4CStrBuf(Comment),            "Comment",              ""));
	pComp->Value(mkNamingAdapt(Rank,                            "Rank",                 0));
	pComp->Value(mkNamingAdapt(toC4CStrBuf(RankName),           "RankName",             LoadResStr("IDS_MSG_RANK"))); // TODO: check if this would be desirable
	pComp->Value(mkNamingAdapt(TotalScore,                      "Score",                0));
	pComp->Value(mkNamingAdapt(Rounds,                          "Rounds",               0));
	pComp->Value(mkNamingAdapt(RoundsWon,                       "RoundsWon",            0));
	pComp->Value(mkNamingAdapt(RoundsLost,                      "RoundsLost",           0));
	pComp->Value(mkNamingAdapt(TotalPlayingTime,                "TotalPlayingTime",     0));
	pComp->Value(mkNamingAdapt(mkParAdapt(ExtraData, &numbers), "ExtraData",            C4ValueMapData()));
	pComp->Value(mkNamingAdapt(numbers,                         "ExtraDataValues"));
	if (pComp->isDeserializer())
	{
		numbers.Denumerate();
		ExtraData.Denumerate(&numbers);
	}
	pComp->Value(mkNamingAdapt(toC4CStrBuf(LeagueName), "LeagueName", ""));
	pComp->NameEnd();
	// Player files come from other players over the network, too: keep the
	// lengths the text used to be cut to on load.
	if (pComp->isDeserializer())
	{
		LimitLength(PrefName, C4MaxName);
		LimitLength(Comment, C4MaxComment);
		LimitLength(RankName, C4MaxName);
		LimitLength(LeagueName, C4MaxName);
	}

	pComp->Name("Preferences");
	pComp->Value(mkNamingAdapt(PrefColor,                "Color",            0));
	pComp->Value(mkNamingAdapt(PrefColorDw,              "ColorDw",          0xffu));
	pComp->Value(mkNamingAdapt(PrefColor2Dw,             "AlternateColorDw", 0u));
	pComp->Value(mkNamingAdapt(PrefMouse,                "Mouse",            1));
	pComp->Value(mkNamingAdapt(PrefMouseDevice,          "MouseDevice",      std::string()));
	pComp->Value(mkNamingAdapt(OldPrefControl,           "Control",          1));
	pComp->Value(mkNamingAdapt(OldPrefControlStyle,      "AutoStopControl",  0));
	pComp->Value(mkNamingAdapt(OldPrefAutoContextMenu,   "AutoContextMenu",  -1)); // Compiling default is -1  (if this is detected, AutoContextMenus will be defaulted by control style)
	pComp->Value(mkNamingAdapt(PrefControl,              "ControlSet",       std::string()));
	pComp->Value(mkNamingAdapt(PrefClonkSkin,            "ClonkSkin",        0));
	pComp->NameEnd();
	if (pComp->isDeserializer()) LimitLength(PrefMouseDevice, 128);

	pComp->Value(mkNamingAdapt(LastRound,                "LastRound"));
	pComp->Value(mkNamingAdapt(Achievements,             "Achievements"));
}

//------------------------------- Object Info ----------------------------------------

C4ObjectInfoCore::C4ObjectInfoCore()
{
	Default();
}

void C4ObjectInfoCore::Default(C4ID n_id, C4DefList *pDefs, const char *cpNames)
{
	// Def
	C4Def *pDef = nullptr;
	if (pDefs)
	{
		pDef = pDefs->ID2Def(n_id);
	}

	// Defaults
	id = n_id;
	Participation = 1;
	Rank = 0;
	Experience = 0;
	Rounds = 0;
	DeathCount = 0;
	Birthday = 0;
	TotalPlayingTime = 0;
	Name = "Clonk";
	TypeName = "Clonk";
	sRankName = "Clonk";
	sNextRankName.clear();
	NextRankExp = 0;
	DeathMessage.clear();
	Age = 0;
	ExtraData.Reset();

	// Type
	if (pDef)
	{
		TypeName = std::string(pDef->GetName()).substr(0, C4MaxName);
	}

	// Name
	if (cpNames)
	{
		std::string_view names(cpNames);
		Name = std::string(GetSection(names, Random(std::count(names.begin(), names.end(), '\x0A')), '\x0A').value_or("").substr(0, C4MaxName + 1));
		// Without spaces at either end, and up to a carriage return
		size_t start = Name.find_first_not_of(' ');
		Name.erase(0, start == std::string::npos ? Name.size() : start);
		while (Name.size() > 1 && Name.back() == ' ') Name.pop_back();
		Name.resize(std::min(Name.find('\x0D'), Name.size()));
		if (Name.empty())
		{
			Name = "Clonk";
		}
	}

	if (pDefs)
	{
		UpdateCustomRanks(pDefs);
	}
}

void C4ObjectInfoCore::Promote(int32_t iRank, C4RankSystem &rRanks, bool fForceRankName)
{
	Rank = iRank;
	// Copy new rank name if defined only, or forced to use highest defined rank for too high info ranks
	std::optional<std::string> sNewRank = rRanks.GetRankName(Rank, fForceRankName);
	if (sNewRank)
	{
		sRankName = std::move(*sNewRank);
	}
}

void C4ObjectInfoCore::UpdateCustomRanks(C4DefList *pDefs)
{
	assert(pDefs);
	C4Def *pDef = pDefs->ID2Def(id);
	if (!pDef) return;
	if (pDef->pRankNames)
	{
		std::optional<std::string> sRank = pDef->pRankNames->GetRankName(Rank, false);
		if (sRank)
		{
			sRankName = std::move(*sRank);
		}
		// Next rank data
		std::optional<std::string> sNextRank = pDef->pRankNames->GetRankName(Rank + 1, false);
		if (sNextRank)
		{
			sNextRankName = std::move(*sNextRank);
			NextRankExp = pDef->pRankNames->Experience(Rank + 1);
		}
		else
		{
			// No more promotion possible by custom rank system
			sNextRankName.clear();
			NextRankExp = C4RankSystem::EXP_NoPromotion;
		}
	}
	else
	{
		// Definition does not have custom rank names
		sNextRankName.clear();
		NextRankExp = 0;
	}
}

bool C4ObjectInfoCore::GetNextRankInfo(C4RankSystem &rDefaultRanks, int32_t *piNextRankExp, std::string *psNextRankName)
{
	int32_t iNextRankExp;
	// Custom rank assigned?
	if (NextRankExp)
	{
		iNextRankExp = NextRankExp;
		if (psNextRankName)
		{
			*psNextRankName = sNextRankName;
		}
	}
	else
	{
		// No custom rank: Get from default set
		std::optional<std::string> sRank = rDefaultRanks.GetRankName(Rank + 1, false);
		if (sRank)
		{
			iNextRankExp = rDefaultRanks.Experience(Rank + 1);
			if (psNextRankName)
			{
				*psNextRankName = std::move(*sRank);
			}
		}
		else
		{
			// No more promotion
			iNextRankExp = C4RankSystem::EXP_NoPromotion;
		}
	}
	// Return result
	if (piNextRankExp)
	{
		*piNextRankExp = iNextRankExp;
	}
	// Return value is whether additional promotion is possible
	return iNextRankExp != C4RankSystem::EXP_NoPromotion;
}

bool C4ObjectInfoCore::Load(C4Group &hGroup)
{
	std::optional<std::string> Source = hGroup.LoadEntryString(C4CFN_ObjectInfoCore);
	return Source && Compile(Source->c_str());
}

bool C4ObjectInfoCore::Save(C4Group &hGroup, C4DefList *pDefs)
{
	// Rank overload by def: Update any NextRank-stuff
	if (pDefs)
	{
		UpdateCustomRanks(pDefs);
	}
	std::string Buffer;
	if (!Decompile(Buffer))
	{
		return false;
	}
	if (!hGroup.Add(C4CFN_ObjectInfoCore, Buffer, false, true))
	{
		return false;
	}
	return true;
}

void C4ObjectInfoCore::CompileFunc(StdCompiler *pComp)
{
	C4ValueNumbers numbers;
	pComp->Value(mkNamingAdapt(id,                              "id",               C4ID::None));
	pComp->Value(mkNamingAdapt(toC4CStrBuf(Name),               "Name",             "Clonk"));
	pComp->Value(mkNamingAdapt(toC4CStrBuf(DeathMessage),       "DeathMessage",     ""));
	pComp->Value(mkNamingAdapt(Rank,                            "Rank",             0));
	pComp->Value(mkNamingAdapt(sRankName,                       "RankName",         "Clonk"));
	pComp->Value(mkNamingAdapt(sNextRankName,                   "NextRankName",     ""));
	pComp->Value(mkNamingAdapt(toC4CStrBuf(TypeName),           "TypeName",         "Clonk"));
	// Crew files come from other players over the network, too, and crew
	// names reach scripts: keep the lengths the text used to be cut to on load.
	if (pComp->isDeserializer())
	{
		LimitLength(Name, C4MaxName);
		LimitLength(DeathMessage, C4MaxDeathMsg);
		LimitLength(TypeName, C4MaxName + 1);
	}
	pComp->Value(mkNamingAdapt(Participation,                   "Participation",    1));
	pComp->Value(mkNamingAdapt(Experience,                      "Experience",       0));
	pComp->Value(mkNamingAdapt(NextRankExp,                     "NextRankExp",      0));
	pComp->Value(mkNamingAdapt(Rounds,                          "Rounds",           0));
	pComp->Value(mkNamingAdapt(DeathCount,                      "DeathCount",       0));
	pComp->Value(mkNamingAdapt(Birthday,                        "Birthday",         0));
	pComp->Value(mkNamingAdapt(TotalPlayingTime,                "TotalPlayingTime", 0));
	pComp->Value(mkNamingAdapt(Age,                             "Age",              0));
	pComp->Value(mkNamingAdapt(mkParAdapt(ExtraData, &numbers), "ExtraData",        C4ValueMapData()));
	pComp->Value(mkNamingAdapt(numbers,                         "ExtraDataValues"));
	if (pComp->isDeserializer())
	{
		numbers.Denumerate();
		ExtraData.Denumerate(&numbers);
	}
}

bool C4ObjectInfoCore::Compile(const char *szSource)
{
	bool ret = CompileFromBuf_LogWarn<StdCompilerINIRead>(
	             mkNamingAdapt(*this, "ObjectInfo"),
	             szSource ? szSource : "",
	             "ObjectInfo");
	// DeathMessages are not allowed to stay forever
	if ('@' == DeathMessage[0])
	{
		DeathMessage[0] = ' ';
	}
	return ret;
}

bool C4ObjectInfoCore::Decompile(std::string &Buf)
{
	if (!DecompileToBuf_Log<StdCompilerINIWrite>(
	      mkNamingAdapt(*this, "ObjectInfo"),
	      &Buf,
	      "ObjectInfo"))
	{
		return false;
	}
	return true;
}


//------------------------------- Round Info ------------------------------------------

void C4RoundResult::Default()
{
	InplaceReconstruct(this);
}

void C4RoundResult::CompileFunc(StdCompiler *pComp)
{
	pComp->Value(mkNamingAdapt(Title,               "Title",              ""));
	pComp->Value(mkNamingAdapt(Date,                "Date",               0u));
	pComp->Value(mkNamingAdapt(Duration,            "Duration",           0));
	pComp->Value(mkNamingAdapt(Won,                 "Won",                0));
	pComp->Value(mkNamingAdapt(Score,               "Score",              0));
	pComp->Value(mkNamingAdapt(FinalScore,          "FinalScore",         0));
	pComp->Value(mkNamingAdapt(TotalScore,          "TotalScore",         0));
	pComp->Value(mkNamingAdapt(Bonus,               "Bonus",              0));
	pComp->Value(mkNamingAdapt(Level,               "Level",              0));
}
