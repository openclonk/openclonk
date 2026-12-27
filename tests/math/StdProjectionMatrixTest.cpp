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
#include "lib/StdMeshMath.h"

#include <gtest/gtest.h>

#include <limits>

namespace
{
	// Projection of a viewport in pixels, as set by CStdGL::UpdateClipper
	StdProjectionMatrix View(float x, float y, float wdt, float hgt)
	{
		return StdProjectionMatrix::Orthographic(x, x + wdt, y + hgt, y);
	}
}

TEST(StdProjectionMatrix, RectOutsideViewport)
{
	// Right half of a split screen
	const auto view = View(640, 0, 640, 720);
	EXPECT_TRUE(view.IsRectOutsideView(400, 300, 528, 428));
	EXPECT_TRUE(view.IsRectOutsideView(1300, 300, 1428, 428));
	EXPECT_TRUE(view.IsRectOutsideView(700, -200, 828, -72));
	EXPECT_TRUE(view.IsRectOutsideView(700, 740, 828, 868));
}

TEST(StdProjectionMatrix, VisibleRectIsNeverOutside)
{
	const auto view = View(640, 0, 640, 720);
	// Inside, and one pixel visible at each border
	EXPECT_FALSE(view.IsRectOutsideView(700, 300, 828, 428));
	EXPECT_FALSE(view.IsRectOutsideView(513, 300, 641, 428));
	EXPECT_FALSE(view.IsRectOutsideView(1279, 300, 1407, 428));
	EXPECT_FALSE(view.IsRectOutsideView(700, -127, 828, 1));
	EXPECT_FALSE(view.IsRectOutsideView(700, 719, 828, 847));
	// All corners outside, but the rectangle covers the view
	EXPECT_FALSE(view.IsRectOutsideView(-1000, -1000, 3000, 3000));
	EXPECT_FALSE(view.IsRectOutsideView(-1000, 300, 3000, 301));
	// Touching the border counts as visible
	EXPECT_FALSE(view.IsRectOutsideView(600, 300, 640, 428));
}

TEST(StdProjectionMatrix, TransformedViewIsRespected)
{
	// Backgrounds of planets are moved and rotated after placing them in the viewport
	const auto view = View(0, 0, 1280, 720);
	const auto moved = view * StdProjectionMatrix::Translate(2000, 0, 0);
	EXPECT_FALSE(moved.IsRectOutsideView(-1900, 300, -1800, 400));
	EXPECT_TRUE(moved.IsRectOutsideView(600, 300, 700, 400));
	const auto rotated = view * StdProjectionMatrix::Translate(640, 360, 0)
	                   * StdProjectionMatrix::Rotate(float(M_PI) / 2, 0, 0, 1)
	                   * StdProjectionMatrix::Translate(-640, -360, 0);
	EXPECT_FALSE(rotated.IsRectOutsideView(620, -200, 660, -100));
	EXPECT_TRUE(rotated.IsRectOutsideView(20, 340, 60, 380));
}

TEST(StdProjectionMatrix, InvalidRectIsNotOutside)
{
	const auto view = View(0, 0, 1280, 720);
	const float nan = std::numeric_limits<float>::quiet_NaN();
	EXPECT_FALSE(view.IsRectOutsideView(nan, nan, nan, nan));
	EXPECT_FALSE(view.IsRectOutsideView(nan, 300, 10, 400));
}
