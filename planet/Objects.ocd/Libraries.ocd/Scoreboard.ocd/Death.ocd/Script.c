/*--
		Modular scoreboard: Deaths
		Author: Maikel

		This script can be included to create a death count column in the scoreboard.
		Make sure that the following functions return _inherited(...);
			* Initialize();
			* InitializePlayer(proplist player);
			* OnClonkDeath(object clonk, proplist killer);
			* RemovePlayer(proplist player);
--*/


local score_death_list; // Here the death count of all players is stored, access through plrid.

/*-- Callbacks --*/

// called by the scoreboard, assigns a symbol to the scoreboard field
// used by Scoreboard_Relaunch too
public func ScoreboardCondition(x)
{
	if (GetType(x) != C4V_Int) return x;
	
	if (x == -1) return Rule_KillLogs;
	return x;
}

protected func Initialize()
{
	// Make sure it is a list.
	score_death_list = [];
	// init scoreboard
	Scoreboard->Init(
		[{key = "deaths", title = Scoreboard_Death, sorted = true, desc = true, default = 0, priority = 75, conditional = Scoreboard_Death.ScoreboardCondition}]
		);
	return _inherited(...);
}

protected func InitializePlayer(proplist player_ref)
{
	var plr = player_ref.ID;
	var plrid = plr;
	// Create scoreboard entry for this player, will only do it once
	score_death_list[plrid] = 0;
	Scoreboard->NewPlayerEntry(plr);
	return _inherited(player_ref, ...);
}

protected func OnClonkDeath(object clonk, proplist killer)
{
	var plr = clonk->GetOwnerID();
	if (plr <= 0) return _inherited(clonk, killer, ...);
	var plrid = plr;
	// Modify scoreboard death count entry for this player.
	score_death_list[plrid]++;
	Scoreboard->SetPlayerData(plr, "deaths", score_death_list[plrid]);
	return _inherited(clonk, killer, ...);
}

protected func RemovePlayer(proplist player)
{
	return _inherited(player, ...);
}

/*-- Misc --*/

public func SetDeathCount(int plr)
{
	if (plr <= 0) return;
	var plrid = plr;
	score_death_list[plrid] = 0;
	Scoreboard->SetPlayerData(plr, "deaths", score_death_list[plrid]);
	return;
}

public func GetDeathCount(int plr)
{
	if (plr <= 0) return 0;
	var plrid = plr;
	return score_death_list[plrid];
}

local Name = "Scoreboard Deaths";
