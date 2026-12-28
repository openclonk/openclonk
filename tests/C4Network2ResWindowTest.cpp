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

#include <cmath>
#include <deque>
#include <random>
#include <vector>

namespace
{
const double ChunkBytes = 10 * 1024;

// Clients that load from one host over its connection with a queue, in steps of 1 ms
struct Link
{
	struct Client
	{
		C4Network2ResWindow Window{0};
		std::deque<std::pair<double, uint32_t>> UnderWay; // (arrival, request)
		int32_t Requested{0}, Received{0}, MaxSize{0};
	};

	double RoundTrip, ChunkTime; // (ms)
	double Jitter{0}; // (ms)
	double Loss{0}; // chance that a chunk has to be sent again
	double Free{0}; // when the connection has sent everything
	uint32_t Now{0};
	std::vector<Client> Clients;
	std::vector<uint32_t> Arrivals;
	double QueueSum{0}; // of the time new data would have to wait each ms
	std::mt19937 Random{1};

	Link(double iRoundTrip, double iMbit, int32_t iClients = 1)
			: RoundTrip(iRoundTrip), ChunkTime(ChunkBytes * 8 / 1000 / iMbit), Clients(iClients) {}

	double Rand() { return std::uniform_real_distribution<>(0, 1)(Random); }
	double Queue() const { return std::max(0.0, Free - (Now + RoundTrip / 2)); }

	// each client loads a file; returns the time taken
	uint32_t Load(int32_t iChunks, int32_t iPing = -2)
	{
		const uint32_t iStart = Now;
		QueueSum = 0;
		for (Client &Cl : Clients) Cl.Requested = Cl.Received = Cl.MaxSize = 0;
		for (size_t iDone = 0; ; ++Now)
		{
			for (Client &Cl : Clients)
			{
				for (; !Cl.UnderWay.empty() && Cl.UnderWay.front().first <= Now; Cl.UnderWay.pop_front())
				{
					// a ping waits in the same queue
					Cl.Window.OnChunk(Cl.UnderWay.size(), Clients.size() - iDone, iPing != -2 ? iPing : std::lround(RoundTrip + Queue()), Cl.UnderWay.front().second, Now);
					Cl.MaxSize = std::max(Cl.MaxSize, Cl.Window.getSize());
					Arrivals.push_back(Now);
					if (++Cl.Received == iChunks) ++iDone;
				}
				for (; Cl.Requested < iChunks && static_cast<int32_t>(Cl.UnderWay.size()) < Cl.Window.getSize() && Cl.Window.Request(Now); ++Cl.Requested)
				{
					Free = std::max(Free, Now + RoundTrip / 2) + ChunkTime;
					double iArrival = Free + RoundTrip / 2 + Jitter * Rand();
					if (Rand() < Loss) iArrival += RoundTrip;
					// chunks arrive in order
					if (!Cl.UnderWay.empty()) iArrival = std::max(iArrival, Cl.UnderWay.back().first);
					Cl.UnderWay.emplace_back(iArrival, Now);
				}
			}
			if (iDone == Clients.size()) return Now - iStart;
			QueueSum += Queue();
		}
	}
};
}

TEST(C4Network2ResWindowTest, UsesFastLinks)
{
	// 4 MB at 50 Mbit/s. One chunk per round trip takes 21 s and 82 s.
	for (const auto &[iRoundTrip, iMaxTime] : {std::pair{0, 850}, {50, 2350}, {200, 8200}})
	{
		Link Net(iRoundTrip, 50);
		EXPECT_LT(Net.Load(410), iMaxTime) << "round trip " << iRoundTrip;
		EXPECT_LE(Net.Clients[0].MaxSize, C4NetResMaxWindow);
	}
}

TEST(C4Network2ResWindowTest, OneByOneOnSlowLinks)
{
	// This is what a running game was used to. More would make it wait.
	for (double iMbit : {1., 5.})
		for (double iRoundTrip : {0., 20., 50.})
			for (int32_t iClients : {1, 2, 4})
			{
				SCOPED_TRACE(testing::Message() << iMbit << " Mbit/s, round trip " << iRoundTrip << ", clients " << iClients);
				Link Net(iRoundTrip, iMbit, iClients);
				Net.Load(100);
				for (const Link::Client &Cl : Net.Clients) EXPECT_EQ(Cl.MaxSize, 1);
			}
}

TEST(C4Network2ResWindowTest, SharesFastLink)
{
	// Together, the clients use what one alone would use: they must not keep a queue,
	// and each is still faster than one by one
	for (double iRoundTrip : {20., 50., 200.})
		for (int32_t iClients : {2, 4})
		{
			SCOPED_TRACE(testing::Message() << "round trip " << iRoundTrip << ", clients " << iClients);
			Link Net(iRoundTrip, 50, iClients);
			const uint32_t iTime = Net.Load(410);
			EXPECT_LT(Net.QueueSum / iTime, 3);
			EXPECT_LT(iTime, 410 * (iRoundTrip + Net.ChunkTime) / 1.8);
		}
}

