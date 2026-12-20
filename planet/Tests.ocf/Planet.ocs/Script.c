private func Ground(int x)
{
	// Only the bottom 72 map rows contain terrain.
	var y = LandscapeHeight() - 72 * 4;
	while (y < LandscapeHeight() && !GBackSolid(x, y)) ++y;
	return y;
}

func Initialize()
{
	if (!LandscapeWrapX() || LandscapeWrapY()) FatalError("Planet requires horizontal wrapping only.");
	// Grass follows the terrain, unlike the flat celestial background.
	for (var x = 0; x < LandscapeWidth(); x += 9)
		CreateObjectAbove(Grass, x, Ground(x))->SetCategory(C4D_StaticBack);
	for (var x = 160; x < LandscapeWidth() - 145; x += RandomX(32, 72))
	{
		var tree = [Tree_Deciduous, Tree_Coniferous][Random(2)];
		CreateObjectAbove(tree, x, Ground(x))->SetCon(RandomX(55, 100));
	}
	for (var x in [100, 1050]) CreateObjectAbove(Windmill, x, Ground(x));
	var hut = CreateObjectAbove(WoodenCabin, 1960, Ground(1960));
	hut->CreateContents(Hammer, 2);
	hut->CreateContents(Axe, 2);
	hut->CreateContents(GrappleBow, 2);
	hut->CreateContents(Boompack, 6);
	hut->CreateContents(Wood, 16);
	hut->CreateContents(Metal, 8);
	hut->CreateContents(Rock, 8);
	hut->CreateContents(Loam, 4);
	hut->CreateContents(Arrow, 2);
	hut->CreateContents(LeadBullet, 2);

	CreateObjectAbove(Catapult, 52, Ground(52));
	for (var x in [LandscapeWidth() - 27, LandscapeWidth() - 21, 26, 32, 74, 80])
		CreateObjectAbove(Rock, x, Ground(x));
	for (var x in [LandscapeWidth() - 133, LandscapeWidth() - 116, 121, 149])
		CreateObjectAbove(Boompack, x, Ground(x) - 6);
	CreateObjectAbove(Wipf, 136, Ground(136));
}

func InitializePlayer(int plr)
{
	var crew = GetCrew(plr);
	if (!crew) return;
	// Start within sight of one another across the wrap seam.
	var x = 20;
	if (plr != GetPlayerByIndex(0)) x = LandscapeWidth() - 40;
	crew->SetPosition(x, Ground(x) - 13);
	crew->MakeInvincible();
	crew->CreateContents(Blunderbuss)->CreateContents(LeadBullet);
	crew->CreateContents(Bow)->CreateContents(Arrow);
	crew->CreateContents(Shovel);
	crew->CreateContents(Pickaxe);
	crew->CreateContents(Rock);

	var cannon_x = NormalizeX(x - 18);
	var cannon = CreateObjectAbove(Cannon, cannon_x, Ground(cannon_x) - 8, plr);
	cannon->CreateContents(PowderKeg);

	for (var plan in [Flagpole, Basement, Sawmill, ToolsWorkshop, Foundry, WindGenerator,
	                  SteamEngine, Elevator, Chest, WoodenBridge, Metal, Loam, Hammer, Axe, Shovel, Pickaxe])
		SetPlrKnowledge(plr, plan);
	SetPlayerZoomByViewRange(plr, 560, 0, PLRZOOM_Direct | PLRZOOM_Set);
}
