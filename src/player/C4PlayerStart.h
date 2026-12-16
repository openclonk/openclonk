// Distributed under the ISC license. See COPYING.
#pragma once

#include "config/C4Constants.h"
#include "landscape/C4Scenario.h"
#include "lib/C4Random.h"
#include "lib/Standard.h"

#include <utility>

// Resolve coordinates before the terrain search. Each explicit axis consumes
// a separate zoom draw, even when the zoom is constant. Random fallbacks
// follow both zoom draws in the synchronized stream.
template<typename PositionTaken>
std::pair<int32_t, int32_t> ResolvePlayerStart(
	int32_t x, int32_t y, int32_t width, int32_t height, const C4SVal &zoom,
	C4RandomStream &random, int32_t slotCount, int32_t earlierTeamPlayers,
	int32_t &position, PositionTaken taken)
{
	if (x >= 0) x = Clamp(x * zoom.Evaluate(random), 0, width - 1);
	if (y >= 0) y = Clamp(y * zoom.Evaluate(random), 0, height - 1);

	if (x < 0 && slotCount >= 2)
	{
		// Teams start together where possible. If every slot is occupied,
		// reuse the preferred slot after one pass.
		const int32_t first = Clamp(earlierTeamPlayers * slotCount / C4P_MaxPosition, 0, slotCount - 1);
		int32_t slot = first;
		while (taken(slot))
		{
			slot = (slot + 1) % slotCount;
			if (slot == first) break;
		}
		position = slot;
		x = Clamp(16 + slot * (width - 32) / (slotCount - 1), 0, width - 16);
	}

	if (x < 0) x = 16 + random.Draw(width - 32);
	if (y < 0) y = 16 + random.Draw(height - 32);
	return {x, y};
}
