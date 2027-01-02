/**
	Sandbox
	In this round the player can test all items, but also play a settlement round in
	a large landscape with many elements.

	@author K-Pone, Maikel
*/

/*-- Scenario --*/

public func Initialize()
{
	InitRound();
	InitGodModeMessageBoard();
	return;
}

public func InitRound()
{
	InitGameSettings();
	return;
}

/*-- Player --*/

public func InitializePlayer(proplist player)
{
	var plr = player.ID;
	InitPlayerSettings(plr);
	GiveAllKnowledge(player);
	GiveSettlementTools(plr);
	GiveBaseMaterials(player);
	MovePlayerCrew(plr);
	return;
}

public func GiveAllKnowledge(proplist player)
{
	var index, def;
	while (def = GetDefinition(index++))
		player->GiveKnowledge(def);
	return;
}

public func GiveSettlementTools(int plr)
{
	var crew = GetPlayer(plr)->GetCrew(0);
	// Give all tools needed to build up a settlement.
	crew->CreateContents(Shovel);
	crew->CreateContents(Hammer);
	crew->CreateContents(Axe);
	crew->CreateContents(Pickaxe);
	crew->CreateContents(DynamiteBox);
	return;
}

public func GiveBaseMaterials(proplist player)
{
	player->SetWealth(250);
	player->SetBaseMaterial(Clonk, 10);
	player->SetBaseProduction(Clonk, 2);
	player->SetBaseMaterial(Bread, 10);
	player->SetBaseProduction(Bread, 2);
	return;
}

public func MovePlayerCrew(int plr)
{
	// Move the crew of the player to a nice position on the map.
	var pos = FindLocation(Loc_Sky(), Loc_Space(20, CNAT_Top), Loc_Wall(CNAT_Bottom));
	if (pos)
	{
		var crew = GetPlayer(plr)->GetCrew(0);
		crew->SetPosition(pos.x, pos.y - 11);
	}
	return;
}