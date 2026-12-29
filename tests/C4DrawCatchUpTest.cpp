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

#include <C4Include.h>
#include "game/C4DrawCatchUp.h"

#include <gtest/gtest.h>

namespace
{
using std::chrono::milliseconds;
using Duration = C4DrawCatchUp::Duration;

constexpr Duration TickInterval = milliseconds(26);

struct GameLoop
{
	C4DrawCatchUp catch_up;
	Duration now{0}, last_time{0}, accumulator{0}, last_picture{0}, max_gap{0};
	int ticks = 0, pictures = 0;

	// Runs the due ticks, draws one picture and returns the number of ticks, like C4ApplicationGameTimer::Execute
	int Frame(Duration tick, Duration draw)
	{
		const Duration start = now;
		accumulator += catch_up.LimitElapsed(now - last_time);
		last_time = now;
		int ticks_run = 0;
		while (accumulator >= TickInterval && catch_up.MayTick(ticks_run, now - start))
		{
			accumulator -= TickInterval;
			++ticks_run;
			now += tick;
		}
		if (accumulator >= TickInterval) accumulator = Duration::zero();
		now += draw;
		catch_up.OnDraw(draw);
		max_gap = std::max(max_gap, now - last_picture);
		last_picture = now;
		ticks += ticks_run;
		++pictures;
		return ticks_run;
	}

	void Run(Duration tick, Duration draw, Duration time)
	{
		// first pictures: not known to be slow yet
		Frame(tick, draw);
		Frame(tick, draw);
		Frame(tick, draw);
		ticks = pictures = 0;
		max_gap = Duration::zero();
		const Duration start = now;
		while (now - start < time) Frame(tick, draw);
		elapsed = now - start;
	}
	Duration elapsed{0};
	double Speed() const { return ticks * std::chrono::duration<double>(TickInterval) / std::chrono::duration<double>(elapsed); }
};
}

TEST(C4DrawCatchUpTest, SlowDrawingKeepsGameSpeed)
{
	for (int draw : {0, 10, 25, 30, 60, 100, 150, 250, 400, 600})
	{
		SCOPED_TRACE(draw);
		GameLoop loop;
		loop.Run(milliseconds(4), milliseconds(draw) + Duration(100), milliseconds(20000));
		EXPECT_GT(loop.Speed(), 0.97);
		EXPECT_LT(loop.Speed(), 1.03);
		// The ticks delay the pictures only by the time they take
		EXPECT_LE(loop.max_gap, milliseconds(draw + draw / 4 + 15));
	}
}

TEST(C4DrawCatchUpTest, SlowSimulationStillShowsPictures)
{
	for (int tick : {20, 26, 40, 100, 500})
	{
		for (int draw : {0, 10, 60, 150, 400})
		{
			SCOPED_TRACE(tick);
			SCOPED_TRACE(draw);
			GameLoop loop;
			loop.Run(milliseconds(tick), milliseconds(draw) + Duration(100), milliseconds(20000));
			// No death spiral: The time between pictures is limited. Four ticks may always run.
			EXPECT_LE(loop.max_gap, milliseconds(draw + 1) + std::max(Duration(milliseconds(4 * tick)), C4DrawCatchUp::MaxCatchUp + milliseconds(tick)));
		}
	}
}

TEST(C4DrawCatchUpTest, FastDrawingIsUnchanged)
{
	C4DrawCatchUp catch_up;
	for (int i = 0; i < 10; ++i) catch_up.OnDraw(milliseconds(17));
	EXPECT_FALSE(catch_up.IsDrawingSlow());
	EXPECT_EQ(catch_up.GetCatchUpTime(), Duration::zero());
	EXPECT_TRUE(catch_up.MayTick(3, milliseconds(1000)));
	EXPECT_FALSE(catch_up.MayTick(4, Duration::zero()));
	EXPECT_EQ(catch_up.LimitElapsed(milliseconds(5000)), milliseconds(250));
	EXPECT_EQ(catch_up.LimitElapsed(milliseconds(-5)), Duration::zero());
}

TEST(C4DrawCatchUpTest, NoBurstAfterStall)
{
	// Suspended, loading or stopped in the debugger, outside of drawing or during it
	for (int draw : {5, 60, 150})
	{
		SCOPED_TRACE(draw);
		GameLoop loop;
		loop.Run(milliseconds(1), milliseconds(draw), milliseconds(2000));
		loop.now += milliseconds(60000);
		const int limit = draw < 26 ? C4DrawCatchUp::MaxTicks : 350 / 26 + 1;
		EXPECT_LE(loop.Frame(milliseconds(1), milliseconds(draw + 60000)), limit);
		EXPECT_LE(loop.Frame(milliseconds(1), milliseconds(draw)), limit);
	}
}
