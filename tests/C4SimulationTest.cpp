// Distributed under the ISC license. See COPYING.
#include "C4Include.h"
#include "game/C4SimulationClock.h"
#include "game/C4SimulationScript.h"
#include "script/C4ScriptHost.h"
#include "game/C4SimulationTrace.h"
#include "landscape/C4Instability.h"
#include "landscape/C4MaterialContact.h"
#include "landscape/C4Scenario.h"
#include "landscape/C4TemperatureScan.h"
#include "landscape/C4Weather.h"
#include "lib/C4Random.h"
#include "player/C4PlayerStart.h"

#include <gtest/gtest.h>

TEST(PlayerStart, ExplicitAxesDrawBeforeRandomFallback)
{
	C4RandomStream stream, expected;
	stream.Seed(42);
	expected.Seed(42);
	const auto outside = SynchronizedRandom().Fingerprint();
	const C4SVal zoom(4, 2, 1, 8);
	int32_t position = -1;
	auto unused = [](int) { ADD_FAILURE() << "Unexpected team slot lookup"; return false; };

	const auto y = 10 * zoom.Evaluate(expected);
	const int32_t x = 16 + expected.Draw(288);
	EXPECT_EQ(ResolvePlayerStart(-1, 10, 320, 200, zoom, stream, 1, 0, position, unused),
	          std::make_pair(x, y));
	const auto explicitX = 12 * zoom.Evaluate(expected);
	zoom.Evaluate(expected);
	EXPECT_EQ(ResolvePlayerStart(12, 150, 320, 200, zoom, stream, 4, 2, position, unused),
	          std::make_pair(explicitX, 199));
	EXPECT_EQ(position, -1);
	EXPECT_EQ(stream.Count(), 4);
	EXPECT_EQ(stream.Fingerprint(), expected.Fingerprint());
	EXPECT_EQ(SynchronizedRandom().Fingerprint(), outside);
}

TEST(PlayerStart, WrapsOccupiedSlotsAndReusesPreferenceWhenFull)
{
	C4RandomStream stream;
	stream.Seed(42);
	const C4SVal zoom(2);
	int32_t position = -1;
	auto start = ResolvePlayerStart(-1, 10, 332, 200, zoom, stream, 4, 3, position,
	                                [](int slot) { return slot == 3 || slot == 0; });
	EXPECT_EQ(position, 1);
	EXPECT_EQ(start.first, 116);
	int checks = 0;
	start = ResolvePlayerStart(-1, 10, 332, 200, zoom, stream, 4, 8, position,
	                           [&](int) { ++checks; return true; });
	EXPECT_EQ(checks, 4);
	EXPECT_EQ(position, 3);
	EXPECT_EQ(start.first, 316);
	EXPECT_EQ(stream.Count(), 2);
}

TEST(SimulationTrace, PausesNestAndPlaybackEndsLocally)
{
	C4SimulationTrace first, second;
	int received = 0, other = 0;
	auto count = [&](C4RecordChunkType, const void *, int) { ++received; };
	first.SetReceiver(count);
	second.SetReceiver([&](C4RecordChunkType, const void *, int) { ++other; });
	const auto marker = static_cast<C4RecordChunkType>(0x82);
	{
		C4DebugRecOff outer(first);
		{
			C4DebugRecOff inner(first);
			first(marker, nullptr, 0);
			inner.Clear();
			inner.Clear();
		}
		first(marker, nullptr, 0);
		second(marker, nullptr, 0);
	}
	EXPECT_EQ(received, 0);
	EXPECT_EQ(other, 1);
	{
		C4DebugRecOff disabled(first, false);
		first(marker, nullptr, 0);
	}
	first.Finish();
	first(marker, nullptr, 0);
	second(marker, nullptr, 0);
	EXPECT_EQ(received, 1);
	EXPECT_EQ(other, 2);
	first.SetReceiver(count);
	first(marker, nullptr, 0);
	EXPECT_EQ(received, 2);
}

TEST(MaterialContact, ConversionChangesOnlyTheMovingPixel)
{
	int32_t x = 4, y = 8, mat = 3;
	C4Real dx = itofix(1), dy = itofix(-2);
	bool stop = false;
	const C4MaterialContact contact{x, y, x, y, dx, dy, mat, mat, meePXSMove, &stop};
	EXPECT_FALSE(contact.ConvertTo(0, 4));
	EXPECT_EQ(mat, 0);
	EXPECT_EQ(contact.targetMaterial, 3);
	EXPECT_EQ(dx, Fix0);
	EXPECT_EQ(dy, Fix0);
	EXPECT_TRUE(stop);
}

