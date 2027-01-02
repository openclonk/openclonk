/*--
		Modular scoreboard: Relaunches
		Author: Maikel

		This script can be included to create a relaunch count column in the scoreboard.
		Make sure that the following functions return _inherited(...);
			* Initialize();
			* InitializePlayer(proplist player);
			* OnClonkDeath(object clonk, proplist killer);
			* RemovePlayer(proplist player);
--*/

/*-- Callbacks --*/

protected func Initialize()
{
	// init scoreboard
	// init scoreboard, uses the condition of Scoreboard_Deaths too
	if (GetRelaunchRule()->HasUnlimitedRelaunches()) return;
    Scoreboard->Init(
		[{key = "relaunches", title = Scoreboard_Relaunch, sorted = true, desc = true, default = "", priority = 75, conditional = Scoreboard_Death.ScoreboardCondition}]
		);
	return _inherited(...);
}

protected func InitializePlayer(proplist player)
{
	if (GetRelaunchRule()->HasUnlimitedRelaunches())
		return;
	Scoreboard->NewPlayerEntry(player.ID);
	Scoreboard->SetPlayerData(player.ID, "relaunches", GetRelaunchRule()->GetPlayerRelaunchCount(player));
	return _inherited(player, ...);
}

protected func OnClonkDeath(object clonk, proplist killer)
{
	var player = clonk->GetOwner();
	if (!player) return _inherited(clonk, killer, ...);
	if (GetRelaunchRule()->HasUnlimitedRelaunches())
		return;
	Scoreboard->SetPlayerData(player.ID, "relaunches", GetRelaunchRule()->GetPlayerRelaunchCount(player));
	return _inherited(clonk, killer, ...);
}

protected func OnPlayerRelaunchCountChanged(proplist player)
{
    if (GetRelaunchRule()->HasUnlimitedRelaunches()) return;
	Scoreboard->SetPlayerData(player.ID, "relaunches", GetRelaunchRule()->GetPlayerRelaunchCount(player));
	return _inherited(player, ...);
}


protected func RemovePlayer(proplist player)
{
	return _inherited(player, ...);
}

/*-- Misc --*/



local Name = "Scoreboard Relaunches";
