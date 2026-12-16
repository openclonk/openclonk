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
// game saving functionality

#include "C4Include.h"
#include "game/C4Application.h"
#include "config/C4Config.h"
#include "game/C4Game.h"
#include "game/C4Simulation.h"
#include "c4group/C4Language.h"
#include "control/C4GameSave.h"

#include "C4Version.h"
#include "c4group/C4Components.h"
#include "control/C4GameParameters.h"
#include "control/C4Record.h"
#include "control/C4RoundResults.h"
#include "landscape/C4Landscape.h"
#include "landscape/C4MassMover.h"
#include "landscape/C4PXS.h"
#include "player/C4Player.h"
#include "player/C4PlayerList.h"
#include "network/C4Network2.h"
#include "script/C4Value.h"

// *** C4GameSave main class

bool C4GameSave::SaveCreateGroup(const char *szFilename, C4Group &hUseGroup)
{
	// erase any previous item (2do: work in C4Groups?)
	EraseItem(szFilename);
	// copy from previous group?
	if (GetCopyScenario())
		if (!ItemIdentical(C4Game::Active().ScenarioFilename.c_str(), szFilename))
			if (!C4Group_CopyItem(C4Game::Active().ScenarioFilename.c_str(), szFilename))
				{ LogF(LoadResStr("IDS_CNS_SAVEASERROR"), szFilename); return false; }
	// open it
	if (!hUseGroup.Open(szFilename, !GetCopyScenario()))
	{
		EraseItem(szFilename);
		LogF(LoadResStr("IDS_CNS_SAVEASERROR"), szFilename);
		return false;
	}
	// done, success
	return true;
}

bool C4GameSave::SaveCore()
{
	// base on original, current core
	rC4S = C4Game::Active().C4S;
	// Always mark current engine version
	rC4S.Head.C4XVer[0]=C4XVER1; rC4S.Head.C4XVer[1]=C4XVER2;
	// Some flags are not to be set for initial settings:
	//  They depend on whether specific runtime data is present, which may simply not be stored into initial
	//  saves, because they rely on any data present and up-to-date within the scenario!
	if (!fInitial)
	{
		// NoInitialize: Marks whether object data is contained and not to be created from core
		rC4S.Head.NoInitialize = true;
		// the SaveGame-value, despite it's name, marks whether exact runtime data is contained
		// the flag must not be altered for pure
		rC4S.Head.SaveGame = GetSaveRuntimeData() && IsExact();
	}
	// some values relevant for synced saves only
	if (IsExact())
	{
		rC4S.Head.RandomSeed=C4Game::Active().RandomSeed;
	}
	// reset some network flags
	rC4S.Head.NetworkGame=false;
	// Title in language game was started in (not: save scenarios and net references)
	if (!GetKeepTitle())
	{
		rC4S.Head.Title = C4Game::Active().ScenarioTitle.c_str();
	}
	// some adjustments for everything but saved scenarios
	if (IsExact())
	{
		// Store used definitions
		rC4S.Definitions.SetModules(C4Game::Active().DefinitionFilenames.c_str(),C4Config::Active().General.SystemDataPath.c_str(), C4Config::Active().General.UserDataPath.c_str());
		// Save game parameters
		if (!C4Game::Active().Parameters.Save(*pSaveGroup, &C4Game::Active().C4S)) return false;
	}
	// clear MissionAccess in save games and records (sulai)
	rC4S.Head.MissionAccess.clear();
	// store origin
	if (GetSaveOrigin())
	{
		// keep if assigned already (e.g., when doing a record of a savegame)
		if (rC4S.Head.Origin.empty())
		{
			std::string origin = C4Game::Active().ScenarioFilename;
			C4Config::Active().ForceRelativePath(&origin);
			rC4S.Head.Origin = origin;
		}
	}
	else if (GetClearOrigin())
		rC4S.Head.Origin.clear();
	// adjust specific values (virtual call)
	AdjustCore(rC4S);
	// Save scenario core
	return !!rC4S.Save(*pSaveGroup);
}

bool C4GameSave::SaveScenarioSections()
{
	// any scenario sections?
	if (C4Game::Active().ScenarioSections.empty()) return true;
	// prepare section filename
	int iWildcardPos = SCharPos('*', C4CFN_ScenarioSections);
	std::string fn;
	// save all modified sections
	for (const auto &sect : C4Game::Active().ScenarioSections)
	{
		C4ScenarioSection *pSect = sect.get();
		// compose section filename
		fn.assign(C4CFN_ScenarioSections, iWildcardPos);
		fn += pSect->name;
		fn += &C4CFN_ScenarioSections[iWildcardPos + 1];
		// do not save self, because that is implied in CurrentScenarioSection and the main landscape/object data
		if (pSect == C4Game::Active().pCurrentScenarioSection)
			pSaveGroup->DeleteEntry(fn.c_str());
		else if (pSect->fModified)
		{
			// modified section: delete current
			pSaveGroup->DeleteEntry(fn.c_str());
			// replace by new
			pSaveGroup->Add(pSect->temp_filename.c_str(), fn.c_str());
		}
	}
	// done, success
	return true;
}