TEST(MaterialContact, ConversionToSkyOrMissingMaterialConsumesParticle)
{
	int32_t x = 4, y = 8, mat = 1;
	C4Real dx = itofix(1), dy = itofix(-2);
	const C4MaterialContact contact{x, y, x, y, dx, dy, mat, 0, meePXSPos};
	EXPECT_TRUE(contact.ConvertTo(-1, 4));
	EXPECT_EQ(mat, -1);
	EXPECT_TRUE(contact.ConvertTo(4, 4));
	EXPECT_EQ(mat, 4);
	EXPECT_EQ(dx, itofix(1));
	EXPECT_EQ(dy, itofix(-2));
}

TEST(MaterialContact, UnchangedScriptSpeedRetainsSubpixelPrecision)
{
	int32_t x = 4, y = 8, mat = 1;
	C4Real dx = itofix(1, 3), dy = itofix(-1, 7);
	bool stop = false;
	const C4MaterialContact contact{x, y, x, y, dx, dy, mat, 0, meePXSMove, &stop};
	const auto before = contact.GetScriptVelocity();
	contact.ApplyScriptMotion(before, x, y, before);
	EXPECT_FALSE(stop);
	EXPECT_EQ(dx, itofix(1, 3));
	EXPECT_EQ(dy, itofix(-1, 7));

	contact.ApplyScriptMotion(before, 5, 6, {-25, 50});
	EXPECT_TRUE(stop);
	EXPECT_EQ(x, 5);
	EXPECT_EQ(y, 6);
	EXPECT_EQ(contact.targetX, 4);
	EXPECT_EQ(contact.targetY, 8);
	EXPECT_EQ(dx, C4REAL100(-25));
	EXPECT_EQ(dy, C4REAL100(50));
}

TEST(TerrainInstability, VisitsNeighboursInOrderAndStopsAtMovers)
{
	using C4Instability::Result;
	std::vector<std::pair<int32_t, int32_t>> visited;
	auto check = [&](int32_t x, int32_t y, bool)
	{
		visited.emplace_back(x, y);
		if (x == 0 && y == 0) return Result::PixelRemoved;
		return x == 1 ? Result::MoverCreated : Result::Unchanged;
	};
	EXPECT_TRUE(C4Instability::Propagate(0, 0, 0, check));
	const decltype(visited) expected{{0, 0}, {1, 0}, {-1, 0}, {0, -1}, {0, 1}};
	EXPECT_EQ(visited, expected);
	EXPECT_TRUE(C4Instability::Propagate(1, 0, 0, check));
	EXPECT_FALSE(C4Instability::Propagate(-1, 0, 0, check));
}

TEST(TerrainInstability, LimitsSinglePixelRemovalButStillChecksLiquids)
{
	using C4Instability::Result;
	int32_t removed = 0, movers = 0;
	auto check = [&](int32_t x, int32_t y, bool allow_removal)
	{
		if (y != 0 || x != removed) return Result::Unchanged;
		if (!allow_removal)
		{
			++movers;
			return Result::MoverCreated;
		}
		++removed;
		return Result::PixelRemoved;
	};
	EXPECT_TRUE(C4Instability::Propagate(0, 0, 0, check));
	EXPECT_EQ(removed, 10);
	EXPECT_EQ(movers, 1);
}

TEST(TemperatureScan, FollowsSurfaceAndStopsAtUnconvertedNeighbour)
{
	// Empty, water, ice. The second column rises one pixel above the first.
	int32_t grid[5][2] = {{0, 0}, {0, 1}, {1, 1}, {1, 1}, {1, 1}};
	auto read = [&](int32_t x, int32_t y) { return grid[y][x]; };
	auto freeze = [&](int32_t x, int32_t y)
	{
		return ConvertTemperatureColumn(2, 5, x, y, 1, 2, 0, 2, read,
			[&](int32_t row) { grid[row][x] = 2; });
	};
	EXPECT_EQ(freeze(0, 2), 1);
	EXPECT_EQ(grid[2][0], 2);
	EXPECT_EQ(grid[3][0], 1);
	EXPECT_EQ(freeze(1, 1), 2);
	EXPECT_EQ(grid[1][1], 2);
	EXPECT_EQ(grid[2][1], 2);
	EXPECT_EQ(grid[3][1], 1);
	EXPECT_EQ(freeze(1, 3), 0);
}

