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

/* Dynamic list to hold runtime player data */

#include "C4Include.h"
#include "game/C4GameScript.h"
#include "game/C4Game.h"
#include "game/C4PlayerHost.h"
#include "control/C4GameParameters.h"
#include "c4group/C4Language.h"
#include "player/C4PlayerList.h"

#include "object/C4Def.h"
#include "object/C4GameObjects.h"
#include "object/C4Object.h"
#include "player/C4Player.h"

C4PlayerList::C4PlayerList(World world, C4GameParameters &parameters, C4PlayerHost &host)
	: world(world), parameters(parameters), host(host)
{
	Default();
}

C4PlayerList::~C4PlayerList()
{
	Clear();
}

void C4PlayerList::Default()
{
	First=nullptr;
}

void C4PlayerList::Clear()
{
	C4Player *pPlr;
	while ((pPlr = First))
		{ First = pPlr->Next; delete pPlr; }
	First = nullptr;
}

void C4PlayerList::Execute()
{
	for (auto *player = First; player; player = player->Next)
		player->Execute();

	// Retire at most one player per tick, after everyone has executed.
	for (auto *player = First; player; player = player->Next)
	{
		if (!player->Eliminated || player->RetireDelay) continue;
		if (!player->Evaluated)
		{
			player->Evaluate();
			if (!host.IsControlReplay() && player->GetType() != C4PT_Script)
				player->Save();
		}
		Remove(player, false, false);
		break;
	}
}

void C4PlayerList::ClearPointers(C4Object *pObj)
{
	for (C4Player *pPlr=First; pPlr; pPlr=pPlr->Next)
		pPlr->ClearPointers(pObj, false);
}

bool C4PlayerList::Valid(int iPlayer) const
{
	return Get(iPlayer) != nullptr;
}

int C4PlayerList::GetPlayerTeam(int number) const
{
	auto *player = Get(number);
	if (!player) return 0;
	if (auto *team = parameters.Teams.GetTeamByPlayerID(player->ID)) return team->GetID();
	return player->IsChosingTeam() ? -1 : 0;
}

bool C4PlayerList::Hostile(int iPlayer1, int iPlayer2) const
{
	C4Player *pPlr1=Get(iPlayer1);
	C4Player *pPlr2=Get(iPlayer2);
	if (!pPlr1 || !pPlr2) return false;
	if (pPlr1->Number==pPlr2->Number) return false;
	if ( pPlr1->IsHostileTowards(pPlr2)
	     || pPlr2->IsHostileTowards(pPlr1) )
		return true;
	return false;
}

bool C4PlayerList::HostilityDeclared(int iPlayer1, int iPlayer2) const
{
	// check one-way-hostility
	C4Player *pPlr1=Get(iPlayer1);
	C4Player *pPlr2=Get(iPlayer2);
	if (!pPlr1 || !pPlr2) return false;
	if (pPlr1->Number==pPlr2->Number) return false;
	if ( pPlr1->IsHostileTowards(pPlr2))
		return true;
	return false;
}

bool C4PlayerList::PositionTaken(int iPosition) const
{
	for (C4Player *pPlr=First; pPlr; pPlr=pPlr->Next)
		if (pPlr->Position==iPosition)
			return true;
	return false;
}

C4Player* C4PlayerList::Get(int iNumber) const
{
	for (C4Player *pPlr=First; pPlr; pPlr=pPlr->Next)
		if (pPlr->Number==iNumber)
			return pPlr;
	return nullptr;
}

C4Player* C4PlayerList::GetByIndex(int iIndex) const
{
	for (C4Player *pPlr=First; pPlr; pPlr=pPlr->Next)
		if (!iIndex--)
			return pPlr;
	return nullptr;
}

C4Player* C4PlayerList::GetByIndex(int iIndex, C4PlayerType eType) const
{
	for (C4Player *pPlr=First; pPlr; pPlr=pPlr->Next)
		if (pPlr->GetType() == eType)
			if (!iIndex--)
				return pPlr;
	return nullptr;
}

C4Player *C4PlayerList::GetByInfoID(int iInfoID) const
{
	for (C4Player *pPlr=First; pPlr; pPlr=pPlr->Next)
		if (pPlr->ID == iInfoID) return pPlr;
	return nullptr;
}

