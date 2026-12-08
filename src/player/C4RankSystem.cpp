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

/* Rank list for players or crew members */

#include "C4Include.h"
#include "c4group/C4Language.h"
#include "player/C4RankSystem.h"

#include "c4group/C4ComponentHost.h"
#include "c4group/C4Group.h"
#include "game/C4Application.h"
#include "graphics/C4FacetEx.h"
#include "graphics/C4GraphicsResource.h"

#include "platform/StdRegistry.h"

C4RankSystem::C4RankSystem()
{
	Default();
}

int C4RankSystem::Init(const char *szRegister,
                       const char *szDefRanks,
                       int iRankBase)
{

	// Init
	Register = szRegister ? szRegister : "";
	RankBase=iRankBase;

	// Check registry for present rank names and set defaults
#ifdef _WIN32
	int crank=0;
	bool Checking=true;
	while (Checking)
	{
		std::string keyname = FormatString("Rank%03d",crank+1);
		if (GetRegistryString(Register.c_str(),keyname.c_str()))
		{
			// Rank present
			crank++;
		}
		else
		{
			// Rank not defined, check for default
			std::optional<std::string_view> rankname = GetSection(szDefRanks,crank,'|');
			if (rankname
			    && SetRegistryString(Register.c_str(),keyname.c_str(),std::string(rankname->substr(0, C4MaxName)).c_str()))
				crank++;
			else
				Checking=false;
		}
	}
	return crank;
#else
	// clear any loaded rank names
	Clear();
	if (!szDefRanks) return 0;
	// split into names at the |
	for (size_t i = 0; std::optional<std::string_view> rankname = GetSection(szDefRanks, i, '|'); ++i)
		RankNames.emplace_back(*rankname);
	iRankNum = RankNames.size();
	return iRankNum;
#endif
}

bool C4RankSystem::Load(C4Group &hGroup, const char *szFilenames, int DefRankBase, const char *szLanguage)
{
	// clear any loaded rank names
	Clear();
	assert(szFilenames); assert(szLanguage);
	// load new
	C4ComponentHost Ranks;
	if (!C4Application::Instance().Languages.LoadComponentHost(&Ranks, hGroup, szFilenames, szLanguage)) return false;
	size_t iSize = Ranks.GetDataSize();
	if (!iSize) return false;
	std::string_view data(Ranks.GetData(), iSize);
	// Calls f for every non-empty line. A line ends at a line break or a
	// zero character; text after the last of them is ignored.
	auto for_each_line = [data](auto f)
	{
		size_t start = 0;
		for (size_t i = 0; i < data.size(); ++i)
			if (data[i] == 0x0A || data[i] == 0x0D || data[i] == 0)
			{
				if (i > start) f(data.substr(start, i - start));
				start = i + 1;
			}
	};
	// count names
	for_each_line([this](std::string_view line)
	{
		// rank extension, comment or setting?
		if (line[0] != '*' && line[0] != '#' && line.find('=') == std::string_view::npos)
			// count as name!
			++iRankNum;
	});
	// safety
	if (!iRankNum) { Clear(); return false; }
	// set default rank base
	RankBase=DefRankBase;
	// fill lists with names and extensions
	for_each_line([this](std::string_view line)
	{
		// extension?
		if (line[0] == '*')
		{
			RankExtensions.emplace_back(line.substr(1));
		}
		// no comment?
		else if (line[0] != '#')
		{
			// check if it's a setting
			size_t iEqPos=line.find('=');
			if (iEqPos != std::string_view::npos)
			{
				// get name and value of setting
				if (line.substr(0, iEqPos) == "Base")
					// get rankbase
					// note that invalid numbers may cause desyncs here...not very likely though :)
					sscanf(std::string(line.substr(iEqPos + 1)).c_str(), "%d", &RankBase);
			}
			else
				// yeeehaa! it's a name! store it, store it!
				RankNames.emplace_back(line);
		}
	});
	iRankExtNum = RankExtensions.size();
	// check rankbase
	if (!RankBase) RankBase=1000;
	// ranks read, success
	return true;
}

