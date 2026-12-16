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
	g.Project(1, 115, x, y);
	EXPECT_NEAR(x, 644, .01);
	EXPECT_NEAR(y, 364, .01);
	EXPECT_LT(g.halfWidth, 256);
}

TEST(PlanetGeometry, JumpOnlyTranslatesTheScene)
{
	for (float inner : {162.f, 1024.f})
		for (float scale : {.5f, 1.f, 2.f, 4.f})
		{
			C4PlanetGeometry ground, jump;
			ground.Configure(2048, 2288, inner, 2124, 2114, 1280 / scale, 720 / scale, scale);
			jump.Configure(2048, 2288, inner, 2124, 2084, 1280 / scale, 720 / scale, scale);
			const float shift = jump.centerY - ground.centerY;
			if (scale >= 2) EXPECT_FLOAT_EQ(shift, 30 * scale);
			for (int dx = -1024; dx <= 1024; dx += 16)
				for (float y : {20.f, 2010.f, 2124.f, 2260.f})
				{
					float x1, y1, x2, y2;
					ground.Project(dx, y, x1, y1);
					jump.Project(dx, y, x2, y2);
					EXPECT_FLOAT_EQ(x1, x2);
					EXPECT_NEAR(y2 - y1, shift, .002f);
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
				const float right = (x - g.width * .5f) / (g.outer - 2124);
				const float down = (y - g.centerY) / (g.outer - 2124);
				for (int height = 0; height <= 2100; height += 50)
				{
					float topX, topY;
					g.Project(dx, 2124 - height, topX, topY);
					EXPECT_NEAR(topX, x + height * right, .005f);
					EXPECT_NEAR(topY, y + height * down, .005f);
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
	float previous = 324;
	for (int height = 180; height <= 1000; ++height)
	{
		g.Configure(2048, 288, 150, 114, 114, height * 1.6f, height, 1);
		const float distance = g.centerY - height * .5f;
		EXPECT_LE(distance, previous);
		EXPECT_LT(previous - distance, 1.f);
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
	EXPECT_NEAR(x, 649, .001);
	EXPECT_NEAR(y, 270, .001);
	g.Project(-1024, 100, x, y);
	EXPECT_NEAR(x, 480, .001);
	EXPECT_NEAR(y, 439, .001);
	EXPECT_FLOAT_EQ(g.halfWidth, 1028); // one turn plus two filter pixels per edge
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
