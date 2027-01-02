#include Library_Map

// Overhangs, floating islands, tunnels and other materials at the surface.
func InitializeMap(proplist map)
{
	Resize(150, 100);
	Draw("Earth", {Algo = MAPALGO_Turbulence, Seed = 1, Amplitude = 12, Scale = 9, Op = {Algo = MAPALGO_Rect, X = 0, Y = 50, Wdt = 150, Hgt = 50}});
	Draw("Earth", {Algo = MAPALGO_RndChecker, Seed = 2, Ratio = 15, Wdt = 7, Hgt = 4});
	Draw("Tunnel", {Algo = MAPALGO_RndChecker, Seed = 3, Ratio = 10, Wdt = 5, Hgt = 5});
	Draw("Rock", {Algo = MAPALGO_RndChecker, Seed = 4, Ratio = 10, Wdt = 6, Hgt = 2});
	return true;
}
