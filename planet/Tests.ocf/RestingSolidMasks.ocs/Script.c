/* The solid mask of an object that does not move is only taken out and put
   back if that can have an effect. Check that a resting mask notices changes
   of the landscape, of itself and of its neighbours. */

func Check(bool condition, string test)
{
	if (!condition) FatalError(Format("RestingSolidMasks failed at %s", test));
}

func CreateSlab(int x, int y)
{
	var slab = CreateObject(Slab, x, y);
	slab->SetPosition(x, y);
	return slab;
}

func CreatePair(int x, bool remove_resting_first)
{
	DrawMaterialQuad("Earth", x - 10, 230, x + 30, 230, x + 30, 250, x - 10, 250);
	var resting = CreateSlab(x, 240);
	var incoming = CreateSlab(x + 60, 240);
	var pair = { x = x, incoming = incoming, first = incoming, last = resting };
	if (remove_resting_first) { pair.first = resting; pair.last = incoming; }
	return pair;
}

static slabs;

func Initialize()
{
	ClearFreeRect(0, 0, LandscapeWidth(), LandscapeHeight());
	// Slabs are 40x10 pixels, centered around the object.
	slabs = {};
	slabs.wet = CreateSlab(40, 60);
	slabs.loose = CreateSlab(40, 120);
	slabs.half = CreateSlab(40, 180);
	slabs.size = CreateSlab(40, 240);
	slabs.filled = CreateSlab(120, 60);
	slabs.dug = CreateSlab(120, 120);
	slabs.rotated = CreateSlab(120, 180);
	slabs.rotated->SetR(90);
	slabs.below = CreateSlab(200, 60);
	slabs.above = CreateSlab(220, 60);
	slabs.half_below = CreateSlab(200, 120);
	slabs.half_below->SetHalfVehicleSolidMask(true);
	slabs.half_above = CreateSlab(220, 120);
	slabs.inside = CreateSlab(200, 180);
	slabs.outside = CreateSlab(200, 180);
	// Let both pairs settle apart before moving the right slabs onto the left ones.
	slabs.pairs = [CreatePair(200, true), CreatePair(320, false)];
	DrawMaterialQuad("Earth", 100, 115, 140, 115, 140, 135, 100, 135);
	slabs.slow = CreateSlab(320, 60);
	slabs.lift = CreateSlab(320, 120);
	slabs.rider = CreateObject(Rock, 320, 50);
	slabs.lift_rider = CreateObject(Rock, 320, 110);
	ScheduleCall(nil, Scenario.StartMoving, 40);
	ScheduleCall(nil, Scenario.Change, 60);
}

func StartMoving()
{
	Check(slabs.rider->GetContact(-1, CNAT_Bottom) && slabs.lift_rider->GetContact(-1, CNAT_Bottom), "riders standing");
	slabs.rider_offset = slabs.rider->GetX(100) - slabs.slow->GetX(100);
	slabs.lift_offset = slabs.lift_rider->GetY() - slabs.lift->GetY();
	// far below one pixel per frame
	slabs.slow->SetXDir(3, 100);
	slabs.lift->SetYDir(-3, 100);
}

func Change()
{
	for (var pair in slabs.pairs)
		pair.incoming->SetPosition(pair.x + 20, 240);

	// None of these changes checks for instable material on its own.
	DrawMaterialQuad("Water", 35, 45, 45, 45, 45, 55, 35, 55);
	Check(GetMaterial(40, 46) == Material("Water"), "water drawn");
	DrawMaterialQuad("Earth", 19, 120, 20, 120, 20, 121, 19, 121);
	Check(GetMaterial(19, 120) == Material("Earth"), "loose pixel drawn");

	slabs.half->SetHalfVehicleSolidMask(true);
	slabs.size->SetSolidMask(0, 0, 10, 10, 0, 0);
	Check(GBackSolid(25, 240) && !GBackSolid(35, 240), "new mask rectangle");

	DrawMaterialQuad("Earth", 100, 50, 140, 50, 140, 70, 100, 70);
	ClearFreeRect(100, 115, 20, 20);
	Check(GetMaterial(120, 180) == Material("Vehicle") && !GBackSolid(105, 180), "rotated mask");
	DrawMaterialQuad("Earth", 110, 170, 130, 170, 130, 190, 110, 190);

	ScheduleCall(nil, Scenario.CheckChanges, 40);
}

