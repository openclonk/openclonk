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

global func SetPlayerAccount(proplist player, int wealth)
{
	if (FindObject(Find_ID(Rule_TeamAccount)))
		for (var ally in GetPlayers())
			if (ally != player && !ally->Hostile(player))
				_inherited(ally, wealth, ...);
	return _inherited(player, wealth, ...);
}

protected func InitializePlayer(proplist player)
{
	for (var ally in GetPlayers())
		if (ally != player && !ally->Hostile(player))
		{
			ally->DoWealth(player->GetWealth());
			break;
		}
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
	MessageWindow(this.Description, GetPlayer(by_plr));
	return true;
}

/*-- Proplist --*/

local Name = "$Name$";
local Description = "$Description$";
local Visibility = VIS_Editor;
local EditorPlacementLimit = 1; // Rules are to be placed only once
