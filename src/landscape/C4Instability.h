// Distributed under the ISC license. See COPYING.
#pragma once

#include <cstdint>

namespace C4Instability
{
enum class Result { Unchanged, MoverCreated, PixelRemoved };

// Removing a pixel can expose a whole strip. Limit the depth of removals,
// but still allow a liquid at the limit to start moving.
template<typename CheckPixel>
bool Propagate(int32_t x, int32_t y, int32_t depth, const CheckPixel &check)
{
	const Result result = check(x, y, depth < 10);
	if (result != Result::PixelRemoved) return result == Result::MoverCreated;

	// Each check sees the changes from the preceding branch.
	Propagate(x + 1, y, depth + 1, check);
	Propagate(x - 1, y, depth + 1, check);
	Propagate(x, y - 1, depth + 1, check);
	Propagate(x, y + 1, depth + 1, check);
	return true;
}
}
