func Initialize()
{
	SetGravity(0);
	ClearFreeRect(0, 0, LandscapeWidth(), LandscapeHeight());

	// The detour around either end of this wall exceeds the default crawl limit.
	DrawMaterialQuad("Rock", 290, 100, 310, 100, 310, 2000, 290, 2000);
	if (GetPathLength(100, 1050, 500, 1050, 1) != nil || GetPathLength(100, 1050, 500, 1050, 2) == nil)
		FatalError("Expected a detour that requires search level 2");
}

func InitializePlayer(int plr)
{
	var crew = GetPlayer(plr)->GetCrew(0);
	crew->SetPosition(100, 1050);
	crew->SetCommand("MoveTo", nil, 500, 1050, nil, C4CMD_MoveTo_NoPosAdjust);
	ScheduleCall(nil, Scenario.CheckRoute, 30, 1, crew, false);
	ScheduleCall(nil, Scenario.CheckRoute, 40, 1, crew, true);
}

func CheckRoute(object crew, bool expect_waypoint)
{
	if (crew->GetCommand() != "MoveTo" || (crew->GetCommand(0, 1) == "MoveTo") != expect_waypoint)
		FatalError("Unexpected MoveTo stack at frame %d", FrameCounter());
	if (expect_waypoint)
		crew->SetCommand("None");
}