std::optional<std::string> C4RankSystem::GetRankName(int iRank, bool fReturnLastIfOver)
{
	if (iRank<0) return std::nullopt;
	// if a new-style ranklist is loaded, seek there
	if (!RankNames.empty())
	{
		if (iRankNum<=0) return std::nullopt;
		// overflow check
		if (iRank>=iRankNum*(iRankExtNum+1))
		{
			// rank undefined: Fallback to last rank
			if (!fReturnLastIfOver) return std::nullopt;
			iRank = iRankNum*(iRankExtNum+1)-1;
		}
		if (iRank >= iRankNum)
		{
			// extended rank composed of two parts
			int iExtension = iRank / iRankNum - 1;
			iRank = iRank % iRankNum;
			return FormatString(RankExtensions[iExtension].c_str(), RankNames[iRank].c_str());
		}
		else
		{
			// simple rank
			return RankNames[iRank];
		}
	}
#ifdef _WIN32
	// old-style registry fallback
	while (iRank>=0)
	{
		std::string keyname = FormatString("Rank%03d",iRank+1);
		if (std::optional<std::string> rankname = GetRegistryString(Register.c_str(),keyname.c_str()))
			return *rankname;
		if (!fReturnLastIfOver) return std::nullopt;
		--iRank;
	}
#endif
	return std::nullopt;
}

int C4RankSystem::Experience(int iRank)
{
	if (iRank<0) return 0;
	return (int) ( pow (double(iRank), 1.5) * RankBase );
}

int C4RankSystem::RankByExperience(int iExp)
{
	int iRank=0;
	while (Experience(iRank+1)<=iExp) ++iRank;
	return iRank;
}

bool C4RankSystem::Check(int iRank, const char  *szDefRankName)
{
#ifdef _WIN32
	std::string keyname = FormatString("Rank%03d",iRank);
	if (GetRegistryString(Register.c_str(),keyname.c_str()))
		return false;
	if (!szDefRankName || (std::strlen(szDefRankName)>C4MaxName))
		return false;
	return SetRegistryString(Register.c_str(),keyname.c_str(),szDefRankName);
#else
	return true;
#endif
}

void C4RankSystem::Clear()
{
	// clear any loaded rank names
	RankNames.clear();
	RankExtensions.clear();
	// reset number of ranks
	iRankNum=0;
	iRankExtNum=0;
}

void C4RankSystem::Default()
{
	Clear();
	Register.clear();
	RankBase=1000;
	iRankExtNum=0;
}

bool C4RankSystem::DrawRankSymbol(C4FacetSurface *fctSymbol, int32_t iRank, C4Facet *pfctRankSymbols, int32_t iRankSymbolCount, bool fOwnSurface, int32_t iXOff, C4Facet *cgoDrawDirect)
{
	// safety
	if (iRank<0) iRank = 0;
	// symbol by rank
	int32_t iMaxRankSym,Q;
	if (pfctRankSymbols->GetPhaseNum(iMaxRankSym, Q))
	{
		if (!iMaxRankSym) iMaxRankSym=1;
		int32_t iBaseRank=iRank%iRankSymbolCount;
		if (iRank/iRankSymbolCount)
		{
			// extended rank: draw
			// extension star defaults to captain star; but use extended symbols if they are in the gfx
			C4Facet fctExtended = C4Application::Instance().GraphicsResource.fctCaptain;
			if (iMaxRankSym > iRankSymbolCount)
			{
				int32_t iExtended = iRank / iRankSymbolCount - 1 + iRankSymbolCount;
				if (iExtended >= iMaxRankSym)
				{
					// max rank exceeded
					iExtended = iMaxRankSym - 1;
					iBaseRank = iRankSymbolCount - 1;
				}
				fctExtended = pfctRankSymbols->GetPhase(iExtended);
			}
			int32_t iSize = pfctRankSymbols->Wdt;
			if (!cgoDrawDirect)
			{
				fctSymbol->Create(iSize,iSize);
				pfctRankSymbols->DrawX(fctSymbol->Surface, 0,0,iSize,iSize,iBaseRank);
				fctExtended.DrawX(fctSymbol->Surface, 0,0,iSize*2/3,iSize*2/3);
			}
			else
			{
				pfctRankSymbols->Draw(cgoDrawDirect->Surface,cgoDrawDirect->X+iXOff,cgoDrawDirect->Y,iBaseRank);
				fctExtended.Draw(cgoDrawDirect->Surface, cgoDrawDirect->X+iXOff-4,cgoDrawDirect->Y-3);
			}
		}
		else
		{
			// regular rank: copy facet
			if (cgoDrawDirect)
			{
				pfctRankSymbols->Draw(cgoDrawDirect->Surface, cgoDrawDirect->X+iXOff,cgoDrawDirect->Y,iBaseRank);
			}
			else if (fOwnSurface)
			{
				int32_t iSize = pfctRankSymbols->Wdt;
				fctSymbol->Create(iSize,iSize);
				pfctRankSymbols->DrawX(fctSymbol->Surface, 0,0,iSize,iSize,iBaseRank);
			}
			else
			{
				fctSymbol->Set(pfctRankSymbols->GetPhase(iBaseRank));
			}
		}
		return true;
	}
	return false;
}

