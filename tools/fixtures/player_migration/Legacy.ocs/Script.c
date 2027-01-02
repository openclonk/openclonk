static saved_player, saved_team;

func InitializePlayer(int plr, int x, int y, object base, int team)
{
	saved_player = plr;
	saved_team = team;
	if (!GetPlrKnowledge(plr, Hammer) || GetCrewCount(plr) != 2) FatalError("Legacy start");
	if (GetBaseMaterial(plr, Bread) != 3 || GetBaseProduction(plr, Bread) != 2) FatalError("Legacy inventory");
	SetWealth(plr, 27);
	SetPlrKnowledge(plr, Axe);
	SetPlrKnowledge(plr, Hammer, true);
	SetBaseMaterial(plr, Bread, 5);
	DoBaseProduction(plr, Bread, 1);
	ScheduleCall(nil, "GameCall", 35, 1, "VerifyMigration");
}

func VerifyMigration()
{
	var crew = GetCrew(0, 0);
	if (!crew || crew->GetOwner() != saved_player) FatalError("Legacy ownership");
	if (!saved_team || GetPlayerTeam(saved_player) != saved_team) FatalError("Legacy team");
	if (GetWealth(saved_player) != 27) FatalError("Legacy wealth");
	if (!GetPlrKnowledge(saved_player, Axe) || GetPlrKnowledge(saved_player, Hammer)) FatalError("Legacy knowledge");
	if (GetBaseMaterial(saved_player, Bread) != 5 || GetBaseProduction(saved_player, Bread) != 3) FatalError("Legacy production");
	Log("Migration verified");
}
