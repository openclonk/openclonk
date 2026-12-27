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
#include "control/C4Control.h"
#include "game/C4Application.h"
#include "network/C4GameControlNetwork.h"

#include <gtest/gtest.h>

namespace
{
	constexpr int32_t Client = 1;

	class TestControlNetwork : public C4GameControlNetwork
	{
	public:
		TestControlNetwork() : C4GameControlNetwork(&C4Application::Instance().Control)
		{
			eMode = CNM_Decentral; fHost = false;
			iControlReady = -1;
			fEnabled = true; fRunning = true;
		}

		// One control of the client per tick, either directly from it or in the complete control of the tick
		void Receive(int32_t iClientID, int32_t iTick)
		{
			C4Control Ctrl;
			Ctrl.Add(CID_Synchronize, std::make_unique<C4ControlSynchronize>());
			C4GameControlPacket Pkt;
			Pkt.Set(iClientID, iTick, Ctrl);
			HandleControl(iClientID, Pkt);
		}
		using C4GameControlNetwork::AddClient;

		// How much control is executed in this tick
		int CountControl(int32_t iTick)
		{
			C4GameControlPacket *pPkt = getCtrl(C4ClientIDAll, iTick);
			if (!pPkt) return -1;
			int iCount = 0;
			for (C4IDPacket *pCtrl = pPkt->getControl().firstPkt(); pCtrl; pCtrl = pPkt->getControl().nextPkt(pCtrl)) ++iCount;
			return iCount;
		}
	};

	class C4GameControlNetworkTest : public testing::Test
	{
	protected:
		C4GameControlNetworkTest() { C4Application::Instance().Control.ControlTick = 3; }
	private:
		std::unique_ptr<C4Application> pApp = std::make_unique<C4Application>();
	};
}

// A client that is behind has the complete control of later ticks already when it learns that another
// client was activated. Control in there must not be executed again.
TEST_F(C4GameControlNetworkTest, ActivationWhileBehind)
{
	TestControlNetwork Network;
	for (int32_t iTick = 0; iTick <= 5; ++iTick) Network.Receive(C4ClientIDAll, iTick);
	for (int32_t iTick = 3; iTick <= 5; ++iTick) Network.Receive(Client, iTick);
	ASSERT_TRUE(Network.CtrlReady(5));
	Network.AddClient(Client, "Test");
	Network.Receive(Client, 6);
	Network.Receive(Client, 7);
	EXPECT_EQ(Network.CountControl(6), 1);
	EXPECT_EQ(Network.CountControl(7), 1);
}

// Without complete control of later ticks, all control from the current tick on is needed.
TEST_F(C4GameControlNetworkTest, ActivationInTime)
{
	TestControlNetwork Network;
	Network.AddClient(C4ClientIDHost, "Host");
	for (int32_t iTick = 0; iTick <= 2; ++iTick) Network.Receive(C4ClientIDAll, iTick);
	Network.Receive(Client, 3);
	Network.AddClient(Client, "Test");
	Network.Receive(C4ClientIDHost, 3);
	ASSERT_TRUE(Network.CtrlReady(3));
	EXPECT_EQ(Network.CountControl(3), 2);
}
