/**
	Evil Castle
	Desc
	
	@authors Sven2
*/

static g_is_initialized;

static g_ruin1, g_ruin2, g_ruin3, g_elev1, g_elev2, g_farmer, g_king;
static npc_pyrit, g_cannon, g_cannoneer;

func DoInit(int first_player)
{
	// Message when first player enters shroom area
	ScheduleCall(nil, Scenario.ShroomCaveCheck, 21, 0xffffff);
	// Scorching village
	g_ruin1->AddScorch(-20,-10, -45, 50, 1500);
	g_ruin2->AddScorch(-15, 42, 90, 50, 1200);
	g_ruin3->AddScorch(-12, 18, 130, 80, 1300);
	// Update AI stuff
	var fx;
	for (var enemy in FindObjects(Find_ID(Clonk), Find_Owner(NO_OWNER)))
		if (fx = AI->GetAI(enemy))
		{
			fx.weapon = fx.target = nil;
			AI->BindInventory(enemy);
			enemy->DoEnergy(10000);
			enemy->AddEnergyBar();
		}
	
	GetRelaunchRule()
		->SetBaseRespawn(true)
		->SetInventoryTransfer(true)
		->SetFreeCrew(true);
	return true;
}

func InitializePlayer(proplist player)
{
	var plr = player.ID;
	// Players only
	if (player.Type!=C4PT_User) return;
	// Scenario init
	if (!g_is_initialized) g_is_initialized = DoInit(plr);
	// Harsh zoom range
	for (var flag in [PLRZOOM_LimitMax, PLRZOOM_Direct])
		player->SetZoomByViewRange(400, 250, flag);
	player->SetViewLocked(true);
	// Initial join
	var crew = player->GetCrew(0);
	crew->SetPosition(35 + Random(10) , 1140);
	crew->SetDir(DIR_Right);
	crew->CreateContents(Shovel);
	crew->CreateContents(Hammer);
	crew->CreateContents(Axe);
	crew->SetLightRange(100, 80);
	crew->SetLightColor(RGB(0, 0, 200));
	return true;
}


/* Mushroom cave encounter */

func ShroomCaveCheck()
{
	var intruder = FindObject(Find_InRect(1252, 1342, 320, 138), Find_OCF(OCF_CrewMember));
	if (!intruder) return true;
	ClearScheduleCall(nil, Scenario.ShroomCaveCheck);
	return true;
}

static const PlayerStarts = {
	Knowledge = [ToolsWorkshop, Foundry, Flagpole, Elevator, Armory, ChemicalLab, Lorry, Pickaxe, Axe, Hammer, Shovel, Barrel, Dynamite, DynamiteBox, Loam, Bucket, Sword, Metal, GoldBar, Balloon, Boompack, GrappleBow, Pipe, Pump, PowderKeg, Ropeladder, Bow, Arrow, Club, IronBomb, Javelin, Shield, InventorsLab, Sawmill, BombArrow, FireArrow, GrenadeLauncher, Torch]
};
