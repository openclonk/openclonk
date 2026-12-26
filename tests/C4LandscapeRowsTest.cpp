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
#include "landscape/C4LandscapeRows.h"

#include <gtest/gtest.h>

#include <random>

namespace
{
	// Pixels: sky, two textures of water, oil, tunnel, earth, vehicle
	const int32_t Density[] = { 0, 25, 25, 25, 0, 50, 100 };
	const int32_t Material[] = { -1, 0, 0, 1, 2, 3, 4 };
	const int32_t PixelCount = 7;

	struct World
	{
		std::vector<uint8_t> row, next;
		uint8_t outside[2][2];
		bool wraps;

		int32_t Width() const { return static_cast<int32_t>(row.size()); }
		C4LandscapeRows Rows() const
		{
			return { row.data(), next.data(), Width(), wraps, { outside[0], outside[1] }, { 0, 1 } };
		}
		uint8_t Pix(int32_t x, bool in_next) const
		{
			const int32_t width = Width();
			if (wraps) x = (x % width + width) % width;
			if (x < 0) return outside[0][in_next];
			if (x >= width) return outside[1][in_next];
			return (in_next ? next : row)[x];
		}
	};

	// Pixel by pixel searches that define the simulation result

	int32_t ReferencePath(const World &world, int32_t x, int32_t max, int32_t mdens)
	{
		bool left = true, right = true;
		for (int32_t i = 1; i <= max && (left || right); ++i)
		{
			if (left)
			{
				if (Density[world.Pix(x - i, false)] >= mdens) left = false;
				else if (Density[world.Pix(x - i, true)] < mdens) return -i;
			}
			if (right)
			{
				if (Density[world.Pix(x + i, false)] >= mdens) right = false;
				else if (Density[world.Pix(x + i, true)] < mdens) return i;
			}
		}
		return 0;
	}

	int32_t ReferenceSlide(const World &world, int32_t x, int32_t max, int32_t mdens)
	{
		bool left = true, right = true;
		for (int32_t i = 1; i <= max && (left || right); ++i)
		{
			if (left)
			{
				if (Density[world.Pix(x - i, true)] < mdens) return -i;
				if (Density[world.Pix(x - i, false)] >= mdens) left = false;
			}
			if (right)
			{
				if (Density[world.Pix(x + i, true)] < mdens) return i;
				if (Density[world.Pix(x + i, false)] >= mdens) right = false;
			}
		}
		return 0;
	}

	int32_t ReferenceMaterial(const World &world, int32_t x, int32_t max, int32_t mat, int32_t &end)
	{
		bool left = true, right = true;
		end = 0;
		for (int32_t i = 1; i <= max && (left || right); ++i)
		{
			if (left)
			{
				if (Material[world.Pix(x - i, false)] != mat) left = false;
				else
				{
					end = -i;
					if (Material[world.Pix(x - i, true)] == mat) return -i;
				}
			}
			if (right)
			{
				if (Material[world.Pix(x + i, false)] != mat) right = false;
				else
				{
					end = i;
					if (Material[world.Pix(x + i, true)] == mat) return i;
				}
			}
		}
		return 0;
	}

	void Compare(const World &world, int32_t x, int32_t max)
	{
		const C4LandscapeRows rows = world.Rows();
		for (int32_t mdens : { 25, 50, 100 })
		{
			ASSERT_EQ(rows.FindSlide(x, max, Density, mdens, true), ReferencePath(world, x, max, mdens));
			ASSERT_EQ(rows.FindSlide(x, max, Density, mdens, false), ReferenceSlide(world, x, max, mdens));
		}
		for (int32_t mat = 0; mat < 5; ++mat)
		{
			int32_t end, expected_end;
			const int32_t expected = ReferenceMaterial(world, x, max, mat, expected_end);
			ASSERT_EQ(rows.FindMaterial(x, max, Material, mat, end), expected);
			if (!expected) { ASSERT_EQ(end, expected_end); }
		}
	}
}