bool C4GameSave::SaveLandscape()
{
	// exact?
	if (C4Game::Active().Landscape.GetMode() ==  LandscapeMode::Exact || GetForceExactLandscape())
	{
		C4DebugRecOff DBGRECOFF(C4Game::Active().Simulation.Trace);
		// Landscape
		bool fSuccess;
		if (C4Game::Active().Landscape.GetMode() ==  LandscapeMode::Exact)
			fSuccess = !!C4Game::Active().Landscape.Save(*pSaveGroup);
		else
			fSuccess = !!C4Game::Active().Landscape.SaveDiff(*pSaveGroup, !IsSynced());
		if (!fSuccess) return false;
		DBGRECOFF.Clear();
		// PXS
		if (!C4Game::Active().Simulation.PXS.Save(*pSaveGroup)) return false;
		// MassMover (create copy, may not modify running data)
		C4MassMoverSet MassMoverSet;
		MassMoverSet.Copy(C4Game::Active().Simulation.MassMover);
		if (!MassMoverSet.Save(*pSaveGroup)) return false;
		// Material enumeration
		if (!C4Game::Active().MaterialMap.SaveEnumeration(*pSaveGroup)) return false;
	}
	// static / dynamic
	if (C4Game::Active().Landscape.GetMode() ==  LandscapeMode::Static)
	{
		// static map
		// remove old-style landscape.bmp
		pSaveGroup->DeleteEntry(C4CFN_Landscape);
		// save materials if not already done
		if (!GetForceExactLandscape())
		{
			// save map
			if (!C4Game::Active().Landscape.SaveMap(*pSaveGroup)) return false;
			// save textures (if changed)
			if (!C4Game::Active().Landscape.SaveTextures(*pSaveGroup)) return false;
		}
	}
	else if (C4Game::Active().Landscape.GetMode() !=  LandscapeMode::Exact)
	{
		// dynamic map by landscape.txt or scenario core: nothing to save
		// in fact, it doesn't even make much sense to save the Objects.txt
		// but the user pressed save after all...
	}
	return true;
}

// RestoreInfos supplies the filenames inside the savegame. Only full user
// saves need the original player file as a starting point.
static bool SavePlayerFiles(C4Group &group, const C4PlayerList &players, const C4PlayerInfoList &restoreInfos, bool small)
{
	for (auto *player = players.First; player; player = player->Next)
	{
		const auto *info = restoreInfos.GetPlayerInfoByID(player->ID);
		if (!info || !info->GetFilename() || !*info->GetFilename()) continue;

		const bool copyOriginal = !small && info->GetType() == C4PT_User;
		const std::string path = C4Config::Active().AtTempPath(info->GetFilename());
		if (copyOriginal && !C4Group_CopyItem(player->Filename.c_str(), path.c_str())) return false;
		C4Group file;
		if (!file.Open(path.c_str(), !copyOriginal)) return false;
		if (!player->Save(file, true, copyOriginal)) return false;
		file.Close();
		if (!group.Move(path.c_str(), info->GetFilename())) return false;
	}
	return true;
}

