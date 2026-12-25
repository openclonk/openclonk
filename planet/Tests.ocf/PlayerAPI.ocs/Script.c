static const PlayerStarts = {
	Crew = [[Clonk, 2]],
	Material = [[Hammer, 1]],
	Vehicles = [[Lorry, 1]],
	Knowledge = [Hammer, Shovel],
	BaseMaterial = [[Bread, 3]],
	BaseProduction = [[Bread, 2]]
};

static participant, participant_team;

static const CheckDamage = new Effect
{
	Damage = func(int amount, int cause, proplist player)
	{
		if (player != participant) FatalError("Damage attribution");
		this.checked = true;
		return 0;
	}
};

func InitializePlayer(proplist player, int x, int y, proplist team)
{
	if (GetType(player) != C4V_Player || !player.ID) FatalError("Missing player");
	if (GetPlayer() != nil || GetPlayer(nil) != nil || GetPlayerByIndex(0) != player || GetPlayer(player.ID) != player) FatalError("Player identity");
	if (!team || team != player->GetTeam() || team != GetTeamByID(team.ID)) FatalError("Team identity");
	if (GetIndexOf(team->GetPlayers(), player) < 0) FatalError("Team members");
	if (!player.RequireCrew) FatalError("Crew requirement default");
	player.RequireCrew = false;
	if (player.RequireCrew) FatalError("Cannot disable crew requirement");
	if (!team.Name || !team.ID || team.Color != team->GetColor() || GetPlayer(0) != nil) FatalError("Missing native team properties");
	if (!GetPlayerInTeamCount(team) || GetPlayerInTeamCount(team.ID) != GetPlayerInTeamCount(team)) FatalError("Empty team");
	team.Data.Marker = 42;
	participant = player;
	participant_team = team;
	if (player->GetCrewCount() != 2) FatalError("Starting crew");
	if (!FindObject(Find_ID(Hammer), Find_Owner(player))) FatalError("Starting material");
	if (!FindObject(Find_ID(Lorry), Find_Owner(player))) FatalError("Starting vehicle");
	var crew = player->GetCrew(0);
	if (!crew->SetCrewStatus(player, false) || player->GetCrewCount() != 1) FatalError("Remove crew");
	if (!crew->SetCrewStatus(player, true) || player->GetCrewCount() != 2) FatalError("Restore crew");
	DoScoreboardShow(1, player);
	DoScoreboardShow(-1, player);
	if (crew->GetOwner() != player || crew->GetController() != player) FatalError("Crew ownership");
	var rock = crew->CreateObject(Rock, 0, 0, NO_OWNER);
	if (rock->GetOwner() != nil) FatalError("Explicit NO_OWNER");
	if (!rock->SetOwner(player) || rock->GetOwner() != player) FatalError("SetOwner");
	if (!rock->SetOwner(nil) || rock->GetOwnerID() != NO_OWNER) FatalError("Clear owner");
	var check = rock->CreateEffect(CheckDamage, 1, 0);
	rock->DoDamage(1, nil, player);
	if (!check.checked) FatalError("Missing damage callback");
	rock->RemoveObject();
	if (!player->HasKnowledge(Hammer) || player->GetKnowledge(0, C4D_Object) != Hammer) FatalError("Starting plans");
	player->GiveKnowledge([Hammer, Axe]);
	if (!player->RemoveKnowledge(Hammer) || player->HasKnowledge(Hammer)) FatalError("Duplicate plans");
	if (player->GetBaseMaterial(Bread) != 3 || player->GetBaseProduction(Bread) != 2) FatalError("Base inventory");
	player->SetWealth(12);
	player->DoWealth(3);
	if (GetPlrWealth(player) != 15 || GetPlrWealth(player.ID) != 15) FatalError("Player wealth lookup");
	if (GetPlrObjectsOwned(player) != GetPlayerVal("ObjectsOwned", nil, player.ID)) FatalError("Player object lookup");
	ScheduleCall(nil, "GameCall", 35, 1, "VerifyPlayer");
}

func VerifyPlayer()
{
	if (participant != GetPlayerByIndex(0) || participant->GetWealth() != 15) FatalError("Player state");
	if (participant.RequireCrew) FatalError("Crew requirement lost");
	participant.RequireCrew = true;
	if (!participant.RequireCrew) FatalError("Cannot restore crew requirement");
	if (participant_team != participant->GetTeam() || participant_team.Data.Marker != 42) FatalError("Team state");
	if (!WildcardMatch(Format("%v", participant_team), "*Marker = 42*")) FatalError("Team debug data");
	Log("PlayerAPI: verified");
}
