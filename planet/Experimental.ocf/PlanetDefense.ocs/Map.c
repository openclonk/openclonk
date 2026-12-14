#include Library_Map

protected func InitializeMap(proplist map)
{
	// Keep the terrain anchored to the core when adding more sky.
	var base = map.Hgt - 72;
	// A level landing area across the seam and rolling hills elsewhere.
	for (var x = 0; x < map.Wdt; ++x)
	{
		var a = x * 360 / map.Wdt;
		var y = base + 31 + Sin(5*a, 5) + Sin(11*a, 2) + Sin(23*a, 1);
		if (x < 68 || x >= map.Wdt - 68) y = base + 31;
		Draw("Earth", {Algo = MAPALGO_Rect, X = x, Y = y, Wdt = 1, Hgt = map.Hgt - y});
		y += 12 + Cos(7*a, 4);
		Draw("Rock", {Algo = MAPALGO_Rect, X = x, Y = y, Wdt = 1, Hgt = map.Hgt - y});
		y = base + 58 + Sin(8*a, 3);
		Draw("Granite", {Algo = MAPALGO_Rect, X = x, Y = y, Wdt = 1, Hgt = map.Hgt - y});
	}
	var materials = ["Tunnel", "Ore", "Earth-earth_root", "Coal", "Gold"];
	for (var i = 0; i < 84; ++i)
		Draw(materials[Random(GetLength(materials))], {Algo = MAPALGO_Ellipse,
			X = RandomX(11, map.Wdt - 11), Y = base + RandomX(44, 58), Wdt = RandomX(4, 10), Hgt = RandomX(2, 5)});
	// Seal the core with a continuous, uneven layer of indestructible rock.
	for (var x = 0; x < map.Wdt; x += 5)
	{
		var depth = RandomX(1, 3);
		Draw("Everrock", {Algo = MAPALGO_Rect, X = x, Y = map.Hgt - depth, Wdt = 5, Hgt = depth});
	}
	return true;
}
