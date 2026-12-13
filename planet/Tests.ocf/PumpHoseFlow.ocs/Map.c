#include Library_Map

protected func InitializeMap(proplist map)
{
	map->Resize(210, 116);
	map->Draw("Rock", {Algo = MAPALGO_Rect, X = 0, Y = 98, Wdt = 210, Hgt = 18});
	map->Draw("Brick", {Algo = MAPALGO_Rect, X = 0, Y = 89, Wdt = 210, Hgt = 9});
	map->Draw("Brick", {Algo = MAPALGO_Rect, X = 96, Y = 71, Wdt = 18, Hgt = 18});
	map->Draw("Brick", {Algo = MAPALGO_Rect, X = 51, Y = 49, Wdt = 16, Hgt = 40});
	map->Draw("Brick", {Algo = MAPALGO_Rect, X = 143, Y = 49, Wdt = 16, Hgt = 40});
	return true;
}