bool C4GameSave::SaveRuntimeData()
{
	// Game.txt data (general runtime data and objects)
	C4ValueNumbers numbers(C4Game::Active().Simulation.Scripts.NumberedPropLists);
	if (!C4Game::Active().SaveData(*pSaveGroup, false, IsExact(), IsSynced(), &numbers))
		{ Log(LoadResStr("IDS_ERR_SAVE_RUNTIMEDATA")); return false; }
	// scenario sections (exact only)
	if (IsExact()) if (!SaveScenarioSections())
			{ Log(LoadResStr("IDS_ERR_SAVE_SCENSECTIONS")); return false; }
	// landscape
	if (!SaveLandscape()) { Log(LoadResStr("IDS_ERR_SAVE_LANDSCAPE")); return false; }
	// Round results
	if (GetSaveUserPlayers()) if (!C4Game::Active().RoundResults.Save(*pSaveGroup))
			{ Log(LoadResStr("IDS_ERR_ERRORSAVINGROUNDRESULTS")); return false; }
	// Teams
	if (!C4Game::Active().Teams.Save(*pSaveGroup))
		{ Log(LoadResStr(LoadResStr("IDS_ERR_ERRORSAVINGTEAMS"))); return false; }
	if (GetSaveUserPlayers() || GetSaveScriptPlayers())
	{
		// Save the restore list first to generate the filenames inside the group.
		C4PlayerInfoList RestoreInfos;
		RestoreInfos.SetAsRestoreInfos(C4Game::Active().PlayerInfos, GetSaveUserPlayers(), GetSaveScriptPlayers(), GetSaveUserPlayerFiles(), GetSaveScriptPlayerFiles());
		if (!RestoreInfos.Save(*pSaveGroup, C4CFN_SavePlayerInfos))
			{ Log(LoadResStr("IDS_ERR_SAVE_RESTOREPLAYERINFOS")); return false; }
		// The control queue handles synchronization to the original player files.
		if (GetSaveUserPlayerFiles() || GetSaveScriptPlayerFiles())
		{
			if (!SavePlayerFiles(*pSaveGroup, C4Game::Active().Players, RestoreInfos, GetCreateSmallFile()))
				{ Log(LoadResStr("IDS_ERR_SAVE_PLAYERS")); return false; }
		}
	}
	else
	{
		// non-exact runtime data: remove any exact files
		// No player files
		pSaveGroup->Delete(C4CFN_PlayerInfos);
		pSaveGroup->Delete(C4CFN_SavePlayerInfos);
	}
	// done, success
	return true;
}

bool C4GameSave::SaveDesc(C4Group &hToGroup)
{
	// Unfortunately, there's no way to prealloc the buffer in an appropriate size
	std::string sBuffer;

	// Scenario title
	sBuffer += C4Game::Active().ScenarioTitle;
	sBuffer += "\n\n";

	// OK; each specializations has its own desc format
	WriteDesc(sBuffer);

	// Generate Filename
	std::string Lang(TextUntil(C4Config::Active().General.Language, ',').substr(0, 2));
	std::string sFilename = FormatString(C4CFN_ScenarioDesc,Lang.c_str());

	// Save to file
	return !!hToGroup.Add(sFilename.c_str(),sBuffer,false,true);
}

void C4GameSave::WriteDescLineFeed(std::string &sBuf)
{
	// paragraph end + cosmetics
	sBuf.append("\n\n");
}

void C4GameSave::WriteDescDate(std::string &sBuf, bool fRecord)
{
	// write local time/date
	time_t tTime; time(&tTime);
	struct tm *pLocalTime;
	pLocalTime=localtime(&tTime);
	sBuf += FormatString(LoadResStr(fRecord ? "IDS_DESC_DATEREC" : (C4Application::Instance().Network.isEnabled() ? "IDS_DESC_DATENET" : "IDS_DESC_DATE")),
	                  pLocalTime->tm_mday,
	                  pLocalTime->tm_mon+1,
	                  pLocalTime->tm_year+1900,
	                  pLocalTime->tm_hour,
	                  pLocalTime->tm_min);
	WriteDescLineFeed(sBuf);
}

void C4GameSave::WriteDescGameTime(std::string &sBuf)
{
	// Write game duration
	if (C4Game::Active().Time)
	{
		sBuf += FormatString(LoadResStr("IDS_DESC_DURATION"),
		                  C4Game::Active().Time/3600,(C4Game::Active().Time%3600)/60,C4Game::Active().Time%60);
		WriteDescLineFeed(sBuf);
	}
}

void C4GameSave::WriteDescEngine(std::string &sBuf)
{
	std::string ver = FormatString("%d.%d", (int)C4XVER1, (int)C4XVER2);
	sBuf += FormatString(LoadResStr("IDS_DESC_VERSION"), ver.c_str());
	WriteDescLineFeed(sBuf);
}

void C4GameSave::WriteDescLeague(std::string &sBuf, bool fLeague, const char *strLeagueName)
{
	if (fLeague)
	{
		sBuf += FormatString(LoadResStr("IDS_PRC_LEAGUE"), strLeagueName);
		WriteDescLineFeed(sBuf);
	}
}

void C4GameSave::WriteDescDefinitions(std::string &sBuf)
{
	// Definition specs
	if (!C4Game::Active().DefinitionFilenames.empty())
	{
		// Desc
		sBuf.append(LoadResStr("IDS_DESC_DEFSPECS"));
		// Get definition modules
		for (int cnt=0; std::optional<std::string> Def = GetModule(C4Game::Active().DefinitionFilenames,cnt); cnt++)
		{
			// Get exe relative path
			std::string sDefFilename = C4Config::Active().AtRelativePath(Def->c_str());
			// Append comma
			if (cnt>0) sBuf += ", ";
			// Apend to desc
			sBuf += sDefFilename;
		}
		// End of line
		WriteDescLineFeed(sBuf);
	}
}

