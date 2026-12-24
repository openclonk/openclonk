/*-- Melee --*/

#include Library_Goal

func MakeHostileToAll(int newplr, int team)
{
	// If the player is in a team, don't change hostility.
	if (team) return;

	// Otherwise, make all other players enemies.
	for (var i = 0; i < GetPlayerCount(); i++)
	{
		var plr = GetPlayerIDByIndex(i);
		if (plr == newplr) continue;
		
		SetHostility(newplr, plr, true, true);
		SetHostility(plr, newplr, true, true);
	}
}

protected func InitializePlayer(proplist player, int x, int y, proplist team_ref)
{
	var newplr = player.ID;
	var team = (team_ref && team_ref.ID) ?? 0;
	MakeHostileToAll(newplr, team);
	return inherited(player, x, y, team_ref, ...);
}

private func CheckTeamHostile(int plr1, int plr2)
{
	var team1 = ((GetPlayer(plr1) && GetPlayer(plr1)->GetTeamID()) ?? 0);
	if (team1 != ((GetPlayer(plr2) && GetPlayer(plr2)->GetTeamID()) ?? 0))
		return true;
	if (team1)
		return false;
	return Hostile(plr1, plr2);
}

public func IsFulfilled()
{
	// If Teams.txt-Teams still need to be chosen, the goal cannot be fulfilled.
	if (((GetPlayerByIndex() && GetPlayerByIndex()->GetTeamID()) ?? 0) == -1) return;

	for (var i = 0; i < GetPlayerCount(); i++)
	{
		var plr = GetPlayerIDByIndex(i);
		// Compare with other players.
		for (var j = i + 1; j < GetPlayerCount(); j++)
		{
			var plr2cmp = GetPlayerIDByIndex(j);
			// Still enemy players out there?
			if (CheckTeamHostile(plr, plr2cmp) ) return false;
		}
	}
	
	// No enemy players, goal fulfilled.
	return true;
}

public func GetDescription(int plr)
{
	// Count enemy players.
	var hostile_count;
	for (var i = 0; i < GetPlayerCount(); i++)
	{
		var byplr = GetPlayerIDByIndex(i);
		if (byplr == plr)
			continue;
		if (Hostile(byplr, plr) )
			hostile_count++;
	}
	
	var message;
	
	// Output
	if (!hostile_count)
		message = "$MsgGoalFulfilled$";
	else
		message = Format("$MsgGoalUnfulfilled$", hostile_count);
	return message;
}

public func Activate(int byplr)
{
	// Count enemy players.
	var hostile_count;
	for (var i = 0; i < GetPlayerCount(); i++)
	{
		var plr = GetPlayerIDByIndex(i);
		if (plr == byplr)
			continue;
		if (Hostile(plr, byplr) )
			hostile_count++;
	}
	
	// Output
	if (!hostile_count)
		MessageWindow("$MsgGoalFulfilled$", GetPlayer(byplr));
	else
		MessageWindow(Format("$MsgGoalUnfulfilled$", hostile_count), GetPlayer(byplr));
	return;
}

public func GetShortDescription(int plr)
{
	return ""; // TODO
}

local Name = "$Name$";
