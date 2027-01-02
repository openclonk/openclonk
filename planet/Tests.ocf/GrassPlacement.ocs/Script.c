// Both functions must place grass at every point of their raster (every 9th
// column, every 3rd row) that is sky with earth 3 pixels below.

global func CheckGrass(string test, array actual, int x1, int x2, int y1, int y2)
{
	// Slow but obvious search. An amount of 100 or more places grass everywhere.
	var expected = [];
	for (var x = x1; x < x2; x += 9)
		for (var y = y1; y < y2; y += 3)
			if (Global->GetMaterial(x, y) == Material("Sky") && Global->GetMaterial(x, y + 3) == Material("Earth"))
				PushBack(expected, Format("%d/%d", x, y + 1));
	if (GetLength(expected) < 5) FatalError(Format("%s: useless test area", test));
	if (GetLength(actual) != GetLength(expected))
		FatalError(Format("%s: placed %d instead of %d", test, GetLength(actual), GetLength(expected)));
	for (var i = 0; i < GetLength(expected); ++i)
	{
		// CreateObjectAbove puts the bottom of the shape at the given position.
		var grass = actual[i], pos = Format("%d/%d", grass->GetX(), grass->GetY() + g_grass_bottom);
		if (pos != expected[i])
			FatalError(Format("%s: placed %s instead of %s", test, pos, expected[i]));
		grass->RemoveObject();
	}
	Log("%s passed: %d placed", test, GetLength(expected));
}

static g_grass_bottom;

global func AllGrass() { return FindObjects(Find_ID(Grass), Sort_Func("ObjectNumber")); }

func Initialize()
{
	var wdt = LandscapeWidth(), hgt = LandscapeHeight();
	var probe = CreateObjectAbove(Grass, 100, 100);
	g_grass_bottom = 100 - probe->GetY();
	probe->RemoveObject();

	PlaceGrass(100);
	CheckGrass("PlaceGrass", AllGrass(), 0, wdt, 0, hgt);
	PlaceGrass(100, 50, 400, 101, 333);
	CheckGrass("PlaceGrass in an area", AllGrass(), 50, 400, 101, 333);
	// The area is always given in global coordinates.
	var stone = CreateObject(Rock, 77, 55);
	stone->PlaceGrass(100, 50, 400, 101, 333);
	CheckGrass("PlaceGrass by an object", AllGrass(), 50, 400, 101, 333);
	CheckGrass("Place", Grass->Place(100), 0, wdt + 1, 0, hgt + 1);
	CheckGrass("Place in an area", Grass->Place(100, Rectangle(50, 101, 350, 232)), 50, 401, 101, 334);
	PlaceGrass(0);
	if (GetLength(AllGrass())) FatalError("Placed grass with amount 0");
}
