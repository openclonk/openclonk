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
#include "network/C4ControlPreSend.h"

#include <gtest/gtest.h>

TEST(C4ControlPreSendTest, DecentralSymmetricHostAndClient)
{
	// 2-player game with 60ms RTT: both host and client should compute 30ms one-way
	C4ControlPreSendInput HostIn;
	HostIn.fDecentral = true;
	HostIn.fHost = true;
	HostIn.DirectPeerPings = {60};

	C4ControlPreSendInput ClientIn;
	ClientIn.fDecentral = true;
	ClientIn.fHost = false;
	ClientIn.iHostPing = 60;

	int32_t iHostSendMs = -1, iClientSendMs = -1;
	ASSERT_TRUE(C4ControlPreSendEstimator::ComputeControlSendTimeMs(HostIn, iHostSendMs));
	ASSERT_TRUE(C4ControlPreSendEstimator::ComputeControlSendTimeMs(ClientIn, iClientSendMs));
	EXPECT_EQ(iHostSendMs, 30);
	EXPECT_EQ(iClientSendMs, 30);
}

TEST(C4ControlPreSendTest, DecentralTunnelDoesNotInflateDirectPeers)
{
	// Direct peer at 100ms RTT -> 50ms one-way; host at 40ms RTT -> 20ms direct, 40ms tunneled
	// Max should be 50ms (direct peer's half-RTT), not 100ms!
	C4ControlPreSendInput In;
	In.fDecentral = true;
	In.fHost = false;
	In.iHostPing = 40;
	In.iNumTunnels = 1;
	In.DirectPeerPings = {100};

	int32_t iSendMs = -1;
	ASSERT_TRUE(C4ControlPreSendEstimator::ComputeControlSendTimeMs(In, iSendMs));
	EXPECT_EQ(iSendMs, 50);

	// If host RTT is 80ms and direct peer is 40ms, tunneled path (~80ms) dominates
	In.iHostPing = 80;
	In.DirectPeerPings = {40};
	ASSERT_TRUE(C4ControlPreSendEstimator::ComputeControlSendTimeMs(In, iSendMs));
	EXPECT_EQ(iSendMs, 80);
}

TEST(C4ControlPreSendTest, CentralModeClientVsHost)
{
	C4ControlPreSendInput ClientIn;
	ClientIn.fDecentral = false;
	ClientIn.fHost = false;
	ClientIn.iHostPing = 60;
	int32_t iSendMs = -1;
	ASSERT_TRUE(C4ControlPreSendEstimator::ComputeControlSendTimeMs(ClientIn, iSendMs));
	EXPECT_EQ(iSendMs, 60);

	C4ControlPreSendInput HostIn;
	HostIn.fDecentral = false;
	HostIn.fHost = true;
	HostIn.DirectPeerPings = {60, 80};
	EXPECT_FALSE(C4ControlPreSendEstimator::ComputeControlSendTimeMs(HostIn, iSendMs));

	C4ControlPreSendEstimator Est;
	EXPECT_EQ(Est.Update(HostIn, 1), 1);
}

TEST(C4ControlPreSendTest, ImmediateInitialConvergence)
{
	C4ControlPreSendEstimator Est;
	C4ControlPreSendInput In;
	In.fDecentral = true;
	In.fHost = false;
	In.iHostPing = 80; // 40ms one-way -> at 38 FPS: (38 * 40000)/1e6 + 1 = 2 frames
	In.iElapsedMs = 26;

	int32_t iPreSend = Est.Update(In, 1);
	EXPECT_EQ(Est.GetAvgControlSendTimeUs(), 40000);
	EXPECT_EQ(iPreSend, 2);
}

