/* Many players with different hostilities. They must be in the order of their
   numbers, and loading the game must restore them,
   see tools/ci_savegame.py, which saves at frame 100. */

// Numbers of the players that each player is hostile to
static const HOSTILITIES = [[1], [0, 2, 10, 11], [], [12], [3], [0], [], [], [], [], [0], [1, 10], []];

func Initialize()
{
	CreatePlayer(1);
	ScheduleCall(nil, Scenario.CreatePlayers, 70);
	ScheduleCall(nil, Scenario.DeclareHostilities, 80);
	ScheduleCall(nil, Scenario.CheckPlayers, 90);
	ScheduleCall(nil, Scenario.CheckPlayers, 150);
}

func InitializePlayer(int player)
{
	// Only the script players matter: without crew the player is eliminated and leaves at frame 60.
	if (GetPlayer(player).Type != C4PT_Script)
		while (GetPlayer(player)->GetCrew()) GetPlayer(player)->GetCrew()->RemoveObject();
}

func CreatePlayer(int number)
{
	CreateScriptPlayer(Format("Player %d", number), nil, nil, CSPF_NoEliminationCheck);
}

func CreatePlayers()
{
	// Number 0 is free again
	for (var i = 0; i < GetLength(HOSTILITIES); i++) if (i != 1) CreatePlayer(i);
}

func DeclareHostilities()
{
	for (var player = 0; player < GetLength(HOSTILITIES); player++)
		for (var opponent = 0; opponent < GetLength(HOSTILITIES); opponent++)
			SetHostility(player, opponent, GetIndexOf(HOSTILITIES[player], opponent) != -1, true, true);
}

func CheckPlayers()
{
	if (GetPlayerCount() != GetLength(HOSTILITIES)) FatalError(Format("%d players", GetPlayerCount()));
	for (var player = 0; player < GetLength(HOSTILITIES); player++)
	{
		if (GetPlayerByIndex(player) != player) FatalError(Format("Player %d at index %d", GetPlayerByIndex(player), player));
		for (var opponent = 0; opponent < GetLength(HOSTILITIES); opponent++)
			if (Hostile(player, opponent, true) != (GetIndexOf(HOSTILITIES[player], opponent) != -1))
				FatalError(Format("Wrong hostility of player %d towards player %d", player, opponent));
	}
	Log("Players checked");
}