int C4PlayerList::GetCount() const
{
	int iCount = 0;
	for (C4Player *pPlr=First; pPlr; pPlr=pPlr->Next)
		iCount++;
	return iCount;
}

int C4PlayerList::GetCount(C4PlayerType eType) const
{
	int iCount = 0;
	for (C4Player *pPlr=First; pPlr; pPlr=pPlr->Next)
		if (pPlr->GetType() == eType)
			iCount++;
	return iCount;
}

int C4PlayerList::GetFreeNumber() const
{
	int iNumber=-1;
	bool fFree;
	do
	{
		iNumber++; fFree=true;
		for (C4Player *pPlr=First; pPlr; pPlr=pPlr->Next)
			if (pPlr->Number==iNumber)
				fFree=false;
	}
	while (!fFree);
	return iNumber;
}

int32_t C4PlayerList::FindNewOwner(const C4Player &leaving) const
{
	if (leaving.Team)
	{
		if (auto *team = parameters.Teams.GetTeamByID(leaving.Team))
			for (int32_t i = 0; i < team->GetPlayerCount(); ++i)
			{
				const auto id = team->GetIndexedPlayer(i);
				if (!id || id == leaving.ID) continue;
				auto *info = parameters.PlayerInfos.GetPlayerInfoByID(id);
				if (!info || !info->IsJoined()) continue;
				if (info->GetInGameNumber() != NO_OWNER) return info->GetInGameNumber();
				break;
			}
	}

	// Without a teammate, the last eligible ally in roster order wins.
	int32_t owner = NO_OWNER;
	for (C4Player *other = First; other; other = other->Next)
		if (other != &leaving && !other->Eliminated && !Hostile(other->Number, leaving.Number))
			owner = other->Number;
	return owner;
}

void C4PlayerList::NotifyOwnedObjects(C4Player &leaving)
{
	const int32_t owner = FindNewOwner(leaving);
	for (C4ObjectList *list : world.objects.AllLists())
	{
		for (C4Object *obj : *list)
		{
			if (!obj->Status || obj->Owner != leaving.Number) continue;
			if (auto *callback = obj->GetFunc(PSF_OnOwnerRemoved))
			{
				C4AulParSet pars(owner);
				callback->Exec(obj, &pars);
			}
			// Crew removal happens after unlinking for relaunch scripts.
			// StaticBack includes internal objects such as team accounts.
			else if (!leaving.Crew.IsContained(obj) && !(obj->Category & C4D_StaticBack))
				obj->SetOwner(owner, *this);
		}
	}
}

bool C4PlayerList::Remove(int iPlayer, bool fDisconnect, bool fNoCalls)
{
	return Remove(Get(iPlayer), fDisconnect, fNoCalls);
}

bool C4PlayerList::RemoveUnjoined(int32_t iPlayer)
{
	// Savegame resume missing player: Remove player objects only
	for (C4Object *pObj : world.objects)
		if (pObj->Status)
			if (pObj->IsPlayerObject(iPlayer))
				pObj->AssignRemoval(true);
	return true;
}

bool C4PlayerList::Remove(C4Player *pPlr, bool fDisconnect, bool fNoCalls)
{
	if (!pPlr) return false;

	// inform script
	if (!fNoCalls)
		world.objects.GRBroadcast(PSF_RemovePlayer, &C4AulParSet(pPlr->Number, pPlr->Team));

	// Transfer ownership of other objects to team members
	if (!fNoCalls) NotifyOwnedObjects(*pPlr);

	// NET2: update player info list
	if (pPlr->ID)
	{
		C4PlayerInfo *pInfo = parameters.PlayerInfos.GetPlayerInfoByID(pPlr->ID);
		if (pInfo)
		{
			pInfo->SetRemoved(world.clock.FrameCounter);
			if (fDisconnect)
				pInfo->SetDisconnected();
		}
		// if player wasn't evaluated, store round results anyway
		if (!pPlr->Evaluated) host.EvaluatePlayer(*pPlr);
	}

	C4Player *pPrev=First;
	while (pPrev && pPrev->Next!=pPlr) pPrev=pPrev->Next;
	if (pPrev) pPrev->Next=pPlr->Next;
	else First=pPlr->Next;
	host.PlayerUnlinked(pPlr->ID);

	// Remove eliminated crew
	if (!fNoCalls) pPlr->RemoveCrewObjects();

	// Clear object info pointers
	pPlr->CrewInfoList.DetachFromObjects(world.objects);

	// Clear viewports
	host.CloseViewports(pPlr->Number, fNoCalls);

	// Remove player
	delete pPlr;

	// Validate object owners
	world.objects.ValidateOwners(*this);

	// Update console
	host.RefreshMenus();
	return true;
}

