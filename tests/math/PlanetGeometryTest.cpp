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

#include "game/C4PlanetGeometry.h"
#include <gtest/gtest.h>

TEST(PlanetGeometry, UprightAtGameZoom)
{
	C4PlanetGeometry g;
	g.Configure(2048, 288, 1024, 114, 114, 320, 180, 4);
	float x, y;
	g.Project(0, 114, x, y);
	EXPECT_FLOAT_EQ(x, 640);
	EXPECT_FLOAT_EQ(y, 360);
	g.Project(1, 114, x, y);
	EXPECT_NEAR(x, 644, .01);
	g.Project(0, 115, x, y);
	EXPECT_NEAR(y, 364, .01);
	EXPECT_LT(g.halfWidth, 256);
}

TEST(PlanetGeometry, FocusScaleAndPickingStayStableDuringAscent)
{
	for (float inner : {0.f, 162.f, 1024.f})
		for (float scale : {.5f, 1.f, 2.f, 4.f})
		{
			C4PlanetGeometry ground;
			ground.Configure(2048, 3312, inner, 3148, 3148, 1280 / scale, 720 / scale, scale);
			for (float focus : {3180.f, 3118.f, 2992.f, 2250.f, 100.f})
			{
				C4PlanetGeometry flight;
				flight.Configure(2048, 3312, inner, 3148, focus, 1280 / scale, 720 / scale, scale);
				for (float dx : {-50.f, 0.f, 50.f})
					for (float dy : {-30.f, 0.f, 30.f})
					{
						float x, y, fx, fy, pickedX, pickedY;
						ground.Project(dx, 3148 + dy, x, y);
						flight.Project(dx, focus + dy, fx, fy);
						EXPECT_NEAR(fx, x, .002f);
						EXPECT_NEAR(fy, y, .002f);
						flight.Unproject(x, y, pickedX, pickedY);
						EXPECT_NEAR(pickedX, dx, .002f);
						EXPECT_NEAR(pickedY, focus + dy, .002f);
					}
			}
		}
}

TEST(PlanetGeometry, VerticalBridgesStayRadialWhileScrolling)
{
	// Move a tall column from one side of the view to the other. Include
	// the transition to the high-altitude camera and the far meridian.
	for (float focus : {2114.f, 1790.f, 300.f})
		for (float scale : {.5f, 1.5f, 3.f})
		{
			C4PlanetGeometry g;
			g.Configure(2048, 2288, 162, 2124, focus, 1280 / scale, 720 / scale, scale);
			for (int dx = -1024; dx <= 1024; dx += 32)
			{
				float x, y;
				g.Project(dx, 2124, x, y);
				const float right = (x - g.width * .5f) / g.Radius(2124);
				const float down = (y - g.centerY) / g.Radius(2124);
				for (int height = 0; height <= 2100; height += 50)
				{
					float topX, topY;
					g.Project(dx, 2124 - height, topX, topY);
					const float radius = g.Radius(2124 - height);
					EXPECT_NEAR(topX, g.width * .5f + radius * right, .1f);
					EXPECT_NEAR(topY, g.centerY + radius * down, .1f);
				}
			}
		}
}

TEST(PlanetGeometry, HighAltitudeScaleAndPicking)
{
	C4PlanetGeometry g;
	g.Configure(2048, 2288, 162, 2124, 300, 560, 320, 2);
	float x, y, dx, worldY;
	g.Project(1, 300, x, y);
	EXPECT_NEAR(x, 562, .01);
	EXPECT_NEAR(y, 320, .01);
	for (int i = 0; i <= 1120; i += 20)
		for (int j = 0; j <= 640; j += 20)
		{
			g.Unproject(i, j, dx, worldY);
			EXPECT_LE(std::abs(dx), g.halfWidth);
			g.Project(dx, worldY, x, y);
			EXPECT_NEAR(x, i, .01);
			EXPECT_NEAR(y, j, .01);
		}
}