TEST(C4ControlPreSendTest, TransientSpikeResistanceAndFastDecay)
{
	C4ControlPreSendEstimator Est;
	C4ControlPreSendInput In;
	In.fDecentral = true;
	In.fHost = false;
	In.iElapsedMs = 26; // ControlRate = 1 (~38 Hz)

	// Steady baseline: 30ms RTT (15ms one-way -> PreSend = 1)
	In.iHostPing = 30;
	int32_t iPreSend = Est.Update(In, 1);
	EXPECT_EQ(iPreSend, 1);

	// 500ms transient ping spike to 400ms RTT (200ms one-way)
	In.iHostPing = 400;
	int32_t iMaxPreSendDuringSpike = iPreSend;
	for (int i = 0; i < 19; ++i) // ~500ms
	{
		iPreSend = Est.Update(In, iPreSend);
		iMaxPreSendDuringSpike = std::max(iMaxPreSendDuringSpike, iPreSend);
	}
	// Outlier clamping prevents PreSend from jumping wildly high on a short spike
	EXPECT_LE(iMaxPreSendDuringSpike, 4);

	// Return to 30ms RTT and run for 4 seconds (~152 frames):
	// Should decay cleanly back down to PreSend = 1 (old 149/150 EMA took ~15-25s)
	In.iHostPing = 30;
	for (int i = 0; i < 152; ++i)
		iPreSend = Est.Update(In, iPreSend);
	EXPECT_EQ(iPreSend, 1);
	EXPECT_LT(Est.GetAvgControlSendTimeUs(), 20000);
}

TEST(C4ControlPreSendTest, ZeroMsLocalhostDecaysProperly)
{
	C4ControlPreSendEstimator Est;
	C4ControlPreSendInput In;
	In.fDecentral = true;
	In.fHost = false;
	In.iElapsedMs = 26;

	// Start at 120ms RTT (60ms one-way -> PreSend = 3)
	In.iHostPing = 120;
	int32_t iPreSend = Est.Update(In, 1);
	EXPECT_EQ(iPreSend, 3);

	// Drop to 0ms (localhost): must be treated as a valid sample and decay back to 1
	In.iHostPing = 0;
	for (int i = 0; i < 200; ++i) // ~5.2s
		iPreSend = Est.Update(In, iPreSend);
	EXPECT_EQ(iPreSend, 1);
	EXPECT_LT(Est.GetAvgControlSendTimeUs(), 5000);
}

TEST(C4ControlPreSendTest, UnknownNegativePingIgnored)
{
	C4ControlPreSendEstimator Est;
	C4ControlPreSendInput In;
	In.fDecentral = true;
	In.fHost = false;
	In.iHostPing = -1;
	In.DirectPeerPings = {-1, -1};

	EXPECT_EQ(Est.Update(In, 2), 2);
	EXPECT_FALSE(Est.HasEstimate());
}

TEST(C4ControlPreSendTest, HysteresisPreventsBoundaryOscillation)
{
	C4ControlPreSendEstimator Est;
	C4ControlPreSendInput In;
	In.fDecentral = true;
	In.fHost = false;
	In.iElapsedMs = 500;

	// Start right above the 1->2 boundary (26.3ms one-way = 54ms RTT -> 27ms one-way)
	In.iHostPing = 54;
	int32_t iPreSend = Est.Update(In, 1);
	EXPECT_EQ(iPreSend, 2);

	// Oscillate slightly around the boundary (50ms..56ms RTT => 25ms..28ms one-way):
	// Should remain rock-steady at 2 without bouncing to 1 and back!
	for (int i = 0; i < 10; ++i)
	{
		In.iHostPing = (i % 2 == 0) ? 50 : 56;
		iPreSend = Est.Update(In, iPreSend);
		EXPECT_EQ(iPreSend, 2);
	}

	// Once latency drops solidly below hysteresis margin (30ms RTT => 15ms one-way), drops to 1
	In.iHostPing = 30;
	for (int i = 0; i < 6; ++i)
		iPreSend = Est.Update(In, iPreSend);
	EXPECT_EQ(iPreSend, 1);
}

TEST(C4ControlPreSendTest, ControlRateIndependentSmoothing)
{
	// Simulate 2 seconds of decay from 100ms one-way to 20ms one-way at ControlRate=1 (dt=26ms)
	// vs ControlRate=3 (dt=78ms): both should reach nearly identical averages
	C4ControlPreSendEstimator EstCR1, EstCR3;
	C4ControlPreSendInput In;
	In.fDecentral = true;
	In.fHost = false;

	In.iHostPing = 200;
	In.iElapsedMs = 26;
	int32_t p1 = EstCR1.Update(In, 1);
	In.iElapsedMs = 78;
	int32_t p3 = EstCR3.Update(In, 1);

	In.iHostPing = 40;
	In.iElapsedMs = 26;
	for (int i = 0; i < 78; ++i) // 2028ms
		p1 = EstCR1.Update(In, p1);
	In.iElapsedMs = 78;
	for (int i = 0; i < 26; ++i) // 2028ms
		p3 = EstCR3.Update(In, p3);

	EXPECT_NEAR(EstCR1.GetAvgControlSendTimeUs(), EstCR3.GetAvgControlSendTimeUs(), 2500);
	EXPECT_EQ(p1, p3);
}

