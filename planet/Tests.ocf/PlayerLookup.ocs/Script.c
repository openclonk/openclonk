// Lookups and goal information with missing owners, teams and players.

func InitializePlayer(proplist player)
{
	var rock = CreateObject(Rock, 10, 10, NO_OWNER);
	if (rock->GetOwner() != nil || player->GetTeam() != nil) FatalError("Test setup");
	if (FindObject(Find_ID(Rock), Find_Owner(rock->GetOwner())) != rock) FatalError("Find_Owner(nil)");
	if (FindObject(Find_ID(Rock), Find_Controller(rock->GetController())) != rock) FatalError("Find_Controller(nil)");
	if (FindObject(Find_ID(Rock), Find_Team(player->GetTeam())) != rock) FatalError("Find_Team(nil)");
	if (FindObject(Find_ID(Clonk), Find_AnimalHostile(nil)) != player->GetCrew(0)) FatalError("Find_AnimalHostile(nil)");
	rock->RemoveObject();

	var wealth = CreateObject(Goal_Wealth, 0, 0, NO_OWNER);
	wealth->GetDescription(NO_OWNER);
	wealth->GetShortDescription(NO_OWNER);
	wealth->RemoveObject();
	CreateObject(GUI_Controller, 0, 0, NO_OWNER)->RemoveObject();

	var goal = CreateObject(Goal_KingOfTheHill, 0, 0, NO_OWNER);
	goal->DoPoint(player.ID, 3);
	if (goal->GetTeamPoints()[0].points != 3) FatalError("King of the Hill points");
	goal->Activate(player.ID);
	Log("PlayerLookup: verified");
}
