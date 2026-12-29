#include Library_Map

// Library_Map.DrawSpots only looks at the surroundings of each spot. It works on
// a stand-in for a layer here, which draws every spot a second time by evaluating
// the whole layer. Both must be equal.

local num_spots;

func InitializeMap(proplist map)
{
	num_spots = 0;
	Resize(56, 40);
	for (var rect in [nil, [0, 0, 56, 40], [20, 12, 18, 14], [-10, -10, 32, 28], [40, 24, 50, 50]])
	{
		CheckSpots(8, nil, nil, rect);
		CheckSpots(5, [20, 60], [4, 8], rect);
		CheckSpots(5, [4, 8], [20, 60], rect);
		CheckSpots(8, 2, 2, rect);
		CheckSpots(8, 3, 4, rect);
		CheckSpots(3, 1, 1, rect); // sizes of zero, which the algorithms replace by defaults
		CheckSpots(3, 30, 1, rect);
		CheckSpots(5, [10, 14], [10, 14], rect, ["Earth", "Rock"]);
	}
	// 225 spots, minus those for which no material was left in small areas
	if (num_spots < 150) FatalError(Format("Only %d spots checked", num_spots));
	Log("Map spots passed: %d checked", num_spots);
	return true;
}

func CheckSpots(int num, sizex, sizey, array rect, inmat)
{
	var layer = CreateLayer("Earth");
	layer->Draw("Tunnel", {Algo = MAPALGO_RndChecker, Ratio = 10, Wdt = 6, Hgt = 5});
	layer->Draw("Rock", {Algo = MAPALGO_RndChecker, Ratio = 10, Wdt = 4, Hgt = 3});
	var checked_layer =
	{
		Wdt = layer.Wdt,
		Hgt = layer.Hgt,
		layer = layer,
		rect = rect,
		inmat = inmat ?? "Earth",
		num_checked = 0,
		no_material_left = false,
		DrawSpots = this.DrawSpots,
		FindPosition = this.CheckedFindPosition,
		GetPixelCount = this.CheckedGetPixelCount,
		Duplicate = this.CheckedDuplicate,
		Draw = this.CheckedDraw,
	};
	checked_layer->DrawSpots("Coal", num, sizex, sizey, rect, inmat);
	if (checked_layer.num_checked != num && !checked_layer.no_material_left)
		FatalError(Format("Only %d of %d spots drawn", checked_layer.num_checked, num));
	if (!layer->GetPixelCount("Coal")) FatalError("Nothing drawn");
	num_spots += checked_layer.num_checked;
}

func CheckedFindPosition(proplist pos, mask, array rect)
{
	var found = this.layer->FindPosition(pos, mask, rect);
	if (!found) this.no_material_left = true;
	return found;
}

func CheckedGetPixelCount(mask, array rect) { return this.layer->GetPixelCount(mask, rect); }

func CheckedDuplicate(mask, array rect) { return this.layer->Duplicate(mask, rect); }

func CheckedDraw(string mat, proplist algo, array rect)
{
	// The algorithm consists of a material mask and the turbulent spot. The same seed gives the same spot again.
	var spot = algo.Op[1];
	spot.Seed = 1 + Random(65535);
	var full = this.layer->Duplicate("*");
	full->Draw(mat, {Algo = MAPALGO_And, Op = [this.layer->Duplicate(this.inmat), spot]}, this.rect);
	this.layer->Draw(mat, algo, rect);
	for (var y = 0; y < this.Hgt; ++y)
		for (var x = 0; x < this.Wdt; ++x)
			if (this.layer->GetPixel(x, y) != full->GetPixel(x, y))
				FatalError(Format("Spot of %d x %d at %d/%d differs at %d/%d", spot.Op.Wdt, spot.Op.Hgt, spot.Op.X, spot.Op.Y, x, y));
	++this.num_checked;
	return true;
}
