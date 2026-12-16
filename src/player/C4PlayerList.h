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

#ifndef INC_C4PlayerList
#define INC_C4PlayerList

#include "control/C4PlayerInfo.h"

class C4GameObjects;
class C4PlayerHost;
class C4Landscape;
struct C4SimulationClock;

class C4PlayerList
{
public:
	struct World
	{
		C4GameObjects &objects;
		C4DefList &definitions;
		C4Landscape &landscape;
		C4Scenario &scenario;
		const C4SimulationClock &clock;
	};

private:
	friend class C4Player;
	World world;
	C4GameParameters &parameters;
	C4PlayerHost &host;

	int32_t FindNewOwner(const C4Player &leaving) const;
	void NotifyOwnedObjects(C4Player &leaving);
public:
	C4PlayerList(World world, C4GameParameters &parameters, C4PlayerHost &host);
	~C4PlayerList();

	C4Player *First;

	void Default();
	void Clear();
	void Execute();
	void DenumeratePointers();
	void ClearPointers(C4Object *pObj);
	int GetCount() const;
	int GetCount(C4PlayerType eType) const;
	int GetCountNotEliminated() const;
	int AverageScoreGain() const;
	C4Player *Get(int iPlayer) const;
	C4Player *GetByIndex(int iIndex) const;
	C4Player *GetByIndex(int iIndex, C4PlayerType eType) const;
	C4Player *GetByName(const char *szName, int iExcluding=NO_OWNER) const;
	C4Player *GetLocalByIndex(int iIndex) const;
	C4Player *GetAtClient(int iClient, int iIndex=0) const;
	C4Player *GetByInfoID(int iInfoID) const;
	C4Player *Join(const char *szFilename, bool fScenarioInit, int iAtClient, const char *szAtClientName, class C4PlayerInfo *pInfo, C4ValueNumbers *);
	bool FileInUse(const char *szFilename) const;
	void Evaluate();
	void SaveLocalPlayers();
	void RemoveForAbort(int localClient);
	bool Remove(int iPlayer, bool fDisconnected, bool fNoCalls);
	bool RemoveUnjoined(int32_t iPlayer); // remove player objects only
	bool Remove(C4Player *pPlr, bool fDisconnected, bool fNoCalls);
	bool MouseControlTaken() const;
	bool RemoveAtClient(int iClient, bool fDisconnect);
	bool Valid(int iPlayer) const;
	int GetPlayerTeam(int number) const;
	bool Hostile(int iPlayer1, int iPlayer2) const;
	bool HostilityDeclared(int iPlayer1, int iPlayer2) const; // check whether iPlayer1 treats iPlayer2 as hostile, but not vice versa!
	bool PositionTaken(int iPosition) const;
	bool SynchronizeLocalFiles(); // syncrhonize all local player files; resetting InGame times
	bool HasPlayerInTeamSelection(); // Return whether any player is in the pre-join team selection dialogue
protected:
	int GetFreeNumber() const;
	void RecheckPlayerSort(C4Player *pForPlayer);

	friend class C4Player;
};

int32_t ValidPlr(int32_t plr);
int32_t Hostile(int32_t plr1, int32_t plr2);
#endif
