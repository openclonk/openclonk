// Distributed under the ISC license. See COPYING.
#include "C4Include.h"
#include "lib/C4Random.h"

#include <gtest/gtest.h>

TEST(RandomTest, RecordingObservesOnlySynchronizedDraws)
{
	FixedRandom(42);
	const auto expected = Random(100);
	const auto next = RandomFingerprint();

	FixedRandom(42);
	static int calls;
	calls = 0;
	SetRandomRecorder([](int count, uint32_t range, uint32_t value)
	{
		++calls;
		EXPECT_EQ(count, 1);
		EXPECT_EQ(range, 100u);
		EXPECT_LT(value, range);
	});
	UnsyncedRandom();
	EXPECT_EQ(Random(0), 0u);
	EXPECT_EQ(Random(100), expected);
	EXPECT_EQ(RandomFingerprint(), next);
	SetRandomRecorder(nullptr);
	Random(100);
	EXPECT_EQ(calls, 1);
	EXPECT_EQ(RandomCount, 2);
}
