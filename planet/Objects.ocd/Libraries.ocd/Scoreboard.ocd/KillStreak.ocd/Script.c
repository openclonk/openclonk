/*--
		Modular scoreboard: Kill streaks
		Author: Maikel

		This script can be included to create a kill streak count column in the scoreboard.
		Make sure that the following functions return _inherited(...);
			* Initialize();
			* InitializePlayer(int plr);
			* OnClonkDeath(object clonk, int killer);
			* RemovePlayer(int plr);
--*/


local score_killstreak_list; // Here the kill streak count of all players is stored, access through plrid.

/*-- Callbacks --*/

protected func Initialize()
{
	// Make sure it is a list.
	score_killstreak_list = [];
	// init scoreboard
	Scoreboard->Init(
		[{key = "killstreaks", title = Scoreboard_KillStreak, sorted = true, desc = true, default = "", priority = 20}]
		);
	return _inherited(...);
}

protected func InitializePlayer(proplist player_ref)
{
	var plr = player_ref.ID;
	var plrid = plr;
	// make scoreboard entry for player
	score_killstreak_list[plrid] = 0;
	Scoreboard->NewPlayerEntry(plr);
	return _inherited(player_ref, ...);
}

protected func OnClonkDeath(object clonk, int killer)
{
	var plr = clonk->GetOwnerID();
	var plrid = plr;
	var killerid = killer;
	// reset scoreboard kill streak count entry for killed player.
	if (plrid > 0)
	{
		score_killstreak_list[plrid] = 0;
		Scoreboard->SetPlayerData(plr, "killstreaks", nil);
	}
	// Only if killer exists and has not committed suicide.
	var killer_player = GetPlayer(killer);
	if (plr == killer || !killer_player || !killer_player->GetName())
		return _inherited(clonk, killer, ...);
	// Only if killer and victim are on different teams.
	var victim = GetPlayer(plr);
	var killer_team = killer_player->GetTeamID();
	if (killer_team && victim && killer_team == victim->GetTeamID())
		return _inherited(clonk, killer, ...);
	// Modify scoreboard kill streak count entry for killer.
	score_killstreak_list[killerid]++;
	Scoreboard->SetPlayerData(killer, "killstreaks", score_killstreak_list[killerid]);
	return _inherited(clonk, killer, ...);
}

protected func RemovePlayer(proplist player)
{
	return _inherited(player, ...);
}

/*-- Misc --*/

public func SetKillStreakCount(int plr, int value)
{
	if (plr <= 0) return;
	var plrid = plr;
	score_killstreak_list[plrid] = value;
	Scoreboard->SetPlayerData(plr, "killstreaks", score_killstreak_list[plrid]);
	return;
}

public func GetKillStreakCount(int plr)
{
	if (plr <= 0) return 0;
	var plrid = plr;
	return score_killstreak_list[plrid];
}

public func DoKillStreakCount(int plr, int value)
{
	if (plr <= 0) return;
	var plrid = plr;
	score_killstreak_list[plrid] += value;
	Scoreboard->SetPlayerData(plr, "killstreaks", score_killstreak_list[plrid]);
	return;
}

local Name = "Scoreboard Kill streaks";
