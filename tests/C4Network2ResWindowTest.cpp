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

#include "C4Include.h"
#include "network/C4Network2ResWindow.h"

#include <gtest/gtest.h>

#include <deque>
#include <random>
#include <vector>

namespace
{
const double ChunkBytes = 10 * 1024;

// Downloads chunks over a link with a queue, in steps of 1 ms
struct Link
{
	double RoundTrip, ChunkTime; // (ms)
	double Jitter{0}; // (ms)
	double Loss{0}; // chance that a chunk has to be sent again
	double Free{0}; // when the link has sent everything
	uint32_t Now{0};
	std::deque<std::pair<double, uint32_t>> UnderWay; // (arrival, request)
	std::vector<uint32_t> Arrivals;
	size_t MaxUnderWay{0};
	double QueueSum{0}; // of the time new data would have to wait each ms
	std::mt19937 Random{1};

	Link(double iRoundTrip, double iMbit) : RoundTrip(iRoundTrip), ChunkTime(ChunkBytes * 8 / 1000 / iMbit) {}

	// returns the time taken
	uint32_t Load(C4Network2ResWindow &Window, int32_t iChunks)
	{
		const uint32_t iStart = Now;
		QueueSum = 0; MaxUnderWay = 0;
		for (int32_t iRequested = 0, iReceived = 0; ; ++Now)
		{
			for (; !UnderWay.empty() && UnderWay.front().first <= Now; UnderWay.pop_front())
			{
				Window.OnChunk(UnderWay.size(), UnderWay.front().second, Now);
				Arrivals.push_back(Now);
				++iReceived;
			}
			if (iReceived == iChunks) return Now - iStart;
			for (; iRequested < iChunks && static_cast<int32_t>(UnderWay.size()) < Window.getSize() && Window.Request(Now); ++iRequested)
			{
				Free = std::max(Free, Now + RoundTrip / 2) + ChunkTime;
				double iArrival = Free + RoundTrip / 2 + std::uniform_real_distribution<>(0, Jitter)(Random);
				if (std::uniform_real_distribution<>(0, 1)(Random) < Loss) iArrival += RoundTrip;
				// chunks arrive in order
				if (!UnderWay.empty()) iArrival = std::max(iArrival, UnderWay.back().first);
				UnderWay.emplace_back(iArrival, Now);
			}
			MaxUnderWay = std::max(MaxUnderWay, UnderWay.size());
			QueueSum += std::max(0.0, Free - (Now + RoundTrip / 2));
		}
	}

	double Queue(uint32_t iTime) const { return QueueSum / iTime; }
	double Transmission(int32_t iChunks) const { return iChunks * ChunkTime; }
};
}

TEST(C4Network2ResWindowTest, UsesFastLinks)
{
	// 4 MB at 50 Mbit/s. One chunk per round trip takes 21 s and 82 s.
	for (const auto &[iRoundTrip, iMaxTime] : {std::pair{0, 750}, {50, 1200}, {200, 3000}})
	{
		C4Network2ResWindow Window(128, 0);
		Link Net(iRoundTrip, 50);
		EXPECT_LT(Net.Load(Window, 410), iMaxTime) << "round trip " << iRoundTrip;
		EXPECT_LE(Net.MaxUnderWay, 128u);
	}
}

TEST(C4Network2ResWindowTest, KeepsQueueShort)
{
	for (double iMbit : {1., 5., 50.})
		for (double iRoundTrip : {0., 50., 200.})
		{
			SCOPED_TRACE(testing::Message() << iMbit << " Mbit/s, round trip " << iRoundTrip);
			C4Network2ResWindow Window(128, 0);
			Link Net(iRoundTrip, iMbit);
			const uint32_t iTime = Net.Load(Window, 1000);
			// the link is in use...
			EXPECT_LT(iTime, Net.Transmission(1000) * 1.5 + 20 * iRoundTrip);
			// ...but other packets wait for one or two chunks, or for the allowed delay
			EXPECT_LT(Net.Queue(iTime), std::max<double>(Net.ChunkTime * 2.5, C4NetResMaxQueueDelay));
		}
}

TEST(C4Network2ResWindowTest, ToleratesJitter)
{
	C4Network2ResWindow Window(128, 0);
	Link Net(50, 50);
	Net.Jitter = 15;
	EXPECT_LT(Net.Load(Window, 410), 2000u);
}

TEST(C4Network2ResWindowTest, ToleratesLoss)
{
	// about 1 % of the packets
	C4Network2ResWindow Window(128, 0);
	Link Net(50, 50);
	Net.Loss = 0.08;
	EXPECT_LT(Net.Load(Window, 410), 2500u);
	// about 5 %: must recover quickly each time
	C4Network2ResWindow Window5(128, 0);
	Net.Loss = 0.3;
	EXPECT_LT(Net.Load(Window5, 410), 7000u);
}

