/**
	Profile Slice map
	Rolling earth with ore/coal/rock specks, a lake and a granite floor.
*/

#include Library_Map

protected func InitializeMap(proplist map)
{
	map->Resize(200, 90);

	var ground = {Algo = MAPALGO_Rect, X = 0, Y = 40, Wdt = 200, Hgt = 50};
	ground = {Algo = MAPALGO_Turbulence, Amplitude = 12, Scale = 14, Iterations = 3, Seed = 4242, Op = ground};
	map->Draw("Earth", ground);
	map->DrawMaterial("Earth-earth_spongy", ground, 3, 20);
	map->DrawMaterial("Rock", ground, 3, 10);
	map->DrawMaterial("Coal", ground, 3, 6);
	map->DrawMaterial("Ore", ground, 3, 6);
	map->DrawMaterial("Gold", ground, 2, 3);

	// A lake on the right side and a tunnel system on the left.
	map->Draw("Water", {Algo = MAPALGO_Ellipse, X = 150, Y = 46, Wdt = 22, Hgt = 10});
	map->Draw("Tunnel", {Algo = MAPALGO_Ellipse, X = 45, Y = 62, Wdt = 25, Hgt = 5});

	// Indestructible floor so nothing falls out of the map.
	map->Draw("Granite", {Algo = MAPALGO_Rect, X = 0, Y = 86, Wdt = 200, Hgt = 4});
	return true;
}
