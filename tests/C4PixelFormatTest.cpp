// OpenClonk, distributed under the ISC license. See COPYING for details.
#include "graphics/C4PixelFormat.h"
#include <gtest/gtest.h>

namespace
{
const C4PixelFormat rgba8{1, 24, 24, 8, 0, 0, 0, true, true, 8, 8, 8, 8};
const C4PixelFormat fp16{2, 48, 24, 8, 0, 0, 0, false, true, 16, 16, 16, 16};
const C4PixelFormat rgb10{3, 30, 24, 8, 0, 0, 0, true, true, 10, 10, 10, 2};

TEST(PixelFormat, PrefersSDRRegardlessOfOrder)
{
	for (bool legacy : {false, true})
	{
		const std::vector<int> expected{legacy ? 2 : 1};
		EXPECT_EQ(expected, ChoosePixelFormats({rgba8, rgb10, fp16}, legacy));
		EXPECT_EQ(expected, ChoosePixelFormats({fp16, rgb10, rgba8}, legacy));
	}
}

TEST(PixelFormat, PreservesSampleChoices)
{
	auto ms = rgba8;
	ms.id = 4;
	ms.buffers = 1;
	ms.samples = 4;
	EXPECT_EQ((std::vector<int>{1, 4}), ChoosePixelFormats({rgba8, fp16, ms}, false));
	EXPECT_EQ((std::vector<int>{2}), ChoosePixelFormats({rgba8, fp16, ms}, true));
	ms.samples = 1;
	EXPECT_TRUE(ChoosePixelFormats({ms}, false).empty());
}

TEST(PixelFormat, FallbackAndTieBreaks)
{
	auto software = rgba8;
	software.accelerated = false;
	EXPECT_EQ(std::vector<int>{3}, ChoosePixelFormats({software, fp16, rgb10}, false));
	EXPECT_EQ(std::vector<int>{2}, ChoosePixelFormats({fp16}, false));
	auto other = rgba8;
	other.id = 5;
	other.alpha = 0;
	other.stencil = 0;
	EXPECT_EQ(std::vector<int>{1}, ChoosePixelFormats({other, rgba8}, false));
	EXPECT_EQ(std::vector<int>{5}, ChoosePixelFormats({rgba8, other}, true));
	other.depth = 32;
	EXPECT_TRUE(ChoosePixelFormats({other}, false).empty());
}
}
