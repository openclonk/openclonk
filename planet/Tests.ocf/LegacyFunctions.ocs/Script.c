/* Calls every function of System.ocg/Legacy.c in every frame. They must return the same as their
   replacements. tools/ci_scenarios.py also checks that each of them is logged only once. */

static const NO_SUCH_PLAYER = 999;

func InitializePlayer(int plr)
{
	if (GetPlayer(plr).Type != C4PT_User)
		return;
	CreateObject(Rock, 100, 100, plr);
	CreateScriptPlayer("Eliminated", RGB(255, 0, 0), nil, CSPF_NoEliminationCheck | CSPF_NoScenarioInit);
	CreateScriptPlayer("Surrendered", RGB(0, 255, 0), nil, CSPF_NoEliminationCheck | CSPF_NoScenarioInit);
	AddEffect("CheckLegacy", nil, 1, 1, nil, nil, plr);
	ScheduleCall(nil, "CheckElimination", 50);
}

global func FxCheckLegacyStart(object target, proplist fx, int temp, int plr)
{
	fx.plr = plr;
}

global func FxCheckLegacyTimer(object target, proplist fx)
{
	CheckGetters(fx.plr, GetPlayer(fx.plr));
	CheckSetters(fx.plr, GetPlayer(fx.plr));
	CheckNoPlayer(NO_SUCH_PLAYER);
	return FX_OK;
}

global func CheckSame(string name, legacy, expected)
{
	if (GetType(legacy) != GetType(expected) || !DeepEqual(legacy, expected))
		FatalError("%s returned %v instead of %v", name, legacy, expected);
}

global func CheckGetters(int plr, proplist player)
{
	CheckSame("GetCrew", GetCrew(plr, 0), player->GetCrew(0));
	CheckSame("GetCrew", GetCrew(plr, 5), nil);
	CheckSame("GetCrewCount", GetCrewCount(plr), player->GetCrewCount());
	CheckSame("GetCursor", GetCursor(plr), player->GetCursor());
	CheckSame("GetHiRank", GetHiRank(plr), player->GetHiRank());
	CheckSame("GetPlayerColor", GetPlayerColor(plr), player->GetColor());
	CheckSame("GetPlayerControlAssignment", GetPlayerControlAssignment(plr, CON_Jump, true, true), player->GetControlAssignment(CON_Jump, true, true));
	CheckSame("GetPlayerControlEnabled", GetPlayerControlEnabled(plr, CON_Jump), player->GetControlEnabled(CON_Jump));
	CheckSame("GetPlayerControlState", GetPlayerControlState(plr, CON_Jump, true), player->GetControlState(CON_Jump, true));
	CheckSame("GetPlayerName", GetPlayerName(plr), player->GetName());
	CheckSame("GetPlayerScore", GetPlayerScore(plr), player.Score);
	CheckSame("GetPlayerScoreGain", GetPlayerScoreGain(plr), player.Score - player.InitialScore);
	CheckSame("GetPlayerTeam", GetPlayerTeam(plr), player->GetTeam());
	CheckSame("GetPlayerType", GetPlayerType(plr), C4PT_User);
	CheckSame("GetPlayerZoomLimits", GetPlayerZoomLimits(plr).MaxWidth, player.ZoomLimit_MaxWidth);
	CheckSame("GetPlrClonkSkin", GetPlrClonkSkin(plr), player.CrewSkin);
	CheckSame("GetPlrView", GetPlrView(plr), player->GetViewTarget());
	CheckSame("GetPlrViewMode", GetPlrViewMode(plr), player->GetViewMode());
	CheckSame("GetScriptPlayerExtraID", GetScriptPlayerExtraID(plr), player.ExtraID);
	CheckSame("GetViewCursor", GetViewCursor(plr), player->GetViewCursor());
	// Does not return the access itself, which depends on the configuration
	CheckSame("GetMissionAccess", GetMissionAccess(nil), false);
}

global func CheckSetters(int plr, proplist player)
{
	var clonk = player->GetCrew(0), rock = FindObject(Find_ID(Rock));

	var score = player.Score;
	CheckSame("DoPlayerScore", DoPlayerScore(plr, 3), score + 3);
	CheckSame("Score", player.Score, score + 3);

	CheckSame("SetPlrExtraData", SetPlrExtraData(plr, "LegacyTest", FrameCounter()), player->SetExtraData("LegacyTest", FrameCounter()));
	CheckSame("GetPlrExtraData", GetPlrExtraData(plr, "LegacyTest"), FrameCounter());

	CheckSame("SetPlrView", SetPlrView(plr, rock, true), true);
	CheckSame("GetViewTarget", player->GetViewTarget(), rock);
	CheckSame("ResetCursorView", ResetCursorView(plr, true), nil);
	CheckSame("GetViewMode", player->GetViewMode(), 0);
	CheckSame("SetPlayerViewLock", SetPlayerViewLock(plr, true), true);
	CheckSame("SetPlayerViewLock", SetPlayerViewLock(NO_OWNER, true), true);

	CheckSame("SetCursor", SetCursor(plr, clonk, true), player->SetCursor(clonk, true));
	CheckSame("SetViewCursor", SetViewCursor(plr, rock), true);
	CheckSame("GetViewCursor", player->GetViewCursor(), rock);
	player->SetViewCursor(nil);

	CheckSame("SetPlayerControlEnabled", SetPlayerControlEnabled(plr, CON_Jump, false), true);
	CheckSame("GetControlEnabled", player->GetControlEnabled(CON_Jump), false);
	player->SetControlEnabled(CON_Jump, true);

	CheckSame("SetFoW", SetFoW(true, plr), nil);
	CheckSame("SetPlayerTeam", SetPlayerTeam(plr, player->GetTeam()), true);
	CheckSame("GainMissionAccess", GainMissionAccess(""), true);
	CheckSame("SetNextMission", SetNextMission(""), true);
	CheckSame("SetBridgeActionData", SetBridgeActionData(), nil);
}

global func CheckNoPlayer(int plr)
{
	for (var name in ["DoPlayerScore", "GetCrew", "GetCursor", "GetHiRank", "GetPlayerControlAssignment", "GetPlayerName",
	                  "GetPlayerZoomLimits", "GetPlrClonkSkin", "GetPlrExtraData", "GetPlrView", "GetScriptPlayerExtraID",
	                  "GetViewCursor", "ResetCursorView", "SetPlrExtraData"])
		CheckSame(name, Global->Call(name, plr), nil);
	for (var name in ["EliminatePlayer", "GetPlayerControlEnabled", "SetCursor", "SetPlrView", "SetPlayerControlEnabled",
	                  "SetPlayerTeam", "SetPlayerViewLock", "SetViewCursor", "SurrenderPlayer"])
		CheckSame(name, Global->Call(name, plr), false);
	for (var name in ["GetCrewCount", "GetPlayerColor", "GetPlayerControlState", "GetPlayerScore", "GetPlayerScoreGain",
	                  "GetPlayerTeam", "GetPlayerType"])
		CheckSame(name, Global->Call(name, plr), 0);
	CheckSame("GetPlrViewMode", GetPlrViewMode(plr), -1);
	CheckSame("SetFoW", SetFoW(true, plr), nil);
}

global func CheckElimination()
{
	CheckSame("EliminatePlayer", EliminatePlayer(GetPlayerByName("Eliminated"), true), 1);
	CheckSame("SurrenderPlayer", SurrenderPlayer(GetPlayerByName("Surrendered")), true);
	Log("Checked all legacy functions");
}
