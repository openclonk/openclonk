// Distributed under the ISC license. See COPYING.
#pragma once

#include <cstdint>

// The phases are serialized individually. A restored phase need not equal
// the frame number modulo its period.
struct C4SimulationClock
{
	int32_t FrameCounter = 0;
	int32_t iTick2 = 0, iTick3 = 0, iTick5 = 0, iTick10 = 0;
	int32_t iTick35 = 0, iTick255 = 0, iTick1000 = 0;

	void Advance()
	{
		++FrameCounter;
		if (++iTick2 == 2) iTick2 = 0;
		if (++iTick3 == 3) iTick3 = 0;
		if (++iTick5 == 5) iTick5 = 0;
		if (++iTick10 == 10) iTick10 = 0;
		if (++iTick35 == 35) iTick35 = 0;
		if (++iTick255 == 255) iTick255 = 0;
		if (++iTick1000 == 1000) iTick1000 = 0;
	}
};
