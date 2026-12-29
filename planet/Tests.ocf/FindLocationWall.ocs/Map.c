#include Library_Map

// Walls in all distances and directions: big open areas, small caves, tunnels and liquids.
func InitializeMap(proplist map)
{
	Resize(160, 120);
	Draw("Earth", {Algo = MAPALGO_Turbulence, Seed = 1, Amplitude = 10, Scale = 10, Op = {Algo = MAPALGO_Rect, X = 20, Y = 50, Wdt = 100, Hgt = 60}});
	Draw("Tunnel", {Algo = MAPALGO_And, Op = [Duplicate("Earth"), {Algo = MAPALGO_Turbulence, Seed = 2, Amplitude = 6, Scale = 6, Op = {Algo = MAPALGO_RndChecker, Seed = 3, Ratio = 40, Wdt = 8, Hgt = 5}}]});
	Draw("Rock", {Algo = MAPALGO_RndChecker, Seed = 4, Ratio = 3, Wdt = 2, Hgt = 2});
	Draw("Water", nil, [70, 60, 30, 12]);
	return true;
}
