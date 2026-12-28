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

// The control mode of a client that joins a running game, before it learns the real one

#include <C4Include.h>
#include "control/C4Control.h"
#include "game/C4Application.h"
#include "game/C4Game.h"
#include "network/C4GameControlNetwork.h"
#include "network/C4Network2.h"

#include <gtest/gtest.h>

#include <new>

namespace
{
	constexpr int32_t StartTick = 5, Joiner = 1;

	class JoinerControlNetwork : public C4GameControlNetwork
	{
	public:
		JoinerControlNetwork() : C4GameControlNetwork(&C4Application::Instance().Control) { }

		// The object never gets zeroed memory by chance. Volatile, so that the compiler keeps the writes.
		static void *operator new(size_t iSize)
		{
			void *pMem = ::operator new(iSize);
			for (size_t i = 0; i < iSize; ++i) static_cast<volatile unsigned char *>(pMem)[i] = 0x55;
			return pMem;
		}
		static void operator delete(void *pMem) { ::operator delete(pMem); }

		bool IsHost() const { return fHost; }

		// Load the savegame of a running game, then catch up to the host's current tick
		void Join()
		{
			ASSERT_TRUE(Init(Joiner, false, StartTick, false, &C4Application::Instance().Network));
			SetRunning(true, StartTick + 10);
		}

		void ReceiveFromHost(int32_t iTick)
		{
			C4GameControlPacket Pkt;
			Pkt.Set(C4ClientIDHost, iTick, C4Control());
			HandleControl(C4ClientIDHost, Pkt);
		}
	};

	class C4GameControlNetworkInitTest : public testing::Test
	{
	protected:
		void SetUp() override
		{
			// The only activated client is the host
			C4ClientCore Host;
			Host.SetID(C4ClientIDHost);
			Host.SetActivated(true);
			C4Game::Active().Clients.Add(Host);
		}
	private:
		std::unique_ptr<C4Application> pApp = std::make_unique<C4Application>();
	};
}

TEST_F(C4GameControlNetworkInitTest, DefaultMode)
{
	auto pNetwork = std::make_unique<JoinerControlNetwork>();
	EXPECT_EQ(pNetwork->GetCtrlMode(), CNM_Decentral);
	EXPECT_FALSE(pNetwork->IsHost());
}

// In decentral mode, nobody sends the complete control of a tick. The joining client has to put it together
// itself, before it reaches the host's tick and is told the control mode.
TEST_F(C4GameControlNetworkInitTest, CatchUpAfterJoin)
{
	auto pNetwork = std::make_unique<JoinerControlNetwork>();
	pNetwork->Join();
	EXPECT_FALSE(pNetwork->CtrlReady(StartTick));
	pNetwork->ReceiveFromHost(StartTick);
	EXPECT_TRUE(pNetwork->CtrlReady(StartTick));
}

// The mode of the previous game must not be used either
TEST_F(C4GameControlNetworkInitTest, CatchUpAfterCentralGame)
{
	auto pNetwork = std::make_unique<JoinerControlNetwork>();
	pNetwork->Join();
	pNetwork->SetCtrlMode(CNM_Central);
	pNetwork->Clear();
	pNetwork->Join();
	pNetwork->ReceiveFromHost(StartTick);
	EXPECT_TRUE(pNetwork->CtrlReady(StartTick));
}
