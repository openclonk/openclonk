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
	goal->Activate(player);

	// Hostility accepts players, IDs and NO_OWNER.
	if (Hostile(player, player) || Hostile(player.ID, NO_OWNER) || Hostile(nil, player)) FatalError("Hostile");
	if (SetHostility(NO_OWNER, player, true)) FatalError("SetHostility without player");

	// The engine passes the player who caused a landscape fire.
	DrawMaterialQuad("Oil", 0, 0, 40, 0, 40, 40, 0, 40);
	IncinerateLandscape(20, 20, player);
	var flame = FindObject(Find_ID(Flame));
	if (!flame || flame->GetOwner() != player) FatalError("InflameLandscape player");
	flame->RemoveObject();
	IncinerateLandscape(20, 20, NO_OWNER);
	flame = FindObject(Find_ID(Flame));
	if (!flame || flame->GetOwner() != nil) FatalError("InflameLandscape without player");
	flame->RemoveObject();
	Log("PlayerLookup: verified");
}