C4Player* C4PlayerList::Join(const char *szFilename, bool fScenarioInit, int iAtClient, const char *szAtClientName, C4PlayerInfo *pInfo, C4ValueNumbers * numbers)
{
	assert(pInfo);
	assert(fScenarioInit || numbers);

	// safeties
	if (szFilename && !*szFilename) szFilename = nullptr;

	// Log
	host.LogJoin(pInfo->GetName(), fScenarioInit);

	// The player limit also applies to replays.
	if (GetCount() + 1 > parameters.MaxPlayers)
	{
		host.LogJoinFailure(C4PlayerHost::JoinFailure::Full, parameters.MaxPlayers);
		return nullptr;
	}
	if (szFilename && FileInUse(szFilename))
	{
		host.LogJoinFailure(C4PlayerHost::JoinFailure::FileInUse, parameters.MaxPlayers);
		return nullptr;
	}

	// Create
	C4Player *pPlr = new C4Player(*this);

	// Append to player list
	C4Player *pLast=First;
	while (pLast && pLast->Next) pLast=pLast->Next;
	if (pLast) pLast->Next=pPlr; else First = pPlr;

	// Init
	if (!pPlr->Init(GetFreeNumber(),iAtClient,szAtClientName,szFilename,fScenarioInit,pInfo, numbers))
	{
		Remove(pPlr, false, false);
		host.LogJoinFailure(C4PlayerHost::JoinFailure::Initialization, parameters.MaxPlayers);
		return nullptr;
	}

	// Done
	return pPlr;
}

// Join players (via network/ctrl queue)
void SetClientPrefix(std::string &sFilename, const char *szClient)
{
	// Compose prefix
	std::string sPrefix(szClient ? szClient : "");
	sPrefix += '-';
	// Prefix already set?
	size_t iNamePos = GetFilename(sFilename.c_str()) - sFilename.c_str();
	if (EqualsNoCase(std::string_view(sFilename).substr(iNamePos, sPrefix.size()), sPrefix)) return;
	// Insert prefix
	sFilename.insert(iNamePos, sPrefix);
}

void C4PlayerList::SaveLocalPlayers()
{
	for (auto *player = First; player; player = player->Next)
		if (player->LocalControl && player->GetType() != C4PT_Script && !player->Save())
			return;
}

void C4PlayerList::Evaluate()
{
	for (auto *player = First; player; player = player->Next)
		player->Evaluate();
}

int C4PlayerList::AverageScoreGain() const
{
	int iResult=0;
	if (First)
	{
		for (C4Player *pPlr=First; pPlr; pPlr=pPlr->Next)
			iResult+=std::max<int32_t>(pPlr->CurrentScore-pPlr->InitialScore,0);
		iResult/=GetCount();
	}
	return iResult;
}

C4Player* C4PlayerList::GetByName(const char *szName, int iExcluding) const
{
	for (C4Player *pPlr=First; pPlr; pPlr=pPlr->Next)
		if (SEqual(pPlr->GetName(),szName))
			if (pPlr->Number!=iExcluding)
				return pPlr;
	return nullptr;
}

bool C4PlayerList::FileInUse(const char *szFilename) const
{
	// Check original player files
	C4Player *cPlr=First;
	for (; cPlr; cPlr=cPlr->Next)
		if (ItemIdentical(cPlr->Filename.c_str(),szFilename))
			return true;
	// Compare to any network path player files with prefix (hack)
	if (host.NetworkEnabled())
	{
		std::string szWithPrefix(GetFilename(szFilename));
		SetClientPrefix(szWithPrefix, parameters.Clients.getLocalName());
		for (cPlr=First; cPlr; cPlr=cPlr->Next)
			if (EqualsNoCase(GetFilename(cPlr->Filename.c_str()),szWithPrefix))
				return true;
	}
	// Not in use
	return false;
}

C4Player* C4PlayerList::GetLocalByIndex(int iIndex) const
{
	int cindex=0;
	for (C4Player *pPlr=First; pPlr; pPlr=pPlr->Next)
		if (pPlr->LocalControl)
		{
			if (cindex==iIndex) return pPlr;
			cindex++;
		}
	return nullptr;
}

