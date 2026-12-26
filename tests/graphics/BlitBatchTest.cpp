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
#include "graphics/C4BlitBatch.h"

#include <gtest/gtest.h>

namespace
{
	// Records what would reach the graphics card
	struct RecordingDraw
	{
		struct Call
		{
			C4Surface *source;
			uint32_t color;
			std::vector<float> transform;
			std::vector<float> parts; // target x of each part
		};
		std::vector<Call> calls;
		uint32_t color{0};

		void ActivateBlitModulation(uint32_t clr) { color = clr; }
		bool BlitParts(C4Surface *source, C4Surface *, const std::vector<C4BlitPart> &parts, const C4BltTransform *transform)
		{
			Call call{source, color, {}, {}};
			if (transform) call.transform.assign(std::begin(transform->mat), std::end(transform->mat));
			for (const auto &part : parts) call.parts.push_back(part.tx);
			calls.push_back(call);
			return true;
		}
	};

	class BlitBatchTest : public ::testing::Test
	{
	protected:
		// Only used as identities
		char surfaces[3];
		C4Surface *page1{reinterpret_cast<C4Surface *>(&surfaces[0])};
		C4Surface *page2{reinterpret_cast<C4Surface *>(&surfaces[1])};
		C4Surface *target{reinterpret_cast<C4Surface *>(&surfaces[2])};
		RecordingDraw draw;
		C4BlitBatch<RecordingDraw> batch{draw, target, 4};

		static C4BlitPart Part(float x) { return {0, 0, 8, 8, x, 0, 8, 8}; }
		static C4BltTransform Shear(float shear, float offset)
		{
			C4BltTransform transform;
			transform.Set(1, shear, offset, 0, 1, 0, 0, 0, 1);
			return transform;
		}
	};
}

TEST_F(BlitBatchTest, EmptyBatchDrawsNothing)
{
	batch.Flush();
	EXPECT_TRUE(draw.calls.empty());
}

TEST_F(BlitBatchTest, EqualStateIsOneCall)
{
	for (int i = 0; i < 100; ++i) batch.Add(page1, Part(i), 0xffffffff);
	EXPECT_TRUE(draw.calls.empty());
	batch.Flush();
	batch.Flush();
	ASSERT_EQ(draw.calls.size(), 1u);
	EXPECT_EQ(draw.calls[0].source, page1);
	ASSERT_EQ(draw.calls[0].parts.size(), 100u);
	for (int i = 0; i < 100; ++i) EXPECT_EQ(draw.calls[0].parts[i], i);
}

TEST_F(BlitBatchTest, StateChangesKeepDrawingOrder)
{
	// Returning to an earlier state must not move a blit in front of the ones between
	batch.Add(page1, Part(0), 0xffffffff);
	batch.Add(page1, Part(1), 0xffff0000);
	batch.Add(page1, Part(2), 0xffffffff);
	batch.Add(page2, Part(3), 0xffffffff);
	batch.Add(page1, Part(4), 0xffffffff);
	batch.Flush();
	ASSERT_EQ(draw.calls.size(), 5u);
	const uint32_t colors[] = {0xffffffff, 0xffff0000, 0xffffffff, 0xffffffff, 0xffffffff};
	for (int i = 0; i < 5; ++i)
	{
		EXPECT_EQ(draw.calls[i].parts, std::vector<float>{static_cast<float>(i)});
		EXPECT_EQ(draw.calls[i].color, colors[i]);
		EXPECT_EQ(draw.calls[i].source, i == 3 ? page2 : page1);
	}
}

TEST_F(BlitBatchTest, OnlyEqualTransformsAreCombined)
{
	batch.Add(page1, Part(0), 0xffffffff);
	{
		// The transform is copied, so the caller's may go out of scope
		const C4BltTransform italic = Shear(-0.3f, 5);
		batch.Add(page1, Part(1), 0xffffffff, &italic);
	}
	const C4BltTransform same = Shear(-0.3f, 5), moved = Shear(-0.3f, 6), identity = Shear(0, 0);
	batch.Add(page1, Part(2), 0xffffffff, &same);
	batch.Add(page1, Part(3), 0xffffffff, &moved);
	// An identity transform selects different texture coordinates than none at all
	batch.Add(page1, Part(4), 0xffffffff, &identity);
	batch.Add(page1, Part(5), 0xffffffff);
	batch.Flush();
	ASSERT_EQ(draw.calls.size(), 5u);
	EXPECT_TRUE(draw.calls[0].transform.empty());
	EXPECT_EQ(draw.calls[1].parts, (std::vector<float>{1, 2}));
	EXPECT_EQ(draw.calls[1].transform, (std::vector<float>{1, -0.3f, 5, 0, 1, 0, 0, 0, 1}));
	EXPECT_EQ(draw.calls[2].transform[2], 6);
	EXPECT_EQ(draw.calls[3].transform, (std::vector<float>{1, 0, 0, 0, 1, 0, 0, 0, 1}));
	EXPECT_TRUE(draw.calls[4].transform.empty());
}
