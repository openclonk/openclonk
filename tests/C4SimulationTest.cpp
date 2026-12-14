// Distributed under the ISC license. See COPYING.
#include "C4Include.h"
#include "game/C4SimulationClock.h"
#include "landscape/C4Scenario.h"
#include "landscape/C4Weather.h"
#include "lib/C4Random.h"

#include <gtest/gtest.h>

TEST(SimulationClock, AdvancesIndependentPhases)
{
	C4SimulationClock clock;
	for (int frame = 1; frame <= 2048; ++frame)
	{
		clock.Advance();
		ASSERT_EQ(clock.FrameCounter, frame);
		ASSERT_EQ(clock.iTick2, frame % 2);
		ASSERT_EQ(clock.iTick3, frame % 3);
		ASSERT_EQ(clock.iTick5, frame % 5);
		ASSERT_EQ(clock.iTick10, frame % 10);
		ASSERT_EQ(clock.iTick35, frame % 35);
		ASSERT_EQ(clock.iTick255, frame % 255);
		ASSERT_EQ(clock.iTick1000, frame % 1000);
	}
}

TEST(SimulationClock, PreservesRestoredOffsets)
{
	C4SimulationClock restored;
	restored.FrameCounter = 70;
	restored.iTick35 = 34;
	restored.iTick255 = 99;
	auto copy = restored;
	copy.Advance();
	EXPECT_EQ(copy.FrameCounter, 71);
	EXPECT_EQ(copy.iTick35, 0);
	EXPECT_EQ(copy.iTick255, 100);
	EXPECT_EQ(restored.FrameCounter, 70);
	EXPECT_EQ(restored.iTick35, 34);
}

// Exercise production simulation code without a C4Application, game or renderer.
TEST(WeatherSimulation, SeasonalWrapAndWindDrawOrder)
{
	C4SimulationClock clock;
	C4SWeather settings{};
	settings.StartSeason.Set(10, 0, 0, 10);
	settings.YearSpeed.Set(100);
	settings.Climate.Set(50);
	settings.Wind.Set(0, 0, -10, 10);
	C4Weather weather;
	FixedRandom(42);
	weather.Init(settings);
	EXPECT_EQ(RandomCount, 4);
	settings.Wind.Set(8, 0, -10, 10);
	for (int frame = 1; frame <= 1000; ++frame)
	{
		clock.Advance();
		const bool changed = weather.Execute(clock, settings);
		ASSERT_EQ(changed, frame % 70 == 0);
		if (frame == 69)
		{
			EXPECT_EQ(weather.Season, 10);
		}
		if (frame == 70)
		{
			EXPECT_EQ(weather.Season, 0);
		}
		if (frame == 35)
		{
			EXPECT_EQ(weather.Temperature, -1);
		}
		if (frame == 999)
		{
			EXPECT_EQ(RandomCount, 4);
			EXPECT_EQ(weather.Wind, 0);
		}
	}
	EXPECT_EQ(RandomCount, 5);
	EXPECT_EQ(weather.TargetWind, 8);
	EXPECT_EQ(weather.Wind, 1);
}
