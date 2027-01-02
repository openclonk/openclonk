// Loc_Wall must return the last free pixel before the first solid pixel within
// 100 pixels, relative to the calling object. The search area is a single point
// here, so the result does not depend on random numbers.

static g_test_walls, g_test_misses, g_test_blocked;

// Slow but obvious search.
global func FindWallSlowly(int x, int y, int dx, int dy)
{
	if (GBackSolid(x, y)) return nil;
	for (var i = 0; i < 100; ++i)
	{
		if (GBackSolid(x + dx, y + dy)) return [x, y];
		x += dx;
		y += dy;
	}
	return nil;
}

global func IsTestWallRock(int x, int y) { return GetMaterial(x, y) == Material("Rock"); }

global func CheckWallSearch(int x, int y, int cnat, bool rock)
{
	// Opposite directions: one of both is chosen by random.
	var xdirs = [0], ydirs = [0];
	if (cnat & CNAT_Right) xdirs = [1];
	if (cnat & CNAT_Left) xdirs = [-1];
	if ((cnat & CNAT_Left) && (cnat & CNAT_Right)) xdirs = [-1, 1];
	if (cnat & CNAT_Bottom) ydirs = [1];
	if (cnat & CNAT_Top) ydirs = [-1];
	if ((cnat & CNAT_Top) && (cnat & CNAT_Bottom)) ydirs = [-1, 1];

	var wall = Loc_Wall(cnat);
	if (rock) wall = Loc_Wall(cnat, Loc_Func(Global.IsTestWallRock));
	var pos = FindLocation(Loc_InWallTestPoint(x, y), wall, Loc_MaxTries(1));

	var matches = false, text = "";
	for (var dx in xdirs) for (var dy in ydirs)
	{
		var expected = FindWallSlowly(x, y, dx, dy);
		// Conditions are always checked in global coordinates.
		if (expected && rock && !Global->IsTestWallRock(expected[0] + dx, expected[1] + dy)) expected = nil;
		if (expected && pos && expected[0] == pos.x && expected[1] == pos.y) matches = true;
		if (!expected && !pos) matches = true;
		text = Format("%s %v", text, expected);
	}
	if (!matches)
		FatalError(Format("Wall search from %d/%d, cnat %d, object %v: got %v, expected one of%s", x, y, cnat, this, pos, text));
	if (GBackSolid(x, y)) ++g_test_blocked;
	else if (pos) ++g_test_walls;
	else ++g_test_misses;
}

// Area of a single point. Loc_InRect would check the point again after the wall was found.
global func Loc_InWallTestPoint(int x, int y)
{
	return Loc_InArea({ GetRandomPoint = Global.GetWallTestPoint, IsPointContained = Global.IsWallTestPoint, x = x, y = y });
}

global func GetWallTestPoint(proplist out)
{
	out.x = this.x;
	out.y = this.y;
	return true;
}

global func IsWallTestPoint() { return true; }

func Initialize()
{
	g_test_walls = g_test_misses = g_test_blocked = 0;
	var wdt = LandscapeWidth(), hgt = LandscapeHeight();
	var stone = CreateObject(Rock, 130, 70);
	for (var cnat = 1; cnat < 16; ++cnat)
	{
		for (var i = 0; i < 300; ++i)
		{
			var x = Random(wdt), y = Random(hgt);
			CheckWallSearch(x, y, cnat, i % 3 == 0);
			stone->CheckWallSearch(x, y, cnat, i % 3 == 0);
		}
		// At and beyond the borders, two of which are open and two are closed.
		for (var x in [-101, -100, -1, 0, 1, 99, 100, wdt - 101, wdt - 100, wdt - 1, wdt, wdt + 1])
			for (var y in [-101, -100, -1, 0, 1, 99, 100, hgt - 101, hgt - 100, hgt - 1, hgt, hgt + 1])
				CheckWallSearch(x, y, cnat);
	}
	// The wall may be 100 pixels away but not 101.
	DrawMaterialQuad("Sky", 0, 0, 0, 120, 300, 120, 300, 0);
	DrawMaterialQuad("Rock", 200, 0, 200, 40, 220, 40, 220, 0);
	var x = 199;
	while (!GBackSolid(x, 20)) ++x;
	var at_limit = FindLocation(Loc_InWallTestPoint(x - 100, 20), Loc_Wall(CNAT_Right), Loc_MaxTries(1));
	if (!at_limit || at_limit.x != x - 1 || at_limit.y != 20) FatalError("Wall in 100 pixels not found");
	if (FindLocation(Loc_InWallTestPoint(x - 101, 20), Loc_Wall(CNAT_Right), Loc_MaxTries(1))) FatalError("Wall in 101 pixels found");
	// Without enough hits of every kind this test would not say much.
	if (g_test_walls < 1000 || g_test_misses < 1000 || g_test_blocked < 1000)
		FatalError(Format("Useless map: %d walls, %d misses, %d blocked", g_test_walls, g_test_misses, g_test_blocked));
	Log("Wall search passed: %d walls, %d misses, %d blocked", g_test_walls, g_test_misses, g_test_blocked);
}
