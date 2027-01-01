/**
	Team Start

	Players of several teams join a running game. Without a start position in
	Scenario.txt, players are placed next to the players of lower teams, so the
	position depends on who else is known to play. All clients have to agree on
	that, even one that is behind and has heard of later players already. See
	tools/ci_start.py.

	Log lines intended for tools start with "TeamStart:".
*/

static const TS_FirstJoin = 150;
static const TS_LaterJoins = 170;

func InitializePlayer(int player, int x, int y, object base, int team)
{
	Log("TeamStart: %s joined team %d at %d,%d in frame %d", GetPlayer(player)->GetName(), team, x, y, FrameCounter());
	// The users make room in the lower teams.
	if (GetPlayer(player).Type == C4PT_User)
	{
		GetPlayer(player)->SetTeam(3);
		// Only the host knows this player when the next user joins.
		if (GetPlayerCount(C4PT_User) == 1) CreateScriptPlayer("Helper", RGB(0, 0, 255), 3, CSPF_NoEliminationCheck);
	}
}

func InitializePlayers()
{
	Log("TeamStart: all players joined in frame %d", FrameCounter());
	ScheduleCall(nil, Scenario.LogReady, 30);
	ScheduleCall(nil, Scenario.JoinBlue, TS_FirstJoin - FrameCounter());
	ScheduleCall(nil, Scenario.JoinRed, TS_LaterJoins - FrameCounter());
}

func LogReady() { Log("TeamStart: ready"); }

func JoinBlue() { CreateScriptPlayer("Blue", RGB(0, 0, 255), 2, CSPF_NoEliminationCheck); }

func JoinRed()
{
	for (var i = 1; i <= 2; ++i)
		CreateScriptPlayer(Format("Red%d", i), RGB(255, 0, 0), 1, CSPF_NoEliminationCheck);
}