func CheckChanges()
{
	Check(GetMaterial(40, 46) != Material("Water"), "water flowing off");
	Check(GetMaterial(19, 120) != Material("Earth"), "loose pixel falling");
	Check(GetMaterial(40, 180) == Material("HalfVehicle"), "permeable mask");
	Check(GBackSolid(25, 240) && !GBackSolid(35, 240), "kept mask rectangle");

	for (var name in ["filled", "dug", "rotated"])
	{
		Check(GetMaterial(slabs[name]->GetX(), slabs[name]->GetY()) == Material("Vehicle"), Format("%s mask", name));
		slabs[name]->RemoveObject();
	}
	Check(GetMaterial(105, 60) == Material("Earth") && GetMaterial(135, 60) == Material("Earth"), "filled below mask");
	Check(!GBackSolid(105, 120) && GetMaterial(135, 120) == Material("Earth"), "dug below mask");
	Check(GetMaterial(120, 180) == Material("Earth") && !GBackSolid(120, 195), "filled below rotated mask");

	// Remove one of two overlapping masks.
	for (var pair in slabs.pairs)
	{
		Check(GetMaterial(pair.x + 35, 240) == Material("Vehicle") && !GBackSolid(pair.x + 60, 240), "slab moved into overlap");
		pair.first->RemoveObject();
		Check(GetMaterial(pair.x + 10, 240) == Material("Vehicle"), "late overlap still covered");
	}
	slabs.below->RemoveObject();
	Check(GBackSolid(205, 60) && GBackSolid(235, 60) && !GBackSolid(185, 60), "upper mask");
	slabs.half_above->RemoveObject();
	Check(GetMaterial(205, 120) == Material("HalfVehicle") && !GBackSolid(235, 120), "lower mask");
	slabs.inside->RemoveObject();
	Check(GBackSolid(185, 180) && GBackSolid(215, 180), "covering mask");
	ScheduleCall(nil, Scenario.CheckOverlap, 20);
}

func CheckOverlap()
{
	for (var pair in slabs.pairs)
	{
		Check(GetMaterial(pair.x + 10, 240) == Material("Vehicle"), "late overlap stayed covered");
		pair.last->RemoveObject();
		// Check every pixel in the 20x10 intersection.
		for (var x = pair.x; x < pair.x + 20; ++x)
			for (var y = 235; y < 245; ++y)
				Check(GetMaterial(x, y) == Material("Earth"), Format("earth restored at %d,%d after late overlap", x, y));
	}
	Check(GBackSolid(205, 60) && GetMaterial(205, 120) == Material("HalfVehicle") && GBackSolid(200, 180), "remaining masks");
	slabs.above->RemoveObject();
	slabs.half_below->RemoveObject();
	slabs.outside->RemoveObject();
	Check(!GBackSolid(205, 60) && !GBackSolid(205, 120) && !GBackSolid(200, 180), "background of overlapping masks");
	ScheduleCall(nil, Scenario.CheckRiders, 240);
}

func CheckRiders()
{
	Check(slabs.slow->GetX() > 325 && slabs.lift->GetY() < 115, "slow movement");
	Check(Abs(slabs.rider->GetX(100) - slabs.slow->GetX(100) - slabs.rider_offset) <= 10, "horizontal rider");
	Check(Abs(slabs.lift_rider->GetY() - slabs.lift->GetY() - slabs.lift_offset) <= 1, "vertical rider");
	Log("Resting solid masks passed");
}