bool C4PlayerList::RemoveAtClient(int iClient, bool fDisconnect)
{
	C4Player *pPlr;
	// Get players
	while ((pPlr = GetAtClient(iClient)))
	{
		// Log
		Log(FormatString(LoadResStr("IDS_PRC_REMOVEPLR"),pPlr->GetName()).c_str());
		// Remove
		Remove(pPlr, fDisconnect, false);
	}
	return true;
}

C4Player* C4PlayerList::GetAtClient(int iClient, int iIndex) const
{
	int cindex=0;
	for (C4Player *pPlr=First; pPlr; pPlr=pPlr->Next)
		if (pPlr->AtClient == iClient)
		{
			if (cindex==iIndex) return pPlr;
			cindex++;
		}
	return nullptr;
}

void C4PlayerList::RemoveForAbort(int localClient)
{
	// Remove locally controlled players first, then the remaining remote
	// players. A script player on this client may have no local control.
	auto disconnect = [this](C4Player *player)
	{
		LogF(LoadResStr("IDS_PRC_REMOVEPLR"), player->GetName());
		Remove(player, true, true);
	};
	while (auto *player = GetLocalByIndex(0)) disconnect(player);
	// Removal can run callbacks. Scan the current list after each removal.
	while (true)
	{
		auto *player = First;
		while (player && player->AtClient == localClient) player = player->Next;
		if (!player) break;
		disconnect(player);
	}
}

void C4PlayerList::DenumeratePointers()
{
	for (C4Player *pPlr=First; pPlr; pPlr=pPlr->Next)
		pPlr->DenumeratePointers();
}

bool C4PlayerList::MouseControlTaken() const
{
	for (C4Player *pPlr=First; pPlr; pPlr=pPlr->Next)
		if (pPlr->MouseControl)
			if (pPlr->LocalControl)
				return true;
	return false;
}

int C4PlayerList::GetCountNotEliminated() const
{
	int iCount = 0;
	for (C4Player *pPlr=First; pPlr; pPlr=pPlr->Next)
		if (!pPlr->Eliminated)
			iCount++;
	return iCount;
}

bool C4PlayerList::SynchronizeLocalFiles()
{
	// message
	Log(LoadResStr("IDS_PRC_SYNCPLRS"));
	bool fSuccess = true;
	// check all players
	for (C4Player *pPlr=First; pPlr; pPlr=pPlr->Next)
		// eliminated players will be saved soon, anyway
		if (!pPlr->Eliminated)
			if (!pPlr->LocalSync()) fSuccess = false;
	// done
	return fSuccess;
}

bool C4PlayerList::HasPlayerInTeamSelection()
{
	for (C4Player *pPlr = First; pPlr; pPlr = pPlr->Next)
		if (pPlr->IsChosingTeam())
			return true;
	return false;
}

void C4PlayerList::RecheckPlayerSort(C4Player *pForPlayer)
{
	if (!pForPlayer || !First) return;
	int iNumber = pForPlayer->Number;
	// get entry that should be the previous
	// (use '<=' to run past pForPlayer itself)
	C4Player *pPrev = First;
	while (pPrev->Next && pPrev->Next->Number <= iNumber)
		pPrev=pPrev->Next;
	// if it's correctly sorted, pPrev should point to pForPlayer itself
	if (pPrev == pForPlayer) return;
	// otherwise, pPrev points to the entry that should be the new previous
	// or to First if pForPlayer should be the head entry
	// re-link it there
	// first remove from old link pos
	C4Player **pOldLink = &First;
	while (*pOldLink && *pOldLink != pForPlayer) pOldLink = &((*pOldLink)->Next);
	if (*pOldLink) *pOldLink = pForPlayer->Next;
	// then link into new
	if (pPrev == First && pPrev->Number > iNumber)
	{
		// at head
		pForPlayer->Next = pPrev;
		First = pForPlayer;
	}
	else
	{
		// after prev
		pForPlayer->Next = pPrev->Next;
		pPrev->Next = pForPlayer;
	}
}

int32_t ValidPlr(int32_t plr)
{
	return C4Game::Active().Players.Valid(plr);
}

int32_t Hostile(int32_t plr1, int32_t plr2)
{
	return C4Game::Active().Players.Hostile(plr1,plr2);
}