TEST(C4LandscapeRowsTest, MatchesPixelSearchOnRandomRows)
{
	std::mt19937 random(4711);
	auto below = [&random](int32_t n) { return static_cast<int32_t>(random() % n); };
	int32_t found = 0, not_found = 0;
	for (int32_t round = 0; round < 5000; ++round)
	{
		World world;
		const int32_t widths[] = { 3, 40, 300, 2500 };
		const int32_t width = 1 + below(widths[below(4)]);
		world.wraps = below(3) == 0;
		world.row.resize(width);
		world.next.resize(width);
		for (auto &side : world.outside) for (auto &pixel : side) pixel = below(2) ? 6 : 0;
		// One pair of materials everywhere, interrupted by few short stretches,
		// so that most searches go far. Now and then there is only noise.
		const uint8_t row_pixel = below(PixelCount), next_pixel = below(PixelCount);
		const bool noise = below(10) == 0;
		for (int32_t i = 0; i < width; ++i)
		{
			world.row[i] = noise ? below(3) : row_pixel;
			world.next[i] = noise ? below(3) * 3 : next_pixel;
		}
		for (int32_t i = below(5); i > 0; --i)
		{
			auto &pixels = below(2) ? world.row : world.next;
			const uint8_t pixel = below(PixelCount);
			for (int32_t x = below(width), length = below(3) ? 1 : 1 + below(70); length > 0 && x < width; ++x, --length)
				pixels[x] = pixel;
		}
		const int32_t slides[] = { 0, 1, 3, 250, 10000 };
		const int32_t max = below(4) ? slides[below(5)] : below(2 * width);
		// Start at the borders and outside as well
		const int32_t starts[] = { 0, width - 1, below(width), -1 - below(40), width + below(40) };
		for (int32_t x : starts)
		{
			SCOPED_TRACE(testing::Message() << "round " << round << " width " << width << " x " << x << " max " << max << " wraps " << world.wraps);
			ASSERT_NO_FATAL_FAILURE(Compare(world, x, max));
			++(world.Rows().FindSlide(x, max, Density, 25, true) ? found : not_found);
		}
	}
	// The comparison is worthless if nearly all searches end the same way
	EXPECT_GT(found, 2000);
	EXPECT_GT(not_found, 2000);
}

TEST(C4LandscapeRowsTest, MatchesPixelSearchForEveryHolePosition)
{
	// A long surface with a hole on either side, at all alignments and including ties
	World world;
	world.wraps = false;
	world.outside[0][0] = world.outside[0][1] = world.outside[1][0] = world.outside[1][1] = 6;
	const int32_t width = 301, x = 150;
	for (int32_t left = 0; left < x; ++left)
		for (int32_t right : { left - 1, left, left + 1, 0 })
		{
			if (right < 0 || right > x) continue;
			world.row.assign(width, 0);
			world.next.assign(width, 1);
			if (left) world.next[x - left] = 0;
			if (right) world.next[x + right] = 0;
			SCOPED_TRACE(testing::Message() << "left " << left << " right " << right);
			ASSERT_NO_FATAL_FAILURE(Compare(world, x, 10000));
			// The same as walls
			world.next.assign(width, 1);
			if (left) world.row[x - left] = 6;
			if (right) world.row[x + right] = 6;
			ASSERT_NO_FATAL_FAILURE(Compare(world, x, 10000));
			// The same as the end of a liquid below its surface
			world.row.assign(width, 1);
			world.next.assign(width, 0);
			if (left) world.row[x - left] = 3;
			if (right) world.row[x + right] = 3;
			ASSERT_NO_FATAL_FAILURE(Compare(world, x, 10000));
		}
}

TEST(C4LandscapeRowsTest, EndlessSlide)
{
	World world;
	world.row.assign(1000, 0);
	world.next.assign(1000, 1);
	world.outside[0][0] = world.outside[1][0] = 0;
	world.outside[0][1] = world.outside[1][1] = 6;
	for (bool wraps : { false, true })
	{
		world.wraps = wraps;
		EXPECT_EQ(world.Rows().FindSlide(500, std::numeric_limits<int32_t>::max(), Density, 25, true), 0);
	}
}
