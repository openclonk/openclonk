/**
	Player.c
	Player and team related functions.
	
	@author timi, Maikel, Joern, Zapper, Randrian
*/

static const Player = new PlayerKnowledge
{
	// _Player contains all the scripting functions for players
	// Player is the prototype for all players and can be expanded
	// with data or functions.

	// Functions
	GetName = Global.GetName,  // No need to redefine this in the engine

	// Returns the name of a player, including color markup using the player color.
	// documented in /docs/sdk/script/fn
	GetTaggedName = func ()
	{
		var player_name = this->GetName();
		if (!player_name)
		{
			return;
		}
		var player_color = MakeColorReadable(this->GetColor());
		var tagged_player_name = Format("<c %x>%s</c>", player_color, player_name);
		return tagged_player_name;
	},

	SetWealth = func (int value) { return Global->SetWealth(this.ID, value); },
	SetPersonalWealth = func (int value)
	{
		value = BoundBy(value, 0, 1000000000);
		if (value == this->GetWealth()) return true;
		this.Data.Wealth = value;
		GameCallEx("OnWealthChanged", this.ID);
		return true;
	},

	GetWealth = func ()
	{
		return this.Data.Wealth ?? 0;
	},

	// Adds value to the account of iPlayer.
	// documented in /docs/sdk/script/fn
	DoWealth = func (int value)
	{
		return this->SetWealth(value + this->GetWealth());
	},
	GetTeam = func () { return GetTeamByID(this->GetTeamID()); },
	IsChoosingTeam = func () { return this->GetTeamID() == -1; },
	SetZoom = func (int zoom, int precision, int flags) { return SetPlayerZoom(this.ID, zoom, precision, flags); },
	SetZoomByViewRange = func (int width, int height, int flags) { return SetPlayerZoomByViewRange(this.ID, width, height, flags); },
	SetViewOffset = func (int x, int y) { return Global->SetViewOffset(this.ID, x, y); },
	SetFilmView = func () { return Global->SetFilmView(this.ID); },
	PlayRumble = func (int strength, int length) { return Global->PlayRumble(this.ID, strength, length); },
	StopRumble = func () { return Global->StopRumble(this.ID); },
	GainScenarioAchievement = func (string name, int value, string scenario) { return Global->GainScenarioAchievement(name, value, this.ID, scenario); },
	Hostile = func (proplist other, bool one_way) { return other && Global->Hostile(this.ID, other.ID, one_way); },
	SetHostility = func (proplist other, bool hostile, bool silent, bool no_calls)
	{
		return other && Global->SetHostility(this.ID, other.ID, hostile, silent, no_calls);
	},
};

// Returns the player matching player_name, or nil if there is no such player. (written by timi for CR/CE/CP)
// documented in /docs/sdk/script/fn
global func GetPlayerByName(string player_name)
{
	// Loop through all players.
	var i = GetPlayerCount();
	while (i--)
	{
		var player = GetPlayerIDByIndex(i);
		// Does the player's name match the one searched for?
		if (WildcardMatch(GetPlayer(player)->GetName(), player_name))
		{
			// Return the matching player.
			return GetPlayer(player);
		}
	}
	// There is no player with that name.
	return nil;
}

// Returns the team matching team_name, or nil if there is no such team.
global func GetTeamByName(string team_name)
{
	// Loop through all teams.
	var i = GetTeamCount();
	while (i--)
	{
		var team = GetTeamIDByIndex(i);
		// Does the team's name match the one searched for?
		if (WildcardMatch(GetTeamName(team), team_name))
		{
			// Return the matching team.
			return GetTeamByID(team);
		}
	}
	// There is no team with that name.
	return nil;
}

global func GetTaggedPlayerName(int player_id)
{
	var player = GetPlayer(player_id);
	if (player) return player->GetTaggedName();
}

// Returns the name of a team, including color markup using the team color.
global func GetTaggedTeamName(int team)
{
	var team_name = GetTeamName(team);
	if (!team_name)
	{
		return;
	}
	var team_color = MakeColorReadable(GetTeamColor(team));
	var tagged_team_name = Format("<c %x>%s</c>", team_color, team_name);
	return tagged_team_name;
}

