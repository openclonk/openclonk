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

/* Keeps the game at its normal speed when drawing is slow */

#ifndef INC_C4DrawCatchUp
#define INC_C4DrawCatchUp

#include <algorithm>
#include <chrono>

// Decides how many game ticks run between two pictures. Usually, that is limited to a few ticks: if
// the ticks themselves take too long, running more of them only makes the next picture even later.
// But if the time was lost by drawing, all ticks of that time have to run, or the game gets slower.
class C4DrawCatchUp
{
public:
	using Duration = std::chrono::microseconds;

	static constexpr int MaxTicks = 4; // per picture, unless drawing is slow
	// Drawing is slow if it takes longer than a tick at normal game speed
	static constexpr Duration SlowDraw{26000};
	// Longest time that goes by without drawing in order to catch up
	static constexpr Duration MaxCatchUp{200000};
	// Longer stalls (loading screens, debugger breaks, alt-tab) are not made up for
	static constexpr Duration MaxStall{250000};

	void OnDraw(Duration duration)
	{
		previous_draw = last_draw;
		last_draw = duration;
	}

	// Time to draw a picture if that is slow, otherwise zero. A single slow picture (first use of a
	// texture, a suspended computer) does not count.
	Duration GetSlowDrawTime() const
	{
		const Duration draw = std::min(previous_draw, last_draw);
		return draw >= SlowDraw ? draw : Duration::zero();
	}
	bool IsDrawingSlow() const { return GetSlowDrawTime() > Duration::zero(); }

	// Time to run ticks between two pictures, so that drawing still gets at least a quarter of the time
	Duration GetCatchUpTime() const { return std::min(3 * GetSlowDrawTime(), MaxCatchUp); }

	// Limit the time since the last call to what the game should make up for
	Duration LimitElapsed(Duration elapsed) const
	{
		return std::clamp(elapsed, Duration::zero(), std::max(MaxStall, GetSlowDrawTime() + GetCatchUpTime()));
	}

	// Run another tick before the next picture?
	bool MayTick(int ticks_run, Duration time_ticking) const
	{
		return ticks_run < MaxTicks || time_ticking < GetCatchUpTime();
	}

private:
	Duration previous_draw{0};
	Duration last_draw{0};
};

#endif