TEST(PlanetGeometry, ZoomTransition)
{
	C4PlanetGeometry g;
	float previous = 326;
	for (int height = 180; height <= 1000; ++height)
	{
		g.Configure(2048, 288, 150, 114, 114, height * 1.6f, height, 1);
		const float distance = g.centerY - height * .5f;
		EXPECT_LE(distance, previous);
		EXPECT_LT(previous - distance, 1.5f);
		previous = distance;
	}
	EXPECT_FLOAT_EQ(previous, 0);
}

TEST(PlanetGeometry, Orbit)
{
	C4PlanetGeometry g;
	g.Configure(2048, 288, 150, 114, 114, 1920, 1080, .5f);
	EXPECT_FLOAT_EQ(g.centerY, 270);
	float x, y;
	g.Project(512, 100, x, y);
	const float radius = 150 * std::exp(188 / g.units);
	EXPECT_NEAR(x, 480 + radius * .5f, .001);
	EXPECT_NEAR(y, 270, .001);
	g.Project(-1024, 100, x, y);
	EXPECT_NEAR(x, 480, .001);
	EXPECT_NEAR(y, 270 + radius * .5f, .001);
	EXPECT_NEAR(g.halfWidth, 1024 + 2 / g.sampling, .001);
}

TEST(PlanetGeometry, PickingAndCropAgreeAtEveryZoom)
{
	for (float inner : {0.f, 150.f, 1024.f})
		for (float scale : {.125f, .5f, 1.f, 1.4f, 2.f, 5.f, 10.f})
		{
			C4PlanetGeometry g;
			g.Configure(2048, 288, inner, 114, 114, 1280 / scale, 720 / scale, scale);
			for (int x = 0; x <= 1280; x += 16)
				for (int y = 0; y <= 720; y += 16)
				{
					float dx, worldY, wx, wy;
					g.Unproject(x, y, dx, worldY);
					if (worldY < 0 || worldY >= 288) continue;
					EXPECT_LE(std::abs(dx), g.halfWidth);
					EXPECT_GE(worldY, g.top);
					EXPECT_LE(worldY, g.bottom);
					g.Project(dx, worldY, wx, wy);
					EXPECT_NEAR(wx, x, .005);
					EXPECT_NEAR(wy, y, .005);
				}
		}
}

TEST(PlanetGeometry, LocalAnglesAndScaleAtEveryLongitude)
{
	for (float scale : {.5f, 1.f, 3.f})
		for (float focus : {2124.f, 1968.f, 300.f})
		{
			C4PlanetGeometry g;
			g.Configure(2048, 2288, 162, 2124, focus, 1280 / scale, 720 / scale, scale);
			for (int dx = -1024; dx <= 1024; dx += 32)
			{
				float left, ly, right, ry, top, ty, bottom, by;
				g.Project(dx - 1, focus, left, ly);
				g.Project(dx + 1, focus, right, ry);
				g.Project(dx, focus - 1, top, ty);
				g.Project(dx, focus + 1, bottom, by);
				// The projected down vector must be the right vector
				// rotated 90 degrees, even across the opposite meridian.
				EXPECT_NEAR(right - left, by - ty, .001f);
				EXPECT_NEAR(ry - ly, top - bottom, .001f);
				float pickedX, pickedY;
				g.Unproject(right, ry, pickedX, pickedY);
				EXPECT_NEAR(std::remainder(pickedX - dx - 1, 2048.f), 0, .001f);
				EXPECT_NEAR(pickedY, focus, .001f);
			}
		}
}

TEST(PlanetGeometry, DirectionToPickedTarget)
{
	// Mimic the viewport arrow calculation from an off-centre anchor.
	// Pick on both sides of the far meridian and near the surface.
	C4PlanetGeometry g;
	g.Configure(2048, 2288, 162, 2124, 1968, 2200, 1600, .5f);
	float ax, ay;
	g.Project(176, 2080, ax, ay);
	for (float x : {300.f, 549.f, 551.f, 800.f})
		for (float y : {150.f, 650.f})
		{
			float dx, worldY, tx, ty;
			g.Unproject(x, y, dx, worldY);
			ASSERT_GT(worldY, 0);
			ASSERT_LT(worldY, 2288);
			g.Project(dx, worldY, tx, ty);
			EXPECT_NEAR(std::atan2(tx - ax, ay - ty), std::atan2(x - ax, ay - y), .00001f);
		}
}