// Brightens dark colors, to be readable on dark backgrounds.
global func MakeColorReadable(int color)
{
	// Determine alpha. Not needed at the moment
	//var a = ((color >> 24 & 255) << 24);
	// Strip alpha.
	color = color & 16777215;
	// Calculate brightness: 50% red, 87% green, 27% blue (Max 164 * 255).
	var r = (color >> 16 & 255), g = (color >> 8 & 255), b = (color & 255);
	var lightness = r * 50 + g * 87 + b * 27;
	// Above 55 / 164 (*255) is okay.
	if (lightness < 14025)
	{
		// Brighten up.
		var inc = (14025 - lightness) / 164;
		color = (Min(r + inc, 255) << 16) | (Min(g + inc, 255) << 8) | (Min(b + inc, 255));
		
	}
	// Add alpha. not needed at the moment.
	// color = color | a;
	return color;
}

// Returns the number of players in the specified team.
global func GetPlayerInTeamCount(int team)
{
	var count = 0;
	for (var index = 0; index < GetPlayerCount(); index++)
	{
		if (GetPlayerByIndex(index)->GetTeamID() == team)
		{
			count++;
		}
	}
	return count;
}

// Returns an array of player numbers of players of the specified type and in the specified team.
// Set either player_type or team to nil to ignore that constraint.
global func GetPlayerIDs(int player_type, int team)
{
	var player_list = [];
	for (var index = 0; index < GetPlayerCount(player_type); index++)
	{
		var player = GetPlayerIDByIndex(index, player_type);
		if (team == nil || GetPlayer(player)->GetTeamID() == team)
		{
			PushBack(player_list, player);
		}
	}
	return player_list;
}


// Team identities and scenario data share the lifetime of the script engine.
// Static variables participate in the normal savegame value graph.
static script_teams;
static const TeamPrototype = {
	GetColor = func () { return GetTeamColor(this.ID); },
	GetPlayers = func (int type) { return Global->GetPlayers(type, this); }
};

global func GetTeamByID(int team_id)
{
	var name = GetTeamName(team_id);
	if (name == nil) return nil;
	if (!script_teams) script_teams = [];
	if (!script_teams[team_id])
		script_teams[team_id] = new TeamPrototype { ID = team_id, Data = {} };
	var team = script_teams[team_id];
	team.Name = name;
	return team;
}

global func GetTeamByIndex(int index)
{
	return GetTeamByID(GetTeamIDByIndex(index));
}

global func GetPlayers(int type, proplist team)
{
	var result = [];
	for (var i = 0; i < GetPlayerCount(type); ++i)
	{
		var player = GetPlayerByIndex(i, type);
		if (!team || player->GetTeam() == team) PushBack(result, player);
	}
	return result;
}

global func GetPlayerByID(int player_id)
{
	return GetPlayer(player_id);
}

global func DoWealth(int player_id, int value)
{
	var player = GetPlayer(player_id);
	if (!player) return false;
	return player->DoWealth(value);
}

global func GetWealth(int player_id)
{
	var player = GetPlayer(player_id);
	if (!player) return 0;
	return player->GetWealth();
}

global func SetWealth(int player_id, int value)
{
	var player = GetPlayer(player_id);
	if (!player) return false;
	return player->SetPersonalWealth(value);
}

// checks whether two players are allied - that means they are not hostile and neither of them is NO_OWNER
global func IsAllied(int player1, int player2, bool check_one_way_only /* whether to check the hostility only in one direction */)
{
	if (player1 == NO_OWNER || player2 == NO_OWNER)
	{
		return false;
	}
	return !Hostile(player1, player2, check_one_way_only);
}

// Shows a message window to player for_player.
global func MessageWindow(string msg, int for_player, id icon, string caption)
{
	// Get icon.
	icon = icon ?? GetID();
	// Get caption.
	caption = caption ?? GetName();
	// Create msg window as regular text
	CustomMessage(Format("<c ffff00>%s</c>: %s", caption, msg), nil, for_player, 0, 150, nil, GetDefaultMenuDecoration(), icon, MSG_HCenter);
	return true;
}

// Returns the default menu decoration used in most places.
// The return value should be a definition, e.g. GUI_MenuDeco.
global func GetDefaultMenuDecoration()
{
	return _inherited(...);
}

// Find a base of the given player. Use index to search through all bases.
// documented in /docs/sdk/script/fn
global func FindBase(int player, int index)
{
	return FindObjects(Find_Owner(player), Find_Func("IsBase"))[index];
}
