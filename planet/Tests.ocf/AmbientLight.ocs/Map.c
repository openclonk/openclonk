#include Library_Map

protected func InitializeMap(proplist map)
{
	map->Resize(160, 100);
	// Surface terrain with a gentle hill and solid underground.
	map->Draw("Earth", {Algo = MAPALGO_Rect, X = 0, Y = 52, Wdt = 160, Hgt = 48});
	map->Draw("Earth", {Algo = MAPALGO_Ellipse, X = 115, Y = 54, Wdt = 32, Hgt = 12});
	map->Draw("Rock", {Algo = MAPALGO_Rect, X = 0, Y = 86, Wdt = 160, Hgt = 14});
	// Underground cave with tunnel background so dynamic light can be inspected below ground.
	map->Draw("Tunnel", {Algo = MAPALGO_Rect, X = 35, Y = 68, Wdt = 90, Hgt = 16});
	return true;
}
