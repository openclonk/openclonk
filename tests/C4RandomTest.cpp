// Distributed under the ISC license. See COPYING.
#include "C4Include.h"
#include "lib/C4Random.h"

#include <gtest/gtest.h>

TEST(RandomTest, RecordingObservesOnlySynchronizedDraws)
{
	C4RandomStream stream;
	stream.Seed(42);
	const auto expected = stream.Draw(100);
	const auto next = stream.Fingerprint();

	stream.Seed(42);
	int calls = 0;
	stream.SetRecorder([&](int count, uint32_t range, uint32_t value)
	{
		++calls;
		EXPECT_EQ(count, 1);
		EXPECT_EQ(range, 100u);
		EXPECT_EQ(value, expected);
	});
	UnsyncedRandom();
	EXPECT_EQ(stream.Draw(0), 0u);
	EXPECT_EQ(stream.Draw(100), expected);
	EXPECT_EQ(stream.Fingerprint(), next);
	stream.SetRecorder(nullptr);
	stream.Draw(100);
	EXPECT_EQ(calls, 1);
	EXPECT_EQ(stream.Count(), 2);
}

TEST(RandomTest, NestedGamesRestoreThePreviousStream)
{
	auto &fallback = SynchronizedRandom();
	const auto before = fallback.Fingerprint();
	C4RandomStream first, second, reference;
	reference.Seed(85);
	int calls = 0;
	first.SetRecorder([&](int count, uint32_t, uint32_t) { EXPECT_EQ(++calls, count); });
	{
		C4RandomScope outer(first);
		FixedRandom(85);
		EXPECT_EQ(Random(7), reference.Draw(7));
		{
			C4RandomScope inner(second);
			FixedRandom(42);
			EXPECT_EQ(Random(99), SeededRandom(42, 99));
			EXPECT_EQ(second.Count(), 1);
			EXPECT_EQ(first.Count(), 1);
		}
		EXPECT_EQ(Random(13), reference.Draw(13));
	}
	EXPECT_EQ(calls, 2);
	EXPECT_EQ(first.Fingerprint(), reference.Fingerprint());
	EXPECT_EQ(&SynchronizedRandom(), &fallback);
	EXPECT_EQ(fallback.Fingerprint(), before);
}

TEST(RandomTest, ReseedingPreservesOnlyThisStreamsObserver)
{
	C4RandomStream first, second;
	first.Seed(42);
	second.Seed(42);
	int calls = 0;
	first.SetRecorder([&](int count, uint32_t, uint32_t) { ++calls; EXPECT_EQ(count, 1); });
	const auto before = first.Fingerprint();
	EXPECT_EQ(first.Draw(1), 0u);
	EXPECT_EQ(second.Fingerprint(), before);
	first.Seed(42);
	EXPECT_EQ(first.Count(), 0);
	EXPECT_EQ(first.Fingerprint(), before);
	EXPECT_EQ(first.Draw(1200), second.Draw(1200));
	EXPECT_EQ(calls, 2);
}
