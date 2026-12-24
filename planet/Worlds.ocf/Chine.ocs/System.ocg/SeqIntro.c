// Intro sequence for Chine: golden cannon needs to be transported up the chine.

#appendto Sequence


public func Intro_Start()
{
	return ScheduleNext(4);
}

public func Intro_JoinPlayer(int plr)
{
	GetPlayer(plr)->SetZoomByViewRange(300, nil, PLRZOOM_Set | PLRZOOM_LimitMax);
	return;
}

public func Intro_1()
{
	for (var i = 0; i < GetPlayerCount(C4PT_User); ++i)
	{
		var plr = GetPlayerIDByIndex(i, C4PT_User);
		MessageBox(Format("$MsgDroppedCannon$", GetPlayer(plr)->GetCrew(1)->GetName()), GetPlayer(plr)->GetCrew(0), GetPlayer(plr)->GetCrew(0), plr, true);
	}
	return ScheduleNext(4 * 36);
}

public func Intro_2()
{
	for (var i = 0; i < GetPlayerCount(C4PT_User); ++i)
	{
		var plr = GetPlayerIDByIndex(i, C4PT_User);
		MessageBox("$MsgSorryEarthquake$", GetPlayer(plr)->GetCrew(0), GetPlayer(plr)->GetCrew(1), plr, true);
	}
	return ScheduleNext(4 * 36);
}

public func Intro_3()
{
	for (var i = 0; i < GetPlayerCount(C4PT_User); ++i)
	{
		var plr = GetPlayerIDByIndex(i, C4PT_User);
		MessageBox("$MsgBackToWork$", GetPlayer(plr)->GetCrew(0), GetPlayer(plr)->GetCrew(0), plr, true);
	}
	return Stop();
}

public func Intro_Stop()
{
	// Reset player zoom.
	SetPlayerZoomByViewRange(NO_OWNER, LandscapeWidth(), nil, PLRZOOM_Set | PLRZOOM_LimitMax);
	return true;
}