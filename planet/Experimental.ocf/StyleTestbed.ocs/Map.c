/**
	Style Testbed
	Art calibration map with:
	  1. Flat surface terrace (y = 0..38) for structures, vegetation, tools, and Clonks.
	  2. Material swatch strip (y = 38..62) comparing core terrain textures side by side.
	  3. Torchlit tunnel & brickback gallery (y = 62..78) for cave figure-ground readability.
	  4. Natural blended underground cross-section (y = 78..110) with veins and contained water.
*/

#include Library_Map

protected func InitializeMap(proplist map)
{
	var map_w = map.Wdt;
	var map_h = map.Hgt;

	// Base earth fill below the surface terrace (map_y = 38 -> world_y = 304).
	var ground = {Algo = MAPALGO_Rect, X = 0, Y = 38, Wdt = map_w, Hgt = map_h - 38};
	Draw("Earth-earth", ground);

	// 1. Material swatch strip (map_y = 40..58): 15 columns of 12 map px each (96 world px).
	var swatches = [
		"Earth-earth",
		"Earth-earth_root",
		"Earth-earth_spongy",
		"Rock-rock",
		"Rock-rock_smooth",
		"Granite-granite",
		"Everrock-everrock",
		"Coal-coal",
		"Ore-ore",
		"Gold-gold",
		"Firestone-firestone",
		"Brick-brick",
		"Sand-sand",
		"Snow-snow1",
		"Ice-ice2"
	];

	var col_w = map_w / GetLength(swatches);
	for (var i = 0; i < GetLength(swatches); ++i)
	{
		var rect = {Algo = MAPALGO_Rect, X = i * col_w, Y = 40, Wdt = col_w, Hgt = 18};
		Draw(swatches[i], rect);
	}

	// 2. Recessed underground gallery (map_y = 62..76) with Tunnel & BrickBack backgrounds.
	var left_tunnel = {Algo = MAPALGO_Rect, X = 12, Y = 62, Wdt = 74, Hgt = 13};
	Draw("Tunnel-tunnel", left_tunnel);

	var right_tunnel = {Algo = MAPALGO_Rect, X = 86, Y = 62, Wdt = 74, Hgt = 13};
	Draw("Tunnel-brickback", right_tunnel);

	// Brick arch floor under the gallery for clean footing.
	var gallery_floor = {Algo = MAPALGO_Rect, X = 10, Y = 75, Wdt = 152, Hgt = 3};
	Draw("Brick-brick", gallery_floor);

	// Surface entrance shaft down into the gallery (left side).
	var shaft = {Algo = MAPALGO_Rect, X = 16, Y = 38, Wdt = 8, Hgt = 26};
	Draw("Tunnel-tunnel", shaft);

	// 3. Natural blended underground cross-section (map_y = 78..110).
	var deep_rect = {Algo = MAPALGO_Rect, X = 0, Y = 78, Wdt = map_w, Hgt = map_h - 78};
	var deep_rock = {Algo = MAPALGO_Turbulence, Iterations = 3, Amplitude = [6, 6], Seed = 42, Op = deep_rect};
	deep_rock = {Algo = MAPALGO_And, Op = [deep_rect, deep_rock]};
	Draw("Rock-rock", deep_rock);

	var bottom_granite = {Algo = MAPALGO_Rect, X = 0, Y = 96, Wdt = map_w, Hgt = map_h - 96};
	bottom_granite = {Algo = MAPALGO_Turbulence, Iterations = 3, Amplitude = [4, 4], Seed = 101, Op = bottom_granite};
	bottom_granite = {Algo = MAPALGO_And, Op = [deep_rect, bottom_granite]};
	Draw("Granite-granite", bottom_granite);

	// Mineral veins inside the natural section.
	DrawMaterial("Coal-coal", deep_rect, 4, 10);
	DrawMaterial("Ore-ore", deep_rect, 4, 10);
	DrawMaterial("Gold-gold", deep_rect, 3, 12);
	DrawMaterial("Rock-rock_smooth", deep_rect, 3, 14);

	// Small contained water basin on the right side of the natural cave.
	var water_basin_wall = {Algo = MAPALGO_Rect, X = 132, Y = 82, Wdt = 30, Hgt = 14};
	Draw("Rock-rock", water_basin_wall);
	var water_basin = {Algo = MAPALGO_Rect, X = 135, Y = 82, Wdt = 24, Hgt = 10};
	Draw("Water-water", water_basin);

	return true;
}
