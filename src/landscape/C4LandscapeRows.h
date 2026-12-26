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

/* Sideways search along two neighbouring landscape rows */

#ifndef INC_C4LandscapeRows
#define INC_C4LandscapeRows

#include <algorithm>
#include <cstdint>
#include <cstring>

// Liquids look for a way down or up along their whole surface, so these
// searches may cover thousands of pixels for every single moving pixel.
struct C4LandscapeRows
{
	const uint8_t *row, *next; // the searched row and the one above or below it
	int32_t width;
	bool wraps;                // horizontal wrapping: there is no outside
	const uint8_t *outside[2]; // pixels left and right of the landscape...
	int32_t outside_y[2];      // ...and where to find those of row and next

	// Distance to the closest place where next is less dense than mdens, along a
	// row which is less dense, too. Negative to the left, 0 if there is none.
	// Without need_free_row, the row may be blocked at the target itself.
	int32_t FindSlide(int32_t x, int32_t max, const int32_t *density, int32_t mdens, bool need_free_row) const
	{
		int32_t reach[2];
		return FindClosest(x, max, reach, [=](uint8_t pix, uint8_t next_pix)
		{
			if (density[next_pix] < mdens && (!need_free_row || density[pix] < mdens)) return Place::Target;
			return density[pix] < mdens ? Place::Passable : Place::Blocked;
		});
	}

	// Distance to the closest place where next is of the given material, along a
	// row of the same material. Negative to the left, 0 if there is none. In that
	// case, end receives the distance to the far end of the material in this row.
	int32_t FindMaterial(int32_t x, int32_t max, const int32_t *materials, int32_t mat, int32_t &end) const
	{
		int32_t reach[2];
		const int32_t distance = FindClosest(x, max, reach, [=](uint8_t pix, uint8_t next_pix)
		{
			if (materials[pix] != mat) return Place::Blocked;
			return materials[next_pix] == mat ? Place::Target : Place::Passable;
		});
		end = reach[1] >= reach[0] ? reach[1] : -reach[0];
		return distance;
	}

private:
	enum class Place { Passable, Blocked, Target };

	// First distance in [from, to] which is not passable, or to + 1. Everything
	// closer than from must have been searched before.
	template<typename Classify>
	int32_t Scan(int32_t x, int32_t dir, int32_t from, int32_t to, Classify classify) const
	{
		int32_t distance = from;
		while (distance <= to)
		{
			int32_t pos = x + dir * distance;
			if (wraps)
			{
				if (distance > width) break; // went around the world
				if (static_cast<uint32_t>(pos) >= static_cast<uint32_t>(width)) pos = (pos % width + width) % width;
			}
			else if (static_cast<uint32_t>(pos) >= static_cast<uint32_t>(width))
			{
				const uint8_t *pixels = outside[pos >= 0];
				if (classify(pixels[outside_y[0]], pixels[outside_y[1]]) != Place::Passable) return distance;
				if ((pos < 0) != (dir > 0)) break; // the same forever
				distance += pos < 0 ? -pos : pos - width + 1;
				continue;
			}
			// Search up to the border of the landscape
			const int32_t border = distance + (dir > 0 ? width - 1 - pos : pos);
			const int32_t last = std::min(to, border);
			while (distance <= last)
			{
				uint8_t pix = 0, next_pix = 0;
				const int32_t single_last = std::min(last, distance + 15);
				for (; distance <= single_last; ++distance, pos += dir)
				{
					pix = row[pos]; next_pix = next[pos];
					if (classify(pix, next_pix) != Place::Passable) return distance;
				}
				// Surfaces are long runs of equal pixels
				while (distance + 31 <= last && IsRun(row + pos - (dir < 0 ? 31 : 0), pix) && IsRun(next + pos - (dir < 0 ? 31 : 0), next_pix))
				{
					distance += 32;
					pos += dir * 32;
				}
			}
		}
		return to + 1;
	}

	// Whether 32 pixels have the same value
	static bool IsRun(const uint8_t *pixels, uint8_t pix)
	{
		const uint64_t expected = pix * 0x0101010101010101ull;
		uint64_t block[4];
		std::memcpy(block, pixels, sizeof(block));
		return !((block[0] ^ expected) | (block[1] ^ expected) | (block[2] ^ expected) | (block[3] ^ expected));
	}

	// Search both directions. Left wins if both are equally far.
	template<typename Classify>
	int32_t FindClosest(int32_t x, int32_t max, int32_t (&reach)[2], Classify classify) const
	{
		max = std::min(max, 1 << 29); // no overflows, however far a material may slide
		auto classify_at = [&](int32_t pos)
		{
			if (static_cast<uint32_t>(pos) >= static_cast<uint32_t>(width))
			{
				if (!wraps) return classify(outside[pos >= 0][outside_y[0]], outside[pos >= 0][outside_y[1]]);
				pos = (pos % width + width) % width;
			}
			return classify(row[pos], next[pos]);
		};
		bool active[2] = {true, true};
		reach[0] = reach[1] = 0; // passable pixels on each side
		// Most searches end here
		int32_t from = 1;
		for (; from <= std::min(max, 4) && (active[0] || active[1]); ++from)
			for (int32_t side = 0; side < 2; ++side) if (active[side])
			{
				const int32_t distance = side ? from : -from;
				const Place place = classify_at(x + distance);
				if (place == Place::Target) return distance;
				if (place == Place::Passable) reach[side] = from;
				else active[side] = false;
			}
		// Go on in growing steps, so that a close place on one side is found
		// without searching the whole other side
		for (int32_t to = 16; from <= max && (active[0] || active[1]); from = to + 1, to = to < max / 4 ? to * 4 : max)
		{
			to = std::min(to, max);
			int32_t found = 0;
			for (int32_t side = 0; side < 2; ++side) if (active[side])
			{
				const int32_t dir = side ? 1 : -1;
				const int32_t to_side = found ? -found - 1 : to; // right must be closer than left
				const int32_t distance = Scan(x, dir, from, to_side, classify);
				reach[side] = distance - 1;
				if (distance > to_side) continue;
				active[side] = false;
				if (classify_at(x + dir * distance) == Place::Target) found = dir * distance;
			}
			if (found) return found;
		}
		return 0;
	}
};

#endif