TEST(C4ControlPreSendTest, OverflowLimitScalesWithPreSend)
{
	// At ControlRate=1, high PreSend must raise overflow limit above PreSend to avoid false speedups
	EXPECT_EQ(ComputeControlOverflowLimit(1, 1), 3);
	EXPECT_EQ(ComputeControlOverflowLimit(2, 1), 4);
	EXPECT_EQ(ComputeControlOverflowLimit(5, 1), 7);

	// At ControlRate=3, PreSend=3 is only 1 control tick -> base limit 3 preserved
	EXPECT_EQ(ComputeControlOverflowLimit(3, 3), 3);
	EXPECT_EQ(ComputeControlOverflowLimit(9, 3), 5);
}

TEST(C4ControlPreSendTest, SlowDrawingClientCatchesUp)
{
	// A client joins 60 frames behind a host that plays 38 frames per second. The host activates it
	// when it is at most 20 frames behind, no matter how long the client takes to draw a frame.
	constexpr int32_t iGameTickMs = 26, iClientTickMs = 4;
	for (int32_t iDrawMs : {2, 10, 17, 30, 60, 150, 400})
	{
		SCOPED_TRACE(iDrawMs);
		int32_t iNow = 0, iFrame = 0, iLastDraw = -1000, iLastDrawMs = 0, iMaxGap = 0;
		while (60 + iNow / iGameTickMs - iFrame > 15 && iNow < 20000)
		{
			iNow += iClientTickMs;
			++iFrame;
			if (SkipDrawForCatchUp(60 + iNow / iGameTickMs - iFrame, iNow - iLastDraw, iLastDrawMs))
				continue;
			iNow += iDrawMs;
			iMaxGap = std::max(iMaxGap, iLastDrawMs ? iNow - iLastDraw : 0);
			iLastDraw = iNow;
			iLastDrawMs = iDrawMs;
		}
		EXPECT_LT(iNow, 5000);
		// still shows pictures: at most 250 ms of game between two draws
		EXPECT_LE(iMaxGap, 250 + iClientTickMs + iDrawMs);
	}
}

TEST(C4ControlPreSendTest, NoSkippedDrawsWithinNetworkJitter)
{
	// Less than 10 frames behind: draw every frame, even right after a slow draw
	EXPECT_FALSE(SkipDrawForCatchUp(0, 0, 100));
	EXPECT_FALSE(SkipDrawForCatchUp(9, 0, 100));
	EXPECT_TRUE(SkipDrawForCatchUp(10, 0, 100));
	// Drawing takes a quarter of the time, and a single very slow draw does not blank the screen for long
	EXPECT_TRUE(SkipDrawForCatchUp(50, 59, 20));
	EXPECT_FALSE(SkipDrawForCatchUp(50, 60, 20));
	EXPECT_FALSE(SkipDrawForCatchUp(50, 250, 2000));
}

TEST(C4ControlPreSendTest, AdaptiveControlRequestInterval)
{
	EXPECT_EQ(ComputeControlRequestIntervalMs(0), 500u);
	EXPECT_EQ(ComputeControlRequestIntervalMs(30000), 500u); // 30ms send time -> 500ms floor
	EXPECT_EQ(ComputeControlRequestIntervalMs(200000), 800u); // 200ms -> 800ms
	EXPECT_EQ(ComputeControlRequestIntervalMs(800000), 2000u); // clamped at 2000ms
}

TEST(C4ControlPreSendTest, FixedAndManualOverrides)
{
	C4ControlPreSendEstimator Est;
	C4ControlPreSendInput In;
	In.iHostPing = 200;
	In.iTargetFPS = -4; // debug override via FnSetPreSend
	EXPECT_EQ(Est.Update(In, 1), 4);

	In.iTargetFPS = 38;
	In.iManualPreSend = 6;
	EXPECT_EQ(Est.Update(In, 1), 6);
}
