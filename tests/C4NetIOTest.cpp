/*
 * OpenClonk, http://www.openclonk.org
 *
 * Copyright (c) 2017, The OpenClonk Team and contributors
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
#include "network/C4NetIO.h"

#include <gtest/gtest.h>

#include <atomic>
#include <mutex>
#include <thread>

class C4NetIOTest : public ::testing::Test
{
protected:
	C4NetIOTest()
	{
#ifdef HAVE_WINSOCK
		AcquireWinSock();
#endif
	}

	~C4NetIOTest()
	{
#ifdef HAVE_WINSOCK
		ReleaseWinSock();
#endif
	}
};

TEST_F(C4NetIOTest, HostAddressCategories)
{
	static struct TestAddr
	{
		const char *addr;
		bool null, multicast, loopback, linklocal, priv;
	} addrs[] =
	{
		//                  null   mc     loopb  ll     priv
		{"0.0.0.0",         true,  false, false, false, false},
		{"192.168.0.1",     false, false, false, false, true},
		{"10.168.0.1",      false, false, false, false, true},
		{"172.16.10.1",     false, false, false, false, true},
		{"127.0.0.1",       false, false, true,  false, false},
		{"239.1.1.1",       false, true,  false, false, false},

		//                           null   mc     loopb  ll     priv
		{"::",                       true,  false, false, false, false},
		{"::1",                      false, false, true,  false, false},
		{"ff02::1",                  false, true,  false, false, false},
		{"ff15::1234",               false, true,  false, false, false},
		{"fe80::1234:abcd:def:1234", false, false, false, true,  false},
		{"fe80::1234:abcd:def:1234", false, false, false, true,  false},
		{"fd12::1234:abcd:def:1234", false, false, false, false, true},
		{"fc12::1234:abcd:def:1234", false, false, false, false, true},

		{nullptr, false, false, false, false, false},
	};

	for (auto t = addrs; t->addr; t++)
	{
		// TODO: While this produces better error messages than EXPECT_EQ, failures are still super confusing.
		auto check = [&](bool a, bool b)
		{
			if (a == b)
				return ::testing::AssertionSuccess();
			else
				return ::testing::AssertionFailure() << "addr = " << t->addr << " expected: " << b;
		};
		C4NetIO::HostAddress addr{std::string(t->addr)};
		EXPECT_TRUE(check(addr.IsNull(), t->null));
		EXPECT_TRUE(check(addr.IsMulticast(), t->multicast));
		EXPECT_TRUE(check(addr.IsLoopback(), t->loopback));
		EXPECT_TRUE(check(addr.IsLocal(), t->linklocal));
		EXPECT_TRUE(check(addr.IsPrivate(), t->priv));
	}
}


// Tests C4NetIOTCP::Bind
TEST_F(C4NetIOTest, TCPBind)
{
	if (getenv("SKIP_IPV6_TEST")) {
		printf("Skipping C4NetIOTest.TCPBind...\n");
		return;
	}

	C4NetIOTCP NetIO;
	ASSERT_TRUE(NetIO.Init());

	C4NetIO::addr_t addr(std::string_view("[::1]:0"));
	auto socket = NetIO.Bind(addr);
	ASSERT_NE(socket, nullptr);
	auto bound_addr = socket->GetAddress();
	EXPECT_TRUE(bound_addr.IsLoopback());
	EXPECT_EQ(bound_addr.GetFamily(), C4NetIO::addr_t::IPv6);
	EXPECT_NE(bound_addr.GetPort(), 0);

	NetIO.Close();
}

namespace
{
	// Records what a C4NetIO reports.
	struct UDPEvents : public C4NetIO::CBClass
	{
		std::vector<C4NetIO::addr_t> Connected, Disconnected;
		std::vector<std::pair<C4NetIO::addr_t, std::string>> Packets;
		bool OnConn(const C4NetIO::addr_t &AddrPeer, const C4NetIO::addr_t &AddrConnect, const C4NetIO::addr_t *pOwnAddr, C4NetIO *pNetIO) override
		{
			Connected.push_back(AddrPeer);
			return true;
		}
		void OnDisconn(const C4NetIO::addr_t &AddrPeer, C4NetIO *pNetIO, const char *szReason) override
		{
			Disconnected.push_back(AddrPeer);
		}
		void OnPacket(const class C4NetIOPacket &rPacket, C4NetIO *pNetIO) override
		{
			Packets.emplace_back(rPacket.getAddr(), std::string(getBufPtr<char>(rPacket), rPacket.getSize()));
		}
		bool IsConnected(const C4NetIO::addr_t &addr) const
		{
			return std::count(Connected.begin(), Connected.end(), addr) > std::count(Disconnected.begin(), Disconnected.end(), addr);
		}
	};

	void ExecuteFor(std::initializer_list<C4NetIO *> NetIOs, int iMilliseconds)
	{
		C4TimeMilliseconds tEnd = C4TimeMilliseconds::Now() + iMilliseconds;
		while (C4TimeMilliseconds::Now() < tEnd)
			for (C4NetIO *pNetIO : NetIOs)
				pNetIO->Execute(5);
	}
}

// A client connects to two addresses of the host at once, and the host's
// packets to the client all leave from one of them (on Linux, the client
// sends to 127.0.0.2 from 127.0.0.1, so the host answers it at 127.0.0.1).
// The host has to answer each attempt from the address it was sent to, or
// the client's attempts get each other's answers and close the connection
// that works.
TEST_F(C4NetIOTest, UDPMultiHomedHost)
{
	// needs a second loopback address
	SOCKET probe = ::socket(AF_INET, SOCK_DGRAM, 0);
	sockaddr_in probe_addr = {};
	probe_addr.sin_family = AF_INET;
	probe_addr.sin_addr.s_addr = htonl(0x7f000002);
	bool have_second_address = ::bind(probe, reinterpret_cast<sockaddr *>(&probe_addr), sizeof(probe_addr)) == 0;
#ifdef _WIN32
	closesocket(probe);
#else
	close(probe);
#endif
	if (!have_second_address)
		GTEST_SKIP() << "127.0.0.2 is not a local address";

	C4NetIOUDP Host, Client;
	UDPEvents HostEvents, ClientEvents;
	Host.SetCallback(&HostEvents);
	Client.SetCallback(&ClientEvents);
	uint16_t iPort = 0;
	for (int i = 0; i < 20 && !iPort; ++i)
	{
		uint16_t iTry = 20000 + rand() % 10000;
		if (Host.Init(iTry))
		{
			if (Client.Init(iTry + 1))
				iPort = iTry;
			else
				Host.Close();
		}
	}
	ASSERT_NE(iPort, 0);

	C4NetIO::addr_t First(std::string_view("127.0.0.1")), Second(std::string_view("127.0.0.2"));
	First.SetPort(iPort); Second.SetPort(iPort);
	ASSERT_TRUE(Client.Connect(First));
	ASSERT_TRUE(Client.Connect(Second));
	// Connection attempts are repeated every second, five times.
	ExecuteFor({&Host, &Client}, 3000);

	// The client keeps one connection to the host, the host one to the
	// client, and neither is dropped and made again ("reconnect").
	EXPECT_EQ(ClientEvents.Connected.size(), 1u);
	EXPECT_TRUE(ClientEvents.IsConnected(First.AsIPv6()) || ClientEvents.IsConnected(Second.AsIPv6()));
	ASSERT_FALSE(HostEvents.Connected.empty());
	EXPECT_EQ(HostEvents.Connected.size(), 1u);
	C4NetIO::addr_t ClientAddr = HostEvents.Connected.back();
	EXPECT_TRUE(HostEvents.IsConnected(ClientAddr));
	EXPECT_TRUE(HostEvents.Disconnected.empty());

	// and packets get through both ways.
	const char szToClient[] = "to client", szToHost[] = "to host";
	EXPECT_TRUE(Host.Send(C4NetIOPacket(szToClient, sizeof(szToClient), false, ClientAddr)));
	for (const C4NetIO::addr_t &addr : ClientEvents.Connected)
		if (ClientEvents.IsConnected(addr))
			Client.Send(C4NetIOPacket(szToHost, sizeof(szToHost), false, addr));
	ExecuteFor({&Host, &Client}, 500);
	auto Received = [](const UDPEvents &Events, const char *szData)
	{
		for (auto &Packet : Events.Packets)
			if (Packet.second == std::string(szData, strlen(szData) + 1))
				return true;
		return false;
	};
	EXPECT_TRUE(Received(ClientEvents, szToClient));
	EXPECT_TRUE(Received(HostEvents, szToHost));

	Client.Close();
	Host.Close();
}

// Two hosts connect to each other at the same time (two clients that learn
// of each other at once), each executing its C4NetIOUDP in its own thread
// like the game does. The connection must come up once on each side and
// stay: when the peer's Conn was handled while the other thread was still
// sending its own Conn, that Conn carried an outdated packet counter and the
// peer dropped the connection ("reconnect"). The race needs one thread to
// run in a window of a few instructions, so this rarely catches it; it does
// check that simultaneous connects end up with one working connection.
TEST_F(C4NetIOTest, UDPSimultaneousConnect)
{
	struct Events : public C4NetIO::CBClass
	{
		C4NetIOUDP *pNetIO = nullptr;
		std::mutex Lock;
		int iConnected = 0, iDisconnected = 0, iPackets = 0;
		bool OnConn(const C4NetIO::addr_t &AddrPeer, const C4NetIO::addr_t &AddrConnect, const C4NetIO::addr_t *pOwnAddr, C4NetIO *) override
		{
			{ std::lock_guard<std::mutex> Guard(Lock); ++iConnected; }
			// say hello at once, like C4Network2IO does
			const char szHello[] = "hello";
			pNetIO->Send(C4NetIOPacket(szHello, sizeof(szHello), false, AddrPeer));
			return true;
		}
		void OnDisconn(const C4NetIO::addr_t &, C4NetIO *, const char *) override
			{ std::lock_guard<std::mutex> Guard(Lock); ++iDisconnected; }
		void OnPacket(const class C4NetIOPacket &, C4NetIO *) override
			{ std::lock_guard<std::mutex> Guard(Lock); ++iPackets; }
	};
	for (int iTry = 0; iTry < 20; ++iTry)
	{
		C4NetIOUDP A, B;
		Events EventsA, EventsB;
		EventsA.pNetIO = &A; EventsB.pNetIO = &B;
		A.SetCallback(&EventsA); B.SetCallback(&EventsB);
		uint16_t iPort = 0;
		for (int i = 0; i < 20 && !iPort; ++i)
		{
			uint16_t iPortTry = 20000 + rand() % 10000;
			if (A.Init(iPortTry))
			{
				if (B.Init(iPortTry + 1))
					iPort = iPortTry;
				else
					A.Close();
			}
		}
		ASSERT_NE(iPort, 0);
		C4NetIO::addr_t AddrA(std::string_view("127.0.0.1")), AddrB(std::string_view("127.0.0.1"));
		AddrA.SetPort(iPort); AddrB.SetPort(iPort + 1);
		std::atomic<bool> fStop(false);
		std::thread ThreadA([&] { while (!fStop) A.Execute(5); });
		std::thread ThreadB([&] { while (!fStop) B.Execute(5); });
		std::thread ConnectB([&] { B.Connect(AddrA); });
		A.Connect(AddrB);
		ConnectB.join();
		// wait for the hellos, and a bit for anything that would follow
		auto Greeted = [](Events &E) { std::lock_guard<std::mutex> Guard(E.Lock); return E.iPackets > 0; };
		C4TimeMilliseconds tEnd = C4TimeMilliseconds::Now() + 1000;
		while (C4TimeMilliseconds::Now() < tEnd && !(Greeted(EventsA) && Greeted(EventsB)))
			std::this_thread::sleep_for(std::chrono::milliseconds(1));
		std::this_thread::sleep_for(std::chrono::milliseconds(20));
		fStop = true;
		ThreadA.join(); ThreadB.join();
		EXPECT_EQ(EventsA.iConnected, 1) << "try " << iTry;
		EXPECT_EQ(EventsB.iConnected, 1) << "try " << iTry;
		EXPECT_EQ(EventsA.iDisconnected, 0) << "try " << iTry;
		EXPECT_EQ(EventsB.iDisconnected, 0) << "try " << iTry;
		EXPECT_EQ(EventsA.iPackets, 1) << "try " << iTry;
		EXPECT_EQ(EventsB.iPackets, 1) << "try " << iTry;
		A.Close(); B.Close();
		if (HasFailure()) break;
	}
}
