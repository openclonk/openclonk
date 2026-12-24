/*--
		Last Man Standing
		Author: Maikel
	
		Premade goal for simple melees with relaunches.
		Callbacks made to scenario script:
			* KillsToRelaunch() should return how many kills will earn the player an extra relaunch.
--*/

// Based on the regular melee goal.
#include Goal_Melee

// Include modular scoreboard columns, notice the reverse order.
#include Scoreboard_KillStreak
#include Scoreboard_Kill
#include Scoreboard_Relaunch

// Some rule default values
local DefaultKillsToRelaunch = 4; // Number of kills one needs to make before gaining a relaunch.
local ShowBoardTime = 5; // Duration in seconds the scoreboard will be shown to a player on an event.

protected func Initialize()
{
	// Create melee goal if there isn't any.
	//if (!ObjectCount(Find_ID(Goal_Melee)))
	//	CreateObject(Goal_Melee, 0, 0, NO_OWNER);
	return _inherited(...);
}

/*-- Scenario callbacks --*/

private func KillsToRelaunch()
{
	var kills_to_relaunch = GameCall("KillsToRelaunch");
	if (kills_to_relaunch != nil)
		return kills_to_relaunch;
	return DefaultKillsToRelaunch;
}

/*-- Player section --*/

protected func InitializePlayer(proplist player)
{
	_inherited(player, ...);
}

protected func OnClonkDeath(object clonk, int killer)
{
	var plr = clonk->GetOwnerID();
	_inherited(clonk, killer, ...);
	// the kill logs rule cares about logging the respawn
	// ..
	
	// Kill bonus: 1 extra relaunch per KillsToRelaunch kills.
	// Only if killer exists and has not committed suicide.
	var killer_player = GetPlayer(killer);
	if (plr != killer && killer_player && killer_player->GetName())
	{
		// Only if killer and victim are on different teams.
		var victim = GetPlayer(plr);
		var killer_team = killer_player->GetTeamID();
		if (!(killer_team && victim && killer_team == victim->GetTeamID()))
			if (KillsToRelaunch() && !(GetKillCount(killer) % KillsToRelaunch()) && GetKillCount(killer))
			{
				GetRelaunchRule()->DoPlayerRelaunchCount(killer, 1);
				Log("$MsgRelaunchGained$", killer_player->GetName());
			}
	}

	// Show scoreboard for a while.
	var recipient = GetPlayer(plr);
	if (recipient && DoScoreboardShow(1, recipient))
		Schedule(this, Format("DoScoreboardShow(-1, %d)", recipient.ID), 35 * ShowBoardTime);
	return;
}
protected func RemovePlayer(proplist player)
{
	return _inherited(player, ...);
}


local Name = "$Name$";