TEST(C4Network2ResWindowTest, MakesRoomForOthers)
{
	C4Network2ResWindow Window(0);
	uint32_t iNow = 1000;
	for (int32_t i = 0; i < 100; ++i) { iNow += 10; Window.OnChunk(Window.getSize(), 1, 50, iNow - 52, iNow); }
	EXPECT_EQ(Window.getSize(), 13);
	// three more clients start to load
	Window.OnChunk(13, 4, 50, iNow - 52, iNow);
	EXPECT_EQ(Window.getSize(), 4);
}

TEST(C4Network2ResWindowTest, DoesNotRelyOnFirstPingIfShared)
{
	// The connection is slow (16 ms per chunk), but the first ping had to wait for others
	for (int32_t iClients : {1, 4})
	{
		C4Network2ResWindow Window(0);
		uint32_t iNow = 1000;
		Window.OnChunk(1, iClients, -1, iNow - 85, iNow);
		for (int32_t i = 0; i < 20; ++i) { iNow += 100; Window.OnChunk(Window.getSize(), iClients, 90, iNow - 85, iNow); }
		if (iClients == 1) { EXPECT_GT(Window.getSize(), 1); continue; }
		EXPECT_EQ(Window.getSize(), 1);
		for (int32_t i = 0; i < 40; ++i) { iNow += 100; Window.OnChunk(1, iClients, 50, iNow - 66, iNow); }
		EXPECT_EQ(Window.getSize(), 1);
	}
}

TEST(C4Network2ResWindowTest, OneByOneWithoutPing)
{
	Link Net(50, 50);
	Net.Load(50, -1);
	EXPECT_EQ(Net.Clients[0].MaxSize, 1);
	Net.Load(50);
	EXPECT_GT(Net.Clients[0].MaxSize, 4);
}

TEST(C4Network2ResWindowTest, ToleratesJitterAndLoss)
{
	Link Jitter(50, 50);
	Jitter.Jitter = 12; // (ms)
	EXPECT_LT(Jitter.Load(410), 5000u);
	// about 1 % of the packets. One chunk per round trip takes 23 s.
	Link Loss(50, 50);
	Loss.Loss = 0.08;
	EXPECT_LT(Loss.Load(410), 5000u);
}

TEST(C4Network2ResWindowTest, ShrinksWhenLinkGetsSlow)
{
	Link Net(20, 50);
	Net.Load(410);
	EXPECT_GT(Net.Clients[0].Window.getSize(), 4);
	Net.ChunkTime = 80;
	Net.Load(60);
	EXPECT_EQ(Net.Clients[0].Window.getSize(), 1);
	// and does not try again
	Net.Load(100);
	EXPECT_EQ(Net.Clients[0].MaxSize, 1);
}

TEST(C4Network2ResWindowTest, SingleLateChunkDoesNotShrink)
{
	C4Network2ResWindow Window(0);
	uint32_t iNow = 1000;
	while (Window.getSize() < 10) { iNow += 10; Window.OnChunk(Window.getSize(), 1, 45, iNow - 50, iNow); }
	Window.OnChunk(10, 1, 45, iNow - 500, iNow + 1);
	EXPECT_GE(Window.getSize(), 10);
	for (int32_t i = 0; i < 40; ++i) { iNow += 10; Window.OnChunk(10, 1, 45, iNow - 50, iNow); }
	EXPECT_GE(Window.getSize(), 10);
}

TEST(C4Network2ResWindowTest, GrowsOnlyWhenUsed)
{
	C4Network2ResWindow Window(0);
	for (uint32_t iNow = 100; iNow < 500; iNow += 100) Window.OnChunk(1, 1, 45, iNow - 50, iNow);
	ASSERT_EQ(Window.getSize(), 2); // after 4 chunks
	for (uint32_t iNow = 1000; iNow < 10000; iNow += 100) Window.OnChunk(1, 1, 45, iNow - 50, iNow);
	EXPECT_EQ(Window.getSize(), 2);
}

TEST(C4Network2ResWindowTest, StartsOverAfterTimeout)
{
	Link Net(50, 50);
	Net.Load(410);
	Net.Clients[0].Window.OnTimeout();
	EXPECT_EQ(Net.Clients[0].Window.getSize(), 1);
	EXPECT_LT(Net.Load(410), 2350u);
}

TEST(C4Network2ResWindowTest, StaysWithinRelayLimits)
{
	// tools/web-relay: 2 MB/s with a burst of 4 MB. Browser queue: 512 KB.
	static_assert(C4NetResMaxWindow * 10 * 1024 < 512 * 1024);
	C4Network2ResWindow Window(7);
	double iAvailable = 4 * 1024 * 1024;
	for (uint32_t iNow = 0; iNow < 30000; ++iNow)
	{
		iAvailable = std::min(4 * 1024 * 1024., iAvailable + 2097.152);
		// chunks arrive at once
		while (Window.Request(iNow)) iAvailable -= ChunkBytes + 100;
		ASSERT_GT(iAvailable, 3 * 1024 * 1024);
	}
}
