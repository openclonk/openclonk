#include Library_Map

// One island straddles the left and right edges. The keel of the
// other island crosses the bottom edge and continues at the top.
protected func InitializeMap(proplist map)
{
	for (var x in [0, map.Wdt])
	{
		Draw("Earth", {Algo = MAPALGO_Polygon,
			X = [x-39,x-32,x-19,x-11,x+15,x+22,x+34,x+39,x+30,x+14,x+5,x-11,x-27],
			Y = [32,29,29,28,28,29,29,32,39,41,46,43,40]});
		Draw("Earth-earth_root", {Algo = MAPALGO_Ellipse, X = x, Y = 32, Wdt = 16, Hgt = 3});
		Draw("Rock", {Algo = MAPALGO_Polygon,
			X = [x-21,x-7,x+6,x+16,x+23,x+9,x+1,x-13],
			Y = [39,36,38,36,40,47,49,44]});
		// This reservoir crosses the horizontal seam under the base.
		Draw("Water", {Algo = MAPALGO_Ellipse, X = x, Y = 34, Wdt = 19, Hgt = 3});
		Draw("Gold", {Algo = MAPALGO_Ellipse, X = x, Y = 41, Wdt = 5, Hgt = 2});
	}

	Draw("Earth", {Algo = MAPALGO_Polygon,
		X = [19,26,41,49,68,81,99,108,98,80,63,46,28],
		Y = [60,57,57,54,54,57,57,60,65,68,68,67,65]});
	for (var y in [0, map.Hgt])
	{
		Draw("Rock-rock_smooth", {Algo = MAPALGO_Polygon,
			X = [34,51,64,75,93,80,70,64,54,48],
			Y = [y-7,y-10,y-8,y-11,y-7,y-2,y+3,y+9,y+5,y+1]});
		Draw("Amethyst", {Algo = MAPALGO_Ellipse, X = 61, Y = y, Wdt = 5, Hgt = 4});
		Draw("Ruby", {Algo = MAPALGO_Ellipse, X = 70, Y = y-2, Wdt = 3, Hgt = 4});
	}
	Draw("Water", {Algo = MAPALGO_Ellipse, X = 62, Y = 60, Wdt = 21, Hgt = 3});
	return true;
}