TEST(TemperatureScan, ConvertsUpwardsAndObservesInstability)
{
	int32_t column[] = {1, 1, 1, 1};
	auto read = [&](int32_t, int32_t y) { return column[y]; };
	EXPECT_EQ(ConvertTemperatureColumn(1, 4, 0, 3, 1, 2, 1, 3, read,
		[&](int32_t y)
		{
			column[y] = 2;
			if (y == 3) column[1] = 0;
		}), 2);
	EXPECT_EQ(column[3], 2);
	EXPECT_EQ(column[2], 2);
	EXPECT_EQ(column[1], 0);
	EXPECT_EQ(column[0], 1);
	EXPECT_EQ(ConvertTemperatureColumn(1, 4, 0, 0, 1, 2, 1, 0, read,
		[&](int32_t y) { column[y] = 2; }), 1);
	EXPECT_EQ(column[0], 2);
}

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

TEST(SimulationScript, CallbacksUseTheirOwnClockWeatherAndRandomStream)
{
	C4StringTable strings;
	struct World
	{
		C4SimulationClock clock;
		C4Weather weather;
		C4RandomStream random;
		C4AulScriptEngine scripts;

		explicit World(int seed)
		{
			random.Seed(seed);
			InitCoreFunctionMap(&scripts, &random);
			InitSimulationFunctions(scripts, clock, weather);
		}

		~World() { scripts.GameScript.Clear(); }
	};

	World first(42);
	ASSERT_TRUE(first.scripts.GameScript.LoadData("SimulationTest", R"(
		func Configure()
		{
			SetSeason(101);
			SetClimate(-80);
			SetTemperature(20);
			SetWind(120);
			return GetSeason() == 100 && GetClimate() == -50 && GetTemperature() == 20;
		}

		func Sample(int expected)
		{
			return FrameCounter() == 71 && GetSeason() == 0 && GetTemperature() == 19 && Random(10) == expected;
		}
	)", nullptr));
	first.scripts.Link(nullptr);
	ASSERT_EQ(0, first.scripts.errCnt);

	World second(7);
	C4RandomScope otherStream(second.random);
	const auto untouched = second.random.Fingerprint();
	auto &script = first.scripts.GameScript;
	ASSERT_EQ(C4Value(true), script.Call("Configure", nullptr, true));
	EXPECT_EQ(100, first.weather.Wind);
	EXPECT_EQ(100, first.weather.TargetWind);

	C4SWeather settings{};
	settings.StartSeason.Set(0, 0, 0, 100);
	settings.Wind.Set(0, 0, -100, 100);
	first.weather.YearSpeed = 200;
	first.clock.FrameCounter = 70;
	first.clock.iTick35 = 34;
	first.clock.Advance();
	ASSERT_TRUE(first.weather.Execute(first.clock, settings, first.random));
	C4RandomStream expected;
	expected.Seed(42);
	C4AulParSet args(static_cast<int>(expected.Draw(10)));
	EXPECT_EQ(C4Value(true), script.Call("Sample", &args, true));
	EXPECT_EQ(expected.Fingerprint(), first.random.Fingerprint());
	EXPECT_EQ(untouched, second.random.Fingerprint());
	EXPECT_EQ(0, second.clock.FrameCounter);
	EXPECT_EQ(0, second.weather.Wind);
	EXPECT_EQ(0, second.weather.Temperature);
	EXPECT_EQ(&second.scripts, &C4AulScriptEngine::Active());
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
	C4RandomStream stream;
	stream.Seed(42);
	const auto outside = SynchronizedRandom().Fingerprint();
	weather.Init(settings, stream);
	EXPECT_EQ(stream.Count(), 4);
	settings.Wind.Set(8, 0, -10, 10);
	for (int frame = 1; frame <= 1000; ++frame)
	{
		clock.Advance();
		const bool changed = weather.Execute(clock, settings, stream);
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
			EXPECT_EQ(stream.Count(), 4);
			EXPECT_EQ(weather.Wind, 0);
		}
	}
	EXPECT_EQ(stream.Count(), 5);
	EXPECT_EQ(SynchronizedRandom().Fingerprint(), outside);
	EXPECT_EQ(weather.TargetWind, 8);
	EXPECT_EQ(weather.Wind, 1);
}
