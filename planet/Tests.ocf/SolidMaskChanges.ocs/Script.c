/* Change the landscape in all possible ways next to solid masks that rest, except
   for DrawMatChunks. It draws one pixel too far and over masks that are there.
   Debug builds check in every frame that no resting mask has missed a change
   (C4SolidMask::Update). The end values show whether the game stays in sync. */

static const TEST_Frames = 900;

func Initialize()
{
	ClearFreeRect(0, 0, LandscapeWidth(), LandscapeHeight());
	for (var x = 30; x < LandscapeWidth(); x += 63)
		for (var y = 25; y < LandscapeHeight(); y += 41)
		{
			var slab = CreateObject(Slab, x, y);
			slab->SetPosition(x, y);
			if (Random(3) == 0) slab->SetR(Random(360));
		}
	AddTimer(Scenario.Change, 1);
	ScheduleCall(nil, Scenario.Finish, TEST_Frames);
}

func Change()
{
	// Leave some time for masks to come to rest.
	if (FrameCounter() % 100 > 80) return;
	var x = Random(LandscapeWidth()), y = Random(LandscapeHeight());
	var wdt = 1 + Random(30), hgt = 1 + Random(30);
	var material = ["Earth", "Water", "Rock", "Sand", "Tunnel", "Granite"][Random(6)];
	var slab = FindObject(Find_ID(Slab), Sort_Random());
	var kind = Random(12);
	if (kind == 0) DrawMaterialQuad(material, x, y, x + wdt, y + Random(5), x + wdt, y + hgt, x, y + hgt);
	if (kind == 1)
	{
		// Water right above a slab, usually without touching it. It must start to flow.
		x = slab->GetX() - Random(20);
		y = slab->GetY() - 6 - Random(4);
		DrawMaterialQuad("Water", x, y, x + 10, y, x + 10, y + 1, x, y + 1);
	}
	if (kind == 2) DrawMap(x, y, wdt, hgt, Format("map M { overlay { mat=%s; tex=earth; algo=rndchecker; }; };", material));
	if (kind == 3) DigFree(x, y, 1 + Random(15));
	if (kind == 4) DigFreeRect(x, y, wdt, hgt, Random(2), Random(2));
	if (kind == 5) ClearFreeRect(x, y, wdt, hgt);
	if (kind == 6) BlastFree(x, y, 1 + Random(15));
	if (kind == 7) ShakeFree(x, y, 1 + Random(15));
	if (kind == 8) for (var i = 0; i < 20; ++i) InsertMaterial(Material(material), x + Random(20), y);
	if (kind == 9) ExtractMaterialAmount(x, y, Material(material), 1 + Random(50));
	if (kind == 10) CastPXS(material, 20, 30, x, y);
	if (kind == 11)
	{
		var change = Random(4);
		if (change == 0) slab->SetR(Random(360));
		if (change == 1) slab->SetPosition(slab->GetX() + Random(3) - 1, slab->GetY() + Random(3) - 1);
		if (change == 2) slab->SetHalfVehicleSolidMask(Random(2));
		if (change == 3) slab->SetSolidMask(0, 0, 10 + Random(31), 10, 0, 0);
	}
}

func Finish()
{
	Log("Solid mask changes passed");
	RemoveTimer(Scenario.Change);
}
