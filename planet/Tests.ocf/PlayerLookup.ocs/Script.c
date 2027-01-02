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
	// Direct lookup and view functions.
	if (GetPlayer(player) != player || GetPlayer(player.ID) != player || GetPlayer(nil) || GetPlayer(NO_OWNER)) FatalError("GetPlayer");
	if (GetPlayerByIndex(99) != nil || GetPlayerIDByIndex(99) != NO_OWNER) FatalError("Missing player index");
	for (var target in [player, player.ID, NO_OWNER])
		if (!SetPlayerZoomByViewRange(target, 500, 0) || !SetPlayerZoom(target, 1, 1) || !PlayRumble(target, 10, 10) || !StopRumble(target) || !SetFilmView(target))
			FatalError(Format("View functions: %v", target));
	if (SetPlayerZoomByViewRange(nil, 500, 0) || SetPlayerZoom(nil, 1, 1) || PlayRumble(nil, 10, 10) || SetFilmView(nil)) FatalError("View functions: nil");
	if (!player->SetZoom(1, 1) || !player->SetZoomByViewRange(500) || !player->SetViewOffset(0, 0) || !SetViewOffset(player, 0, 0)) FatalError("View methods");

	Log("PlayerLookup: verified");
}
