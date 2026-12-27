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
#include "network/C4PeerProbe.h"

#include <gtest/gtest.h>

namespace
{
	const int Interval = 250; // C4NetTimer

	// Runs a probe that starts at time 0, with the round trip time that was
	// measured before. Checks happen every Interval.
	struct ProbeRun
	{
		C4PeerProbe Probe;
		uint32_t iNow{100000};
		const uint32_t iStart{iNow};
		C4TimeMilliseconds tLastRecv, tLastPong;
		int iPing;

		explicit ProbeRun(int iPing) : tLastRecv(iNow - 10), tLastPong(iNow - 200), iPing(iPing) { Probe.Start(iNow); }

		bool Check()
		{
			iNow += Interval;
			return Probe.Check(Interval, tLastRecv, tLastPong, iPing);
		}
		// time until the peer is given up, -1 if it isn't
		int GiveUpTime()
		{
			for (int i = 0; i < 200; i++)
				if (Check()) return iNow - iStart;
			return -1;
		}
	};
}

TEST(C4PeerProbeTest, SilentPeerIsGoneSoon)
{
	for (int iPing : {0, 50, 200, 400, 2000})
		EXPECT_EQ(ProbeRun(iPing).GiveUpTime(), 5250);
}

TEST(C4PeerProbeTest, ShortOutageAfterReset)
{
	// Reset, then nothing gets through for a while, then the peer sends again.
	for (int iPing : {0, 50, 400})
		for (int iOutage : {1000, 2000, 3000, 4000, 5000})
		{
			ProbeRun Run(iPing);
			for (int i = 0; i < iOutage / Interval; i++)
				EXPECT_FALSE(Run.Check()) << iOutage;
			Run.tLastRecv = Run.iNow + 1;
			EXPECT_FALSE(Run.Check()) << iOutage;
			Run.tLastRecv = Run.tLastPong = Run.iNow + 1 + iPing;
			EXPECT_FALSE(Run.Check()) << iOutage;
			EXPECT_FALSE(Run.Probe.isActive()) << iOutage;
		}
}

TEST(C4PeerProbeTest, RepeatedResets)
{
	// More resets neither add up for a peer that is alive...
	ProbeRun Alive(50);
	for (int i = 0; i < 200; i++)
	{
		Alive.Probe.Start(Alive.iNow);
		if (i % 8 == 0) Alive.tLastRecv = Alive.tLastPong = Alive.iNow + 60;
		EXPECT_FALSE(Alive.Check());
	}
	// ...nor give one that is gone more time.
	ProbeRun Gone(50);
	int iChecks = 1;
	while (!Gone.Check() && iChecks < 200) { Gone.Probe.Start(Gone.iNow); iChecks++; }
	EXPECT_EQ(iChecks * Interval, 5250);
}

TEST(C4PeerProbeTest, InactiveOrUnknownRoundTripTime)
{
	C4PeerProbe Probe;
	for (int i = 0; i < 200; i++)
		EXPECT_FALSE(Probe.Check(Interval, C4TimeMilliseconds::NegativeInfinity, C4TimeMilliseconds::NegativeInfinity, 50));
	EXPECT_EQ(ProbeRun(-1).GiveUpTime(), -1);
}

TEST(C4PeerProbeTest, AnswerEndsProbe)
{
	ProbeRun Run(400);
	EXPECT_FALSE(Run.Check());
	EXPECT_FALSE(Run.Check());
	Run.tLastRecv = Run.tLastPong = Run.iStart + 401; // ping sent 1 ms after the start
	EXPECT_FALSE(Run.Check());
	EXPECT_FALSE(Run.Probe.isActive());
	EXPECT_EQ(Run.GiveUpTime(), -1);
	// can be started again
	Run.Probe.Start(Run.iNow);
	EXPECT_NE(Run.GiveUpTime(), -1);
}

TEST(C4PeerProbeTest, PacketsFromBeforeAreNoAnswer)
{
	// The peer sent something and answered a ping, and then its process ended.
	ProbeRun Run(400);
	EXPECT_FALSE(Run.Check());
	Run.tLastRecv = Run.tLastPong = Run.iStart + 100;
	EXPECT_FALSE(Run.Check());
	EXPECT_TRUE(Run.Probe.isActive());
	EXPECT_NE(Run.GiveUpTime(), -1);
}

TEST(C4PeerProbeTest, AnyPacketKeepsPeer)
{
	// The answers are late (waiting for a lost packet), but the peer sends.
	ProbeRun Run(50);
	for (int i = 0; i < 100; i++)
	{
		if (i % 4 == 0) Run.tLastRecv = Run.iNow + 1;
		EXPECT_FALSE(Run.Check());
	}
}

TEST(C4PeerProbeTest, OwnProcessStopped)
{
	// Checks before the peer's packets are read, after 20 seconds without any.
	ProbeRun Run(50);
	EXPECT_FALSE(Run.Check());
	Run.iNow += 20000;
	EXPECT_FALSE(Run.Check());
	EXPECT_FALSE(Run.Check());
}
