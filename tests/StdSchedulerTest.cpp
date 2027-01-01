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
#include "platform/StdScheduler.h"

#include <gtest/gtest.h>

#include <chrono>

namespace
{
	using Clock = std::chrono::steady_clock;

	// Like the game timer: deadlines that do not fall on whole milliseconds
	class DeadlineProc : public StdSchedulerProc
	{
		static constexpr std::chrono::microseconds Interval{3700};

		std::chrono::microseconds GetWait() const
		{
			return std::chrono::duration_cast<std::chrono::microseconds>(deadline - Clock::now());
		}

	public:
		Clock::time_point deadline{Clock::now() + Interval};
		int executed{0}, early{0};

		C4TimeMilliseconds GetNextTick(C4TimeMilliseconds tNow) override
		{
			const auto wait = GetWait();
			return wait.count() <= 0 ? tNow : tNow.AfterWait(wait);
		}

		bool Execute(int, pollfd *) override
		{
			if (GetWait().count() > 0) ++early;
			++executed;
			deadline = Clock::now() + Interval;
			return true;
		}
	};
}

TEST(C4TimeMillisecondsTest, AfterWaitRoundsUp)
{
	using std::chrono::microseconds;
	const C4TimeMilliseconds now(100);
	EXPECT_EQ(100u, now.AfterWait(microseconds(0)).AsInt());
	EXPECT_EQ(101u, now.AfterWait(microseconds(1)).AsInt());
	EXPECT_EQ(101u, now.AfterWait(microseconds(500)).AsInt());
	EXPECT_EQ(101u, now.AfterWait(microseconds(1000)).AsInt());
	EXPECT_EQ(102u, now.AfterWait(microseconds(1001)).AsInt());
	EXPECT_EQ(126u, now.AfterWait(microseconds(25999)).AsInt());
	// The counter wraps around after 49 days
	EXPECT_EQ(1u, C4TimeMilliseconds(UINT32_MAX).AfterWait(microseconds(1500)).AsInt());
}

TEST(StdSchedulerTest, SleepsUntilSubMillisecondDeadline)
{
	StdScheduler scheduler;
	DeadlineProc proc;
	scheduler.Add(&proc);

	constexpr int ticks = 50;
	int cycles = 0;
	while (proc.executed < ticks && cycles < 100000)
	{
		scheduler.ScheduleProcs(1000);
		++cycles;
	}
	scheduler.Remove(&proc);

	EXPECT_EQ(ticks, proc.executed);
	EXPECT_EQ(0, proc.early);
	// One wakeup per deadline. Polling away the last fraction of a millisecond takes hundreds.
	EXPECT_LE(cycles, 5 * ticks);
}
