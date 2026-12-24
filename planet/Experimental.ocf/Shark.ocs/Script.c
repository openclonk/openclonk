func Initialize()
{
	Shark->Place(3);
	Squid->Place(1);
	Seaweed->Place(71);
	Coral->Place(4);
	Fern->Place(2);
	Tree_Deciduous->Place(6);
	Tree_Deciduous_Burned->Place(1);
	SproutBerryBush->Place(3);
	Butterfly->Place(1);
}

private func InitializePlayer(proplist player)
{
	var iPlr = player.ID;
	player->SetFoW(0);
	SetWealth(10, iPlr);
	var crew = player->GetCrew(0);
	crew->SetPosition(10, 300);
	crew->CreateContents(Shovel);
	crew->CreateContents(Hammer);
	crew->CreateContents(Rock, 3);
}

func RelaunchPlayer(int iPlr)
{
	var pclonk = CreateObject(Clonk, 10, 300, iPlr);
	pclonk->MakeCrewMember(iPlr);
	GetPlayer(iPlr)->SetCursor(pclonk);
	pclonk->CreateContents(Shovel);
}
