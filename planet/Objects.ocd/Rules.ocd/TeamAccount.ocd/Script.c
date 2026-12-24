/**
	Team account
	Allied players share a common account.
	
	@author Maikel
*/


protected func Initialize()
{
	// Under no circumstance there may by multiple copies of this rule.
	if (ObjectCount(Find_ID(Rule_TeamAccount)) > 1)
		return RemoveObject();
	return;
}

// Only SetWealth needs to be overloaded, DoWealth just uses that.
global func SetWealth(int plr, int wealth)
{
	// Only if team account rule is activated.
	if (!FindObject(Find_ID(Rule_TeamAccount)))
		return _inherited(plr, wealth, ...);
		
	// Only for valid players.
	var player = GetPlayer(plr);
	if (!player || !player->GetName())
		return _inherited(plr, wealth, ...);
		
	// Also set wealth of all allies.
	for (var i = 0; i < GetPlayerCount(); i++)
	{
		var to_plr = GetPlayerIDByIndex(i);
		if (to_plr != plr && !Hostile(to_plr, plr))
			_inherited(to_plr, wealth, ...);
	}

	return _inherited(plr, wealth, ...);
}

protected func InitializePlayer(proplist player)
{
	var plr = player.ID;
	// Find an ally and add this wealth.
	for (var i = 0; i < GetPlayerCount(); i++)
	{
		var to_plr = GetPlayerIDByIndex(i);
		if (to_plr != plr && !Hostile(to_plr, plr))
		{
			DoWealth(to_plr, player->GetWealth());
			break;
		}
	}	
	return;
}

protected func RemovePlayer(proplist player)
{
	// Nothing should happen here.
	return;
}

protected func OnTeamSwitch(proplist player_ref, proplist new_team_ref, proplist old_team_ref)
{
	var player = player_ref.ID;
	// Remove player from old team, i.e. substract his fair share.
	var count = 0;
	for (var i = 0; i < GetPlayerCount(); i++)
	{
		if (!Hostile(player, GetPlayerIDByIndex(i)))
			count++;		
	}
	//var share = player_ref->GetWealth() / count;

	// Add player to new team, i.e. add his wealth.
	// TODO Implement
	return;
}

protected func OnHostilityChange(proplist plr, proplist plr2, bool hostility, bool old_hostility)
{
	// TODO: Implement
	return;
}

public func Activate(int by_plr)
{
	MessageWindow(this.Description, by_plr);
	return true;
}

/*-- Proplist --*/

local Name = "$Name$";
local Description = "$Description$";
local Visibility = VIS_Editor;
local EditorPlacementLimit = 1; // Rules are to be placed only once