TEST(C4Network2ResWindowTest, AdaptsToChangedLink)
{
	C4Network2ResWindow Window(128, 0);
	Link Net(20, 50);
	Net.Load(Window, 410);
	// The way gets longer: this is not queueing, so the window must recover
	Net.RoundTrip = 120;
	Net.Load(Window, 410);
	EXPECT_LT(Net.Load(Window, 410), 3000u);
	// The link gets slow
	Net.ChunkTime = 80;
	Net.Load(Window, 200);
	EXPECT_LT(Net.Queue(Net.Load(Window, 100)), 160);
}

TEST(C4Network2ResWindowTest, SingleLateChunkDoesNotShrink)
{
	C4Network2ResWindow Window(128, 0);
	uint32_t iNow = 1000;
	while (Window.getSize() < 20) { iNow += 10; Window.OnChunk(Window.getSize(), iNow - 50, iNow); }
	const int32_t iSize = Window.getSize();
	Window.OnChunk(iSize, iNow - 500, iNow + 1);
	EXPECT_GE(Window.getSize(), iSize);
	for (int32_t i = 0; i < 40; ++i) { iNow += 10; Window.OnChunk(iSize, iNow - 50, iNow); }
	EXPECT_GE(Window.getSize(), iSize);
}

TEST(C4Network2ResWindowTest, GrowsOnlyWhenUsed)
{
	C4Network2ResWindow Window(128, 0);
	Window.OnChunk(1, 850, 900);
	const int32_t iSize = Window.getSize();
	ASSERT_EQ(iSize, 2);
	for (uint32_t iNow = 1000; iNow < 10000; iNow += 100) Window.OnChunk(1, iNow - 50, iNow);
	EXPECT_EQ(Window.getSize(), iSize);
}

TEST(C4Network2ResWindowTest, SharesSlowLink)
{
	// Several clients load from a host with 5 Mbit/s: there is no need for more
	// than one chunk each, and they must not keep a queue.
	const double iRoundTrip = 50, iChunkTime = ChunkBytes * 8 / 1000 / 5;
	struct Client
	{
		C4Network2ResWindow Window{128, 0};
		std::deque<std::pair<double, uint32_t>> UnderWay;
	};
	std::vector<Client> Clients(4);
	double Free = 0, QueueSum = 0;
	const uint32_t iTime = 20000;
	int32_t iReceived = 0;
	for (uint32_t iNow = 0; iNow < iTime; ++iNow)
	{
		for (Client &Cl : Clients)
		{
			for (; !Cl.UnderWay.empty() && Cl.UnderWay.front().first <= iNow; Cl.UnderWay.pop_front(), ++iReceived)
				Cl.Window.OnChunk(Cl.UnderWay.size(), Cl.UnderWay.front().second, iNow);
			while (static_cast<int32_t>(Cl.UnderWay.size()) < Cl.Window.getSize())
			{
				Free = std::max(Free, iNow + iRoundTrip / 2) + iChunkTime;
				Cl.UnderWay.emplace_back(Free + iRoundTrip / 2, iNow);
			}
		}
		QueueSum += std::max(0.0, Free - (iNow + iRoundTrip / 2));
	}
	EXPECT_GT(iReceived * iChunkTime, iTime * 0.9);
	EXPECT_LT(QueueSum / iTime, iChunkTime * 2.5);
}

TEST(C4Network2ResWindowTest, StartsOverAfterTimeout)
{
	C4Network2ResWindow Window(128, 0);
	Link Net(50, 50);
	Net.Load(Window, 410);
	Window.OnTimeout();
	EXPECT_EQ(Window.getSize(), 1);
	EXPECT_LT(Net.Load(Window, 410), 1500u);
}

TEST(C4Network2ResWindowTest, StaysWithinRelayLimits)
{
	// tools/web-relay: 2 MB/s with a burst of 4 MB. Browser queue: 512 KB.
	C4Network2ResWindow Window(32, 7);
	Link Net(1, 1000);
	Net.Load(Window, 3000);
	EXPECT_LT(Net.MaxUnderWay * ChunkBytes, 512 * 1024);
	double iAvailable = 4 * 1024 * 1024;
	uint32_t iLast = 0;
	for (uint32_t iArrival : Net.Arrivals)
	{
		iAvailable = std::min<double>(4 * 1024 * 1024, iAvailable + (iArrival - iLast) * 2097.152);
		iLast = iArrival;
		iAvailable -= ChunkBytes + 100;
		ASSERT_GT(iAvailable, 3 * 1024 * 1024);
	}
}
