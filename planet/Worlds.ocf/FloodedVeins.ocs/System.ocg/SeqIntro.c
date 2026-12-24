// Intro sequence for Gold Rush: crew runs to middle of screen talking about settlement.

#appendto Sequence

public func Intro_Start()
{
	return ScheduleNext(4);
}

public func Intro_JoinPlayer(int plr)
{
	GetPlayer(plr)->SetZoomByViewRange(200, nil, PLRZOOM_Set | PLRZOOM_LimitMax);
	return;
}

public func Intro_1()
{
	for (var i = 0; i < GetPlayerCount(C4PT_User); ++i)
	{
		var plr = GetPlayerIDByIndex(i, C4PT_User);
		MessageBox(Format("$MsgAbandonedSettlement$", GetPlayer(plr)->GetCrew(1)->GetName()), GetPlayer(plr)->GetCrew(0), GetPlayer(plr)->GetCrew(0), plr, true);
		GetPlayer(plr)->GetCrew(0)->SetCommand("MoveTo", nil, 200 + Random(12), 160);
	}
	return ScheduleNext(4 * 36);
}

public func Intro_2()
{
	for (var i = 0; i < GetPlayerCount(C4PT_User); ++i)
	{
		var plr = GetPlayerIDByIndex(i, C4PT_User);
		MessageBox("$MsgLegendGems$", GetPlayer(plr)->GetCrew(0), GetPlayer(plr)->GetCrew(1), plr, true);
		GetPlayer(plr)->GetCrew(0)->SetDir(DIR_Left);
		GetPlayer(plr)->GetCrew(1)->SetCommand("MoveTo", nil, 180 + Random(12), 160);
	}
	return ScheduleNext(4 * 36);
}

public func Intro_3()
{
	for (var i = 0; i < GetPlayerCount(C4PT_User); ++i)
	{
		var plr = GetPlayerIDByIndex(i, C4PT_User);
		MessageBox(Format("$MsgExplore$", GetPlayer(plr)->GetCrew(1)->GetName()), GetPlayer(plr)->GetCrew(0), GetPlayer(plr)->GetCrew(0), plr, true);
		GetPlayer(plr)->GetCrew(0)->SetCommand("MoveTo", nil, 320 + Random(12), 160);
	}
	return ScheduleNext(4 * 36);
}

public func Intro_4()
{
	for (var i = 0; i < GetPlayerCount(C4PT_User); ++i)
	{
		var plr = GetPlayerIDByIndex(i, C4PT_User);
		MessageBox("$MsgAgree$", GetPlayer(plr)->GetCrew(0), GetPlayer(plr)->GetCrew(1), plr, true);
		GetPlayer(plr)->GetCrew(0)->SetDir(DIR_Left);
		GetPlayer(plr)->GetCrew(1)->SetCommand("MoveTo", nil, 300 + Random(12), 160);
	}
	return ScheduleNext(4 * 36);
}

public func Intro_5()
{
	for (var i = 0; i < GetPlayerCount(C4PT_User); ++i)
	{
		var plr = GetPlayerIDByIndex(i, C4PT_User);
		GetPlayer(plr)->GetCrew(0)->SetCommand("None");
		GetPlayer(plr)->GetCrew(1)->SetCommand("None");
	}
	return Stop();
}

public func Intro_Stop()
{
	// Reset player zoom.
	SetPlayerZoomByViewRange(NO_OWNER, 300, nil, PLRZOOM_Set | PLRZOOM_LimitMax);
	return true;
}