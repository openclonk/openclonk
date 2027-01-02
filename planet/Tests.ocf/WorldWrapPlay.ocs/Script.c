// Use the actual surface after map pixels have been enlarged.
private func Ground(int x, int y)
{
	while (y < LandscapeHeight() && !GBackSolid(x, y)) ++y;
	return y;
}

// Only draw the zero edges. The renderer repeats them at every seam.
private func MarkSeams()
{
	var pulse = PV_KeyFrames(0, 0, 0, 500, 230, 1000, 0);
	var vertical = { Size = 4, R = 30, G = 245, B = 255, Alpha = pulse };
	var horizontal = { Size = 4, R = 255, G = 160, B = 35, Alpha = pulse };
	for (var y = 0; y < LandscapeHeight(); y += 4)
		CreateParticle("Magic", 0, y, 0, 0, 72, vertical);
	for (var x = 0; x < LandscapeWidth(); x += 4)
		CreateParticle("Magic", x, 0, 0, 0, 72, horizontal);
}

func Initialize()
{
	if (!LandscapeWrapX() || !LandscapeWrapY())
		FatalError("World Wrap needs an engine with both landscape wrap options enabled.");

	MarkSeams();
	ScheduleCall(nil, Scenario.MarkSeams, 60, 999999);

	var w = LandscapeWidth();
	for (var x = -130; x <= 130; x += 10)
		CreateObjectAbove(Grass, NormalizeX(x), Ground(x, 90));
	for (var x = 110; x <= 400; x += 10)
		CreateObjectAbove(Grass, x, Ground(x, 200));

	CreateObjectAbove(Tree_Coniferous, w-132, Ground(w-132, 90))->SetCon(65);
	CreateObjectAbove(Windmill, 255, Ground(255, 190));
	CreateObjectAbove(Wipf, 325, Ground(325, 200));
	// Place a loaded launcher on each side of the seam.
	var cannon = CreateObjectAbove(Cannon, w-24, Ground(w-24, 90));
	cannon->CreateContents(PowderKeg);
	var catapult = CreateObjectAbove(Catapult, 72, Ground(72, 90));
	catapult->CreateContents(Rock, 5);

	var chest = CreateObjectAbove(Chest, 105, Ground(105, 90));
	chest->CreateContents(Rock, 16);
	chest->CreateContents(PowderKeg, 2);
	chest->CreateContents(Arrow, 2);
	chest->CreateContents(LeadBullet, 2);
	chest->CreateContents(GrenadeLauncher)->CreateContents(IronBomb);
	chest->CreateContents(IronBomb, 4);
	chest->CreateContents(Javelin, 3);
	// A second chest keeps building supplies within the 50-item limit.
	var supplies = CreateObjectAbove(Chest, w-65, Ground(w-65, 90));
	for (var tool in [Hammer, Shovel, Pickaxe, Loam]) supplies->CreateContents(tool);
	supplies->CreateContents(Pipe, 6);
	supplies->CreateContents(Dynamite, 5);
	supplies->CreateContents(Wood, 24);
	supplies->CreateContents(Metal, 10);
	CreateObjectAbove(Rock, 4, Ground(4, 90));
	CreateObjectAbove(Rock, 89, Ground(89, 90));

	// Both endpoints are in the same continuous coordinate frame.
	var lift = CreateObject(MovingBrick, 0, 236);
	lift->MoveHorizontal(-72, 72, 10);
}

func InitializePlayer(proplist player)
{
	var plr = player.ID;
	var crew = player->GetCrew(0);
	if (!crew) return;
	crew->SetPosition(32, Ground(32, 90) - 13);
	crew->MakeInvincible();

	// Power crosses the seam from the generator to the pump.
	var pump_x = LandscapeWidth() - 100;
	CreateObjectAbove(Flagpole, 12, Ground(12, 90), plr);
	CreateObjectAbove(Pump, pump_x, Ground(pump_x, 90), plr);
	CreateObjectAbove(WindGenerator, 136, Ground(136, 90), plr);
	for (var plan in [Flagpole, Pump, WindGenerator, SteamEngine, Compensator, Chest, Sawmill, ToolsWorkshop, Foundry, Basement])
		player->GiveKnowledge(plan);

	crew->CreateContents(Bow)->CreateContents(Arrow);
	var gun = crew->CreateContents(Blunderbuss);
	gun->CreateContents(LeadBullet);
	gun->SetLoaded();
	crew->CreateContents(Rock);
	crew->CreateContents(Javelin);
	crew->CreateContents(GrappleBow);
	player->SetZoomByViewRange(LandscapeWidth() * 2, 0, PLRZOOM_LimitMin);
	player->SetZoomByViewRange(610, 0, PLRZOOM_Direct | PLRZOOM_Set);
}
