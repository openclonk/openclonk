/*
 * OpenClonk, http://www.openclonk.org
 *
 * Copyright (c) 2026, The OpenClonk Team and contributors
 *
 * Distributed under the terms of the ISC license; see accompanying file
 * "COPYING" for details.
 *
 * "Clonk" is a registered trademark of Matthes Bender, used with permission.
 * See accompanying file "TRADEMARK" for details.
 *
 * To redistribute this file separately, substitute the full license texts
 * for the above references.
 */

#include "C4Include.h"
#include "landscape/fow/C4FoWAmbientMap.h"

#include <gtest/gtest.h>

#include <cmath>
#include <random>

namespace
{

constexpr double Radius = 50., Coverage = .25;

// A landscape of lit and dark pixels, with an ambient map that is only told about the changes
class World
{
public:
	World(int w, int h, bool wrap_x, bool wrap_y, int max_size = 10000)
		: Wdt(w), Hgt(h), SizeX(std::min((w + 9) / 10, max_size)), SizeY(std::min((h + 9) / 10, max_size)),
		  WrapX(wrap_x), WrapY(wrap_y), Lit(w * h), Ambient(SizeX * SizeY)
	{
		// Bright upper half
		std::fill(Lit.begin(), Lit.begin() + w * (h / 2), 1);
		Map.Init(w, h, SizeX, SizeY, wrap_x, wrap_y, Radius, Coverage);
		Update(C4Rect(0, 0, w, h));
	}

	void Fill(C4Rect area, bool lit)
	{
		area.Intersect(C4Rect(0, 0, Wdt, Hgt));
		for (int y = area.y; y < area.y + area.Hgt; ++y)
			for (int x = area.x; x < area.x + area.Wdt; ++x)
				Lit[y * Wdt + x] = lit;
		Update(area);
	}

	// Number of replaced texels
	int Update(const C4Rect &area)
	{
		int count = 0;
		Map.Update(area,
			[&](int x, int y)
			{
				EXPECT_TRUE(C4Rect(0, 0, Wdt, Hgt).Contains(x, y));
				return Lit[y * Wdt + x];
			},
			[&](const C4Rect &texels, const std::vector<float> &intensities)
			{
				ASSERT_EQ(intensities.size(), static_cast<size_t>(texels.Wdt * texels.Hgt));
				for (int y = 0; y < texels.Hgt; ++y)
					for (int x = 0; x < texels.Wdt; ++x)
						Ambient.at((texels.y + y) * SizeX + texels.x + x) = intensities[y * texels.Wdt + x];
				count += texels.Wdt * texels.Hgt;
			});
		return count;
	}

	// Calculates everything anew, straight from the landscape
	std::vector<float> Reference() const
	{
		const double zoom_x = double(Wdt) / SizeX, zoom_y = double(Hgt) / SizeY;
		const double R = Radius / sqrt(zoom_x * zoom_y);
		const auto light = [&](int x, int y)
		{
			int lx = int(std::floor((x + .5) * zoom_x)), ly = int(std::floor((y + .5) * zoom_y));
			if (WrapX) lx = (lx % Wdt + Wdt) % Wdt;
			if (WrapY) ly = (ly % Hgt + Hgt) % Hgt;
			return Lit[Clamp(ly, 0, Hgt - 1) * Wdt + Clamp(lx, 0, Wdt - 1)] != 0;
		};
		const double norm = Sum(0, 0, R, [](int, int) { return true; }) * Coverage;
		std::vector<float> result;
		for (int y = 0; y < SizeY; ++y)
			for (int x = 0; x < SizeX; ++x)
				result.push_back(static_cast<float>(std::min(Sum(x, y, R, light) / norm, 1.0)));
		return result;
	}

	const int Wdt, Hgt, SizeX, SizeY;
	const bool WrapX, WrapY;
	std::vector<uint8_t> Lit;
	std::vector<float> Ambient;

private:
	C4FoWAmbientMap Map;

	template<typename Light>
	static double Sum(int x0, int y0, double R, Light light)
	{
		double d = 0.;
		for (int y = 1; y <= int(R); ++y)
		{
			for (int x = 1; x <= int(sqrt(R * R - y * y)); ++x)
			{
				const double l = sqrt(x * x + y * y);
				if (light(x0 + x, y0 + y)) d += 1. / l;
				if (light(x0 + x, y0 - y)) d += 1. / l;
				if (light(x0 - x, y0 - y)) d += 1. / l;
				if (light(x0 - x, y0 + y)) d += 1. / l;
			}
			if (light(x0 + y, y0)) d += 1. / y;
			if (light(x0 - y, y0)) d += 1. / y;
			if (light(x0, y0 + y)) d += 1. / y;
			if (light(x0, y0 - y)) d += 1. / y;
		}
		if (light(x0, y0)) d += 2 * sqrt(M_PI);
		return d;
	}
};

void TestChanges(World world)
{
	ASSERT_EQ(world.Ambient, world.Reference());
	std::mt19937 rng(1);
	const auto random = [&](int range) { return static_cast<int>(rng() % range); };
	for (int i = 0; i < 150; ++i)
	{
		// Mostly small changes, all over the map and beyond its edges
		const int size = i % 10 ? 25 : 200;
		const C4Rect area(random(world.Wdt + 20) - 10, random(world.Hgt + 20) - 10, 1 + random(size), 1 + random(size));
		world.Fill(area, random(2));
		ASSERT_EQ(world.Ambient, world.Reference()) << "after change " << i;
	}
	// The corners, where the circle leaves the map
	for (int x : { 0, world.Wdt - 15 })
		for (int y : { 0, world.Hgt - 15 })
			for (bool lit : { false, true, false })
			{
				world.Fill(C4Rect(x, y, 15, 15), lit);
				ASSERT_EQ(world.Ambient, world.Reference()) << "corner " << x << "," << y;
			}
}

} // anonymous namespace

TEST(C4FoWAmbientMapTest, ChangesMatchFullCalculation)
{
	TestChanges(World(400, 300, false, false));
	TestChanges(World(403, 291, false, false));
}

TEST(C4FoWAmbientMapTest, ChangesReachAcrossSeams)
{
	TestChanges(World(400, 300, true, false));
	TestChanges(World(400, 300, false, true));
	TestChanges(World(403, 291, true, true));
	// The circle is larger than the world
	TestChanges(World(40, 60, true, true));
}

TEST(C4FoWAmbientMapTest, ReducedTextureSize)
{
	TestChanges(World(800, 300, false, false, 40));
	// Not even the neighbouring texel is in range
	TestChanges(World(800, 700, true, false, 5));
}

TEST(C4FoWAmbientMapTest, OnlyReplacesAffectedTexels)
{
	World world(4000, 400, false, false);
	// Nothing changed
	EXPECT_EQ(world.Update(C4Rect(0, 0, 4000, 400)), 0);
	// The cell of texel (100, 30) samples pixel (1005, 305)
	world.Lit[304 * 4000 + 1005] = world.Lit[305 * 4000 + 1004] = 1;
	EXPECT_EQ(world.Update(C4Rect(990, 290, 30, 30)), 0);
	world.Lit[305 * 4000 + 1005] = 1;
	EXPECT_EQ(world.Update(C4Rect(1005, 305, 1, 1)), 11 * 11);
	EXPECT_EQ(world.Ambient, world.Reference());
}