void C4GameSave::WriteDescNetworkClients(std::string &sBuf)
{
	// Desc
	sBuf.append(LoadResStr("IDS_DESC_CLIENTS"));
	// Client names
	for (C4Network2Client *pClient=C4Application::Instance().Network.Clients.GetNextClient(nullptr); pClient; pClient=C4Application::Instance().Network.Clients.GetNextClient(pClient))
		{ sBuf.append(", ");  sBuf.append(pClient->getName()); }
	// End of line
	WriteDescLineFeed(sBuf);
}

void C4GameSave::WriteDescPlayers(std::string &sBuf, bool fByTeam, int32_t idTeam)
{
	// write out all players; only if they match the given team if specified
	C4PlayerInfo *pPlr; bool fAnyPlrWritten = false;
	for (int i = 0; (pPlr = C4Game::Active().PlayerInfos.GetPlayerInfoByIndex(i)); i++)
		if (pPlr->HasJoined() && !pPlr->IsRemoved() && !pPlr->IsInvisible())
		{
			if (fByTeam)
			{
				if (idTeam)
				{
					// match team
					if (pPlr->GetTeam() != idTeam) continue;
				}
				else
				{
					// must be in no known team
					if (C4Game::Active().Teams.GetTeamByID(pPlr->GetTeam())) continue;
				}
			}
			if (fAnyPlrWritten)
				sBuf.append(", ");
			else if (fByTeam && idTeam)
			{
				C4Team *pTeam = C4Game::Active().Teams.GetTeamByID(idTeam);
				if (pTeam) sBuf += FormatString("%s: ", pTeam->GetName());
			}
			sBuf.append(pPlr->GetName());
			fAnyPlrWritten = true;
		}
	if (fAnyPlrWritten) WriteDescLineFeed(sBuf);
}

void C4GameSave::WriteDescPlayers(std::string &sBuf)
{
	// New style using Game.PlayerInfos
	if (C4Game::Active().PlayerInfos.GetPlayerCount())
	{
		sBuf.append(LoadResStr("IDS_DESC_PLRS"));
		if (C4Game::Active().Teams.IsMultiTeams() && !C4Game::Active().Teams.IsAutoGenerateTeams())
		{
			// Teams defined: Print players sorted by teams
			WriteDescLineFeed(sBuf);
			C4Team *pTeam; int32_t i=0;
			while ((pTeam = C4Game::Active().Teams.GetTeamByIndex(i++)))
			{
				WriteDescPlayers(sBuf, true, pTeam->GetID());
			}
			// Finally, print out players outside known teams (those can only be achieved by script using SetPlayerTeam)
			WriteDescPlayers(sBuf, true, 0);
		}
		else
		{
			// No teams defined: Print all players that have ever joined
			WriteDescPlayers(sBuf, false, 0);
		}
	}
}

bool C4GameSave::Save(const char *szFilename)
{
	// close any previous
	Close();
	// create group
	C4Group *pLSaveGroup = new C4Group();
	if (!SaveCreateGroup(szFilename, *pLSaveGroup))
	{
		LogF(LoadResStr("IDS_ERR_SAVE_TARGETGRP"), szFilename ? szFilename : "nullptr!");
		delete pLSaveGroup;
		return false;
	}
	// save to it
	return Save(*pLSaveGroup, true);
}

bool C4GameSave::Save(C4Group &hToGroup, bool fKeepGroup)
{
	// close any previous
	Close();
	// set group
	pSaveGroup = &hToGroup; fOwnGroup = fKeepGroup;
	// PreSave-actions (virtual call)
	if (!OnSaving()) return false;
	// always save core
	if (!SaveCore()) { Log(LoadResStr("IDS_ERR_SAVE_CORE")); return false; }
	// cleanup group
	pSaveGroup->Delete(C4CFN_PlayerFiles);
	// remove: Title text, image and icon if specified
	if (!GetKeepTitle())
	{
		pSaveGroup->Delete(FormatString("%s.*",C4CFN_ScenarioTitle).c_str());
		pSaveGroup->Delete(C4CFN_ScenarioIcon);
		pSaveGroup->Delete(FormatString(C4CFN_ScenarioDesc,"*").c_str());
		pSaveGroup->Delete(C4CFN_Titles);
		pSaveGroup->Delete(C4CFN_Info);
	}
	// save additional runtime data
	if (GetSaveRuntimeData()) if (!SaveRuntimeData()) return false;
	// Desc
	if (GetSaveDesc())
		if (!SaveDesc(*pSaveGroup))
			Log(LoadResStr("IDS_ERR_SAVE_DESC"));  /* nofail */
	// save specialized components (virtual call)
	if (!SaveComponents()) return false;
	// done, success
	return true;
}

