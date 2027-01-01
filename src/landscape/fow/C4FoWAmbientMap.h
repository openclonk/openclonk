/*
 * OpenClonk, http://www.openclonk.org
 *
 * Copyright (c) 2014-2016, The OpenClonk Team and contributors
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

#ifndef C4FOWAMBIENTMAP_H
#define C4FOWAMBIENTMAP_H

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "lib/C4Rect.h"

/**
	Calculates the ambient light intensities, independent of landscape and graphics.

	Each texel sums up the light of the cells in a circle around it. A cell is as large as a texel and
	takes its light from a single landscape pixel. The light of all cells is remembered, so only
	landscape changes that hit one of these pixels and alter its light cause any calculation.
*/
class C4FoWAmbientMap
{
public:
	void Clear();

	// Size of the landscape and of the ambient map, and which axes repeat.
	// Everything is dark until the first Update.
	void Init(int32_t landscape_wdt, int32_t landscape_hgt, int32_t size_x, int32_t size_y,
	          bool wrap_x, bool wrap_y, double radius, double full_coverage);

	// Reads the light of all cells in a changed area of the landscape. light(x, y) is only called for
	// pixels inside the landscape. For each block of texels that has to be replaced, calls
	// changed(texels, intensities), with the intensities line by line.
	template<typename Light, typename Changed>
	void Update(const C4Rect &area, Light light, Changed changed)
	{
		ForEachRange(CellsY, area.y, area.y + area.Hgt, [&](int32_t top, int32_t bottom)
		{
			ForEachRange(CellsX, area.x, area.x + area.Wdt, [&](int32_t left, int32_t right)
			{
				UpdateCells(left, top, right, bottom, light, changed);
			});
		});
	}

private:
	// The landscape positions sampled by the cells on one axis. There are Margin extra cells
	// at both ends, so the circle around a texel never leaves the map.
	struct Axis
	{
		std::vector<int32_t> samples;
		// Start of each ascending run of samples, plus the end. There is more than one run
		// only if the axis repeats: the extra cells then show the opposite side.
		std::vector<int32_t> runs;

		void Init(int32_t length, int32_t size, int32_t margin, bool wrap);
	};

	// A cell in the circle, relative to the texel in the centre
	struct Contribution
	{
		ptrdiff_t offset;
		double weight;
	};

	// Calls fn(begin, end) for all cells of an axis that sample a position in [from, to)
	template<typename Fn>
	static void ForEachRange(const Axis &axis, int32_t from, int32_t to, Fn fn)
	{
		const auto begin = axis.samples.begin();
		for (size_t i = 0; i + 1 < axis.runs.size(); ++i)
		{
			const auto run_end = begin + axis.runs[i + 1];
			const auto first = std::lower_bound(begin + axis.runs[i], run_end, from);
			const auto last = std::lower_bound(first, run_end, to);
			if (first != last) fn(static_cast<int32_t>(first - begin), static_cast<int32_t>(last - begin));
		}
	}

	template<typename Light, typename Changed>
	void UpdateCells(int32_t left, int32_t top, int32_t right, int32_t bottom, Light light, Changed changed)
	{
		int32_t min_x = right, min_y = bottom, max_x = -1, max_y = -1;
		for (int32_t y = top; y < bottom; ++y)
		{
			for (int32_t x = left; x < right; ++x)
			{
				uint8_t &cell = Cells[static_cast<size_t>(y) * Pitch + x];
				const uint8_t new_light = light(CellsX.samples[x], CellsY.samples[y]);
				if (cell == new_light) continue;
				cell = new_light;
				min_x = std::min(min_x, x); max_x = std::max(max_x, x);
				min_y = std::min(min_y, y); max_y = y;
			}
		}
		if (max_x < 0) return;
		// The texel above cell (Margin, Margin) is (0, 0)
		C4Rect texels(min_x - 2 * Margin, min_y - 2 * Margin,
		              max_x - min_x + 1 + 2 * Margin, max_y - min_y + 1 + 2 * Margin);
		texels.Intersect(C4Rect(0, 0, SizeX, SizeY));
		if (texels.Wdt <= 0 || texels.Hgt <= 0) return;
		changed(texels, Calculate(texels));
	}

	std::vector<float> Calculate(const C4Rect &texels) const;

	int32_t SizeX{0}, SizeY{0};
	int32_t Margin{0}; // radius of the circle in cells
	int32_t Pitch{0};
	double FullIntensity{1.}; // sum for which a texel is fully lit
	Axis CellsX, CellsY;
	std::vector<Contribution> Circle;
	std::vector<uint8_t> Cells;
};

#endif // C4FOWAMBIENTMAP_H
