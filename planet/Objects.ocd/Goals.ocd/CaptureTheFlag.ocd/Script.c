/*--
	Capture The Flag
	Author: Maikel
	
	Capture the flag of the opposing team and bring it to your base to gain points.
--*/


#include Library_Goal

local score_list;

func ScoreboardTeamID(int team)
{
	return team + 1000;
}

protected func Initialize()
{
	score_list = [];
	
	var relaunch_rule = GetRelaunchRule();
	relaunch_rule->SetRespawnDelay(0);
	relaunch_rule->SetDefaultRelaunchCount(nil);
	relaunch_rule->SetAllowPlayerRestart(true);
	relaunch_rule.FindRelaunchPos = GetID().FindRelaunchPos;
	
	// init scoreboard
	Scoreboard->Init(
		[
		{key = "title", title = "Teams"},
		{key = "ctf", title = Goal_CaptureTheFlag, sorted = true, desc = true, default = 0, priority = 80}
		]
		);
	Scoreboard->SetTitle("Capture the Flag");
	
	return _inherited(...);
}

private func GetScoreGoal()
{
	var flag_cnt = GameCall("CaptureFlagCount");
	if (flag_cnt != nil)
		return Max(1, flag_cnt);
	return 1;
}

public func SetFlagBase(int team, int x, int y)
{
	var base = CreateObjectAbove(Goal_FlagBase, x, y, NO_OWNER);
	base->SetTeam(team);
	var flag = CreateObjectAbove(Goal_Flag, x, y, NO_OWNER);
	flag->SetAction("AttachBase", base);
	flag->SetTeam(team);
	return;
}

public func AddTeamScore(int team)
{
	score_list[team]++;
	
	Scoreboard->SetData(ScoreboardTeamID(team), "ctf", score_list[team]);
	
	if (score_list[team] >= GetScoreGoal())
		EliminateOthers(team);
	return;
}

private func EliminateOthers(int win_team)
{
	for (var i = 0; i < GetPlayerCount(); i++)
	{
		var plr = GetPlayerIDByIndex(i);
		var team = GetPlayer(plr)->GetTeamID();
		if (team != win_team)
			GetPlayer(plr)->Eliminate();
	}
	return;
}

protected func InitializePlayer(proplist player, int x, int y, proplist team_ref)
{
	var plr = player.ID;
	var team = (team_ref && team_ref.ID) ?? 0;
	// Join new clonk.
	GetRelaunchRule()->DoRelaunch(plr, nil, FindRelaunchPos(plr), true);
	
	// make scoreboard entry for team
	Scoreboard->NewEntry(ScoreboardTeamID(team), GetTaggedTeamName(team));
	return _inherited(player, x, y, team_ref, ...);
}

public func FindRelaunchPos(int plr)
{
	var team = GetPlayer(plr)->GetTeamID();
	var base = FindObject(Find_ID(Goal_FlagBase), Find_Func("FindTeam", team));
	if (base)
		return [base->GetX(), base->GetY() - 10];
	return nil;
}

protected func RemovePlayer(proplist player)
{
	return _inherited(player, ...);
}

protected func RejectTeamSwitch(proplist player, proplist new_team_ref)
{
	// Prevent team switching in any case.
	return true;
}

/*-- Goal interface --*/

public func IsFulfilled()
{
	// If Teams.txt-Teams still need to be chosen, the goal cannot be fulfilled.
	for (var i = 0; i < GetPlayerCount(); i++)
		if (GetPlayerByIndex(i)->GetTeamID() == -1)
			return false;
	// If only one team is left, the goal is fulfilled.
	var teamcnt = 0;
	for (var i = 0; i < GetTeamCount(); i++)
		if (GetPlayerInTeamCount(GetTeamByIndex(i)))
			teamcnt++;
	if (teamcnt < 2)
		return true;
	// If one team has reached the score limit, the goal is fulfilled.
	for (var i = 0; i < GetTeamCount(); i++)
	{
		var team = GetTeamByIndex(i);
		if (score_list[team.ID] >= GetScoreGoal())
			return true;
	}
	return false;
}

public func GetDescription(int plr)
{
	var player = GetPlayer(plr);
	var flags = GetScoreGoal() - score_list[(player && player->GetTeamID()) ?? 0];
	if (IsFulfilled())
		return "$MsgGoalFulfilled$";
	else
	{
		var msg = "$MsgGoalCaptureTheFlag$";
		if (flags == 1)
			return Format("%s %s", msg, "$MsgGoalUnfulfilled1$");
		else
			return Format("%s %s", msg, Format("$MsgGoalUnfulfilledX$", flags));
	}
}

public func Activate(int byplr)
{
	var flags = GetScoreGoal() - score_list[((GetPlayer(byplr) && GetPlayer(byplr)->GetTeamID()) ?? 0)];
	if (IsFulfilled())
		MessageWindow("$MsgGoalFulfilled$", GetPlayer(byplr));
	else
	{
		var msg = "$MsgGoalCaptureTheFlag$";
		if (flags == 1)
			msg = Format("%s %s", msg, "$MsgGoalUnfulfilled1$");
		else
			msg = Format("%s %s", msg, Format("$MsgGoalUnfulfilledX$", flags));

		MessageWindow(msg, GetPlayer(byplr));
	}
	return;
}

public func GetShortDescription(int plr)
{
	var player = GetPlayer(plr);
	var team = (player && player->GetTeamID()) ?? 0;
	var flag = FindObject(Find_ID(Goal_Flag), Find_Func("FindTeam", team));
	if (!flag) return;
	var at_base = flag->IsAtBase();
	if (!at_base)
		return "$MsgShortCaptured$";
	
	var cursor = player && player->GetCursor();
	flag = FindObject(Find_ID(Goal_Flag), Find_Container(cursor), Find_Not(Find_Func("FindTeam", team)));
	if (flag)
		return "$MsgShortReturn$";
	
	return "$MsgShortSteal$";
}

local Name = "$Name$";