bool C4GameSave::Close()
{
	bool fSuccess = true;
	// any group open?
	if (pSaveGroup)
	{
		// sort group
		const char *szSortOrder = GetSortOrder();
		if (szSortOrder) pSaveGroup->Sort(szSortOrder);
		// close if owned group
		if (fOwnGroup)
		{
			fSuccess = !!pSaveGroup->Close();
			delete pSaveGroup;
			fOwnGroup = false;
		}
		pSaveGroup = nullptr;
	}
	return fSuccess;
}


// *** C4GameSaveSavegame

bool C4GameSaveSavegame::OnSaving()
{
	if (!C4Game::Active().IsRunning) return true;
	// synchronization to sync player files on all clients
	// this resets playing times and stores them in the players?
	// but doing so would be too late when the queue is executed!
	// TODO: remove it? (-> PeterW ;))
	if (C4Application::Instance().Network.isEnabled())
		C4Game::Active().Input.Add(CID_Synchronize, std::make_unique<C4ControlSynchronize>(true));
	else
		C4Game::Active().Players.SynchronizeLocalFiles();
	// OK; save now
	return true;
}

void C4GameSaveSavegame::AdjustCore(C4Scenario &rC4S)
{
	// Determine save game index from trailing number in group file name
	int iSaveGameIndex = GetTrailingNumber(GetFilenameOnly(pSaveGroup->GetFullName().c_str()));
	// Looks like a decent index: set numbered icon
	if (Inside(iSaveGameIndex, 1, 10))
		rC4S.Head.Icon = 2 + (iSaveGameIndex - 1);
	// Else: set normal script icon
	else
		rC4S.Head.Icon = 29;
}

bool C4GameSaveSavegame::SaveComponents()
{
	// special for savegames: save a screenshot
	if (!C4Game::Active().SaveGameTitle((*pSaveGroup)))
		Log(LoadResStr("IDS_ERR_SAVE_GAMETITLE")); /* nofail */
	// done, success
	return true;
}

bool C4GameSaveSavegame::WriteDesc(std::string &sBuf)
{
	// compose savegame desc
	WriteDescDate(sBuf);
	WriteDescGameTime(sBuf);
	WriteDescDefinitions(sBuf);
	if (C4Application::Instance().Network.isEnabled()) WriteDescNetworkClients(sBuf);
	WriteDescPlayers(sBuf);
	// done, success
	return true;
}


// *** C4GameSaveRecord

void C4GameSaveRecord::AdjustCore(C4Scenario &rC4S)
{
	// specific recording flags
	rC4S.Head.Replay=true;
	if (!rC4S.Head.Film) rC4S.Head.Film=C4SFilm_Normal; /* default to film */
	rC4S.Head.Icon=29;
	// default record title
	rC4S.Head.Title = strprintf("%03i %s [%d.%d]", iNum, C4Game::Active().ScenarioTitle.c_str(), (int)C4XVER1, (int)C4XVER2);
}

bool C4GameSaveRecord::SaveComponents()
{
	// special: records need player infos even if done initially
	if (fInitial) C4Game::Active().PlayerInfos.Save((*pSaveGroup), C4CFN_PlayerInfos);
	// for !fInitial, player infos will be saved as regular runtime data
	// done, success
	return true;
}

bool C4GameSaveRecord::WriteDesc(std::string &sBuf)
{
	// compose record desc
	WriteDescDate(sBuf, true);
	WriteDescGameTime(sBuf);
	WriteDescEngine(sBuf);
	WriteDescDefinitions(sBuf);
	WriteDescLeague(sBuf, fLeague, C4Game::Active().Parameters.League.c_str());
	if (C4Application::Instance().Network.isEnabled()) WriteDescNetworkClients(sBuf);
	WriteDescPlayers(sBuf);
	// done, success
	return true;
}


// *** C4GameSaveNetwork

void C4GameSaveNetwork::AdjustCore(C4Scenario &rC4S)
{
	// specific dynamic flags
	rC4S.Head.NetworkGame=true;
	rC4S.Head.NetworkRuntimeJoin = !fInitial;
}
