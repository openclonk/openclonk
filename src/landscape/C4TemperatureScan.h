// Distributed under the ISC license. See COPYING.
#pragma once

#include <algorithm>
#include <cstdint>
#include <cstdlib>

// Follow the surface to limit conversion depth on slopes. Read each pixel
// live because replacing a pixel can destabilize its neighbours.
template<typename ReadMaterial, typename ReplacePixel>
int32_t ConvertTemperatureColumn(int32_t width, int32_t height, int32_t x, int32_t y,
                                 int32_t source, int32_t target, int32_t direction, int32_t strength,
                                 ReadMaterial read, ReplacePixel replace)
{
	const int32_t step = direction == 0 ? 1 : -1;
	const int32_t left = x > 0 ? read(x - 1, y) : -1;
	if (left == source) return 0;

	int32_t depth = strength;
	// A converted left neighbour already checked this surface.
	if (left != target)
	{
		const int32_t range = std::max<int32_t>(5, strength);
		int32_t surface = y;
		for (int32_t column = x + 1; column < width; ++column)
		{
			if (read(column, surface) == source)
			{
				surface -= step;
				while (surface >= 0 && surface < height && read(column, surface) == source)
				{
					surface -= step;
					depth = std::min(strength - std::abs(surface - y), depth);
					if (depth < 0) return 0;
				}
				if (surface < 0 || surface >= height) break;
				surface += step;
			}
			else
			{
				surface += step;
				while (surface >= 0 && surface < height && read(column, surface) != source)
				{
					surface += step;
					if (std::abs(surface - y) > range) break;
				}
				if (surface < 0 || surface >= height || std::abs(surface - y) > range) break;
			}
		}
	}

	// Strength zero still converts the surface pixel.
	int32_t row = y;
	for (; depth >= 0 && row >= 0 && row < height; row += step, --depth)
	{
		if (read(x, row) != source) break;
		if (x > 0 && read(x - 1, row) == source) break;
		replace(row);
	}
	return std::abs(row - y);
}
