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
#include <chrono>
#include <cstring>
#include <deque>
#include <functional>
#include <mutex>
#include <random>
#include <thread>
#ifndef _WIN32
#include <fcntl.h>
#include <unistd.h>
#endif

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

// A callback can close the same address again before the network thread
// releases the peer list and removes the cancelled attempt.
TEST_F(C4NetIOTest, TCPClosePendingConnectionOnce)
{
	struct TestTCP : C4NetIOTCP
	{
		void CheckClose()
		{
			const addr_t addr(std::string_view("127.0.0.1:12345"));
			SOCKET sock = CreateSocket(addr.GetFamily());
			ASSERT_NE(sock, INVALID_SOCKET);
			CStdShareLock lock(&PeerListCSec);
			AddConnectWait(sock, addr);
			EXPECT_TRUE(Close(addr));
			EXPECT_FALSE(Close(addr));
		}
	};

	TestTCP tcp;
	ASSERT_TRUE(tcp.Init());
	tcp.CheckClose();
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

namespace
{
	// In-process loopback UDP relay that injects controllable one-way latency
	// and deterministic or random packet drops between two C4NetIOUDP peers.
	class LossyUDPProxy
	{
		static constexpr uint8_t kIPIDData = 4;
		static constexpr uint8_t kIPIDCheck = 5;

		SOCKET SockA = INVALID_SOCKET;
		SOCKET SockB = INVALID_SOCKET;
		uint16_t PortA = 0;
		uint16_t PortB = 0;
		sockaddr_in PeerAAddr = {};
		sockaddr_in PeerBAddr = {};
		bool HasPeerA = false;
		bool HasPeerB = false;

		struct QueuedPkt
		{
			C4TimeMilliseconds Due;
			std::vector<uint8_t> Data;
		};
		std::deque<QueuedPkt> QueueAtoB;
		std::deque<QueuedPkt> QueueBtoA;

		static bool CreateBoundLoopbackSocket(SOCKET &outSock, uint16_t &outPort)
		{
			SOCKET s = ::socket(AF_INET, SOCK_DGRAM, 0);
			if (s == INVALID_SOCKET) return false;
#ifdef _WIN32
			u_long nonblock = 1;
			::ioctlsocket(s, FIONBIO, &nonblock);
#else
			::fcntl(s, F_SETFL, ::fcntl(s, F_GETFL, 0) | O_NONBLOCK);
#endif
			sockaddr_in addr = {};
			addr.sin_family = AF_INET;
			addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
			addr.sin_port = 0;
			if (::bind(s, reinterpret_cast<sockaddr *>(&addr), sizeof(addr)) != 0)
			{
#ifdef _WIN32
				::closesocket(s);
#else
				::close(s);
#endif
				return false;
			}
			socklen_t len = sizeof(addr);
			if (::getsockname(s, reinterpret_cast<sockaddr *>(&addr), &len) != 0)
			{
#ifdef _WIN32
				::closesocket(s);
#else
				::close(s);
#endif
				return false;
			}
			outSock = s;
			outPort = ntohs(addr.sin_port);
			return true;
		}

		static void CloseSocket(SOCKET &s)
		{
			if (s != INVALID_SOCKET)
			{
#ifdef _WIN32
				::closesocket(s);
#else
				::close(s);
#endif
				s = INVALID_SOCKET;
			}
		}

	public:
		int DelayAtoBMs = 0;
		int DelayBtoAMs = 0;
		std::function<bool(const std::vector<uint8_t> &)> DropAtoB;
		std::function<bool(const std::vector<uint8_t> &)> DropBtoA;
		int DataSeenAtoB = 0;
		int DataDroppedAtoB = 0;
		int CheckSeenBtoA = 0;
		int CheckDroppedBtoA = 0;

		~LossyUDPProxy()
		{
			CloseSocket(SockA);
			CloseSocket(SockB);
		}

		bool Init(uint16_t peerBPort)
		{
			if (!CreateBoundLoopbackSocket(SockA, PortA)) return false;
			if (!CreateBoundLoopbackSocket(SockB, PortB))
			{
				CloseSocket(SockA);
				return false;
			}
			PeerBAddr.sin_family = AF_INET;
			PeerBAddr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
			PeerBAddr.sin_port = htons(peerBPort);
			HasPeerB = true;
			return true;
		}

		C4NetIO::addr_t GetProxyAddrForA() const
		{
			C4NetIO::addr_t addr(std::string_view("127.0.0.1"));
			addr.SetPort(PortA);
			return addr;
		}

		// deliver a packet of the test's choice (e.g. one held back by a Drop
		// function) after those already on their way
		void InjectAtoB(std::vector<uint8_t> pkt) { QueueAtoB.push_back({C4TimeMilliseconds::Now(), std::move(pkt)}); }
		void InjectBtoA(std::vector<uint8_t> pkt) { QueueBtoA.push_back({C4TimeMilliseconds::Now(), std::move(pkt)}); }

		void Pump()
		{
			char buf[4096];
			C4TimeMilliseconds tNow = C4TimeMilliseconds::Now();

			// Drain A -> B
			for (;;)
			{
				sockaddr_in src = {};
				socklen_t srcLen = sizeof(src);
				int n = ::recvfrom(SockA, buf, sizeof(buf), 0, reinterpret_cast<sockaddr *>(&src), &srcLen);
				if (n <= 0) break;
				PeerAAddr = src;
				HasPeerA = true;
				std::vector<uint8_t> pkt(buf, buf + n);
				uint8_t id = pkt[0] & 0x7F;
				if (id == kIPIDData) ++DataSeenAtoB;
				if (DropAtoB && DropAtoB(pkt))
				{
					if (id == kIPIDData) ++DataDroppedAtoB;
					continue;
				}
				QueueAtoB.push_back({tNow + DelayAtoBMs, std::move(pkt)});
			}

			// Drain B -> A
			for (;;)
			{
				sockaddr_in src = {};
				socklen_t srcLen = sizeof(src);
				int n = ::recvfrom(SockB, buf, sizeof(buf), 0, reinterpret_cast<sockaddr *>(&src), &srcLen);
				if (n <= 0) break;
				PeerBAddr = src;
				HasPeerB = true;
				std::vector<uint8_t> pkt(buf, buf + n);
				uint8_t id = pkt[0] & 0x7F;
				if (id == kIPIDCheck) ++CheckSeenBtoA;
				if (DropBtoA && DropBtoA(pkt))
				{
					if (id == kIPIDCheck) ++CheckDroppedBtoA;
					continue;
				}
				QueueBtoA.push_back({tNow + DelayBtoAMs, std::move(pkt)});
			}

			// Deliver due packets
			tNow = C4TimeMilliseconds::Now();
			while (!QueueAtoB.empty() && QueueAtoB.front().Due <= tNow)
			{
				if (HasPeerB)
					::sendto(SockB, reinterpret_cast<const char *>(QueueAtoB.front().Data.data()),
					         static_cast<int>(QueueAtoB.front().Data.size()), 0,
					         reinterpret_cast<const sockaddr *>(&PeerBAddr), sizeof(PeerBAddr));
				QueueAtoB.pop_front();
			}
			while (!QueueBtoA.empty() && QueueBtoA.front().Due <= tNow)
			{
				if (HasPeerA)
					::sendto(SockA, reinterpret_cast<const char *>(QueueBtoA.front().Data.data()),
					         static_cast<int>(QueueBtoA.front().Data.size()), 0,
					         reinterpret_cast<const sockaddr *>(&PeerAAddr), sizeof(PeerAAddr));
				QueueBtoA.pop_front();
			}
		}
	};

	bool InitUDPOnFreePort(C4NetIOUDP &NetIO, uint16_t &outPort)
	{
		for (int i = 0; i < 40; ++i)
		{
			uint16_t iTry = 25000 + rand() % 15000;
			if (NetIO.Init(iTry))
			{
				outPort = iTry;
				return true;
			}
		}
		return false;
	}

	bool RunUntil(LossyUDPProxy &Proxy, C4NetIOUDP &A, C4NetIOUDP &B, const std::function<bool()> &Done, int iMaxMs)
	{
		C4TimeMilliseconds tEnd = C4TimeMilliseconds::Now() + iMaxMs;
		while (!Done() && C4TimeMilliseconds::Now() < tEnd)
		{
			Proxy.Pump();
			A.Execute(2);
			Proxy.Pump();
			B.Execute(2);
		}
		Proxy.Pump();
		return Done();
	}
}

// Dropping the *last* (tail) UDP packet in a lockstep stream previously stalled
// for up to 1000ms before DoCheck() fired. Adaptive sender tail-loss probing
// should recover it within a small fraction of a second.
TEST_F(C4NetIOTest, UDPTailLossRecoveryLowLatency)
{
	C4NetIOUDP A, B;
	UDPEvents EventsA, EventsB;
	A.SetCallback(&EventsA);
	B.SetCallback(&EventsB);
	uint16_t PortA = 0, PortB = 0;
	ASSERT_TRUE(InitUDPOnFreePort(A, PortA));
	ASSERT_TRUE(InitUDPOnFreePort(B, PortB));

	LossyUDPProxy Proxy;
	ASSERT_TRUE(Proxy.Init(PortB));
	C4NetIO::addr_t AddrToB = Proxy.GetProxyAddrForA();
	ASSERT_TRUE(A.Connect(AddrToB));
	ASSERT_TRUE(RunUntil(Proxy, A, B, [&] { return !EventsA.Connected.empty() && !EventsB.Connected.empty(); }, 1000));

	// Warm up RTT estimator with two normal packets
	for (int i = 0; i < 2; ++i)
	{
		std::string msg = "warmup-" + std::to_string(i);
		ASSERT_TRUE(A.Send(C4NetIOPacket(msg.data(), msg.size(), false, AddrToB)));
	}
	ASSERT_TRUE(RunUntil(Proxy, A, B, [&] { return EventsB.Packets.size() >= 2; }, 500));
	// Allow immediate ACK to reach A
	RunUntil(Proxy, A, B, [&] { return Proxy.CheckSeenBtoA > 0; }, 200);

	// Drop the single tail Data packet (no subsequent packet will be sent!)
	bool fDropNextData = true;
	Proxy.DropAtoB = [&](const std::vector<uint8_t> &pkt)
	{
		if (fDropNextData && (pkt[0] & 0x7F) == 4)
		{
			fDropNextData = false;
			return true;
		}
		return false;
	};

	const std::string TailPayload = "lockstep-tail-tick";
	C4TimeMilliseconds tStart = C4TimeMilliseconds::Now();
	ASSERT_TRUE(A.Send(C4NetIOPacket(TailPayload.data(), TailPayload.size(), false, AddrToB)));
	ASSERT_TRUE(RunUntil(Proxy, A, B, [&] { return EventsB.Packets.size() >= 3; }, 1000));
	int32_t iRecoveryMs = C4TimeMilliseconds::Now() - tStart;

	EXPECT_EQ(Proxy.DataDroppedAtoB, 1);
	EXPECT_EQ(EventsB.Packets[2].second, TailPayload);
	EXPECT_LT(iRecoveryMs, 250) << "Tail-loss recovery took " << iRecoveryMs << " ms (expected < 250 ms)";

	int iLoss = 0;
	ASSERT_TRUE(A.GetConnStatistic(AddrToB, nullptr, nullptr, &iLoss));
	EXPECT_GT(iLoss, 0);

	A.Close();
	B.Close();
}

// Under realistic internet RTT (60ms = 30ms each way), verify:
// 1. RTT estimator converges near 60ms without spurious retransmits on a lossless stream.
// 2. Dropping a tail packet recovers rapidly via RTT-adaptive probing (< 350ms vs >1050ms).
TEST_F(C4NetIOTest, UDPTailLossRecoveryWithInternetRTT)
{
	C4NetIOUDP A, B;
	UDPEvents EventsA, EventsB;
	A.SetCallback(&EventsA);
	B.SetCallback(&EventsB);
	uint16_t PortA = 0, PortB = 0;
	ASSERT_TRUE(InitUDPOnFreePort(A, PortA));
	ASSERT_TRUE(InitUDPOnFreePort(B, PortB));

	LossyUDPProxy Proxy;
	ASSERT_TRUE(Proxy.Init(PortB));
	Proxy.DelayAtoBMs = 30;
	Proxy.DelayBtoAMs = 30; // 60ms RTT

	C4NetIO::addr_t AddrToB = Proxy.GetProxyAddrForA();
	ASSERT_TRUE(A.Connect(AddrToB));
	ASSERT_TRUE(RunUntil(Proxy, A, B, [&] { return !EventsA.Connected.empty() && !EventsB.Connected.empty(); }, 1000));

	// Send 5 lossless control ticks spaced at ~26ms (38 Hz)
	for (int i = 0; i < 5; ++i)
	{
		std::string msg = "tick-" + std::to_string(i);
		ASSERT_TRUE(A.Send(C4NetIOPacket(msg.data(), msg.size(), false, AddrToB)));
		C4TimeMilliseconds tWait = C4TimeMilliseconds::Now() + 26;
		RunUntil(Proxy, A, B, [&] { return C4TimeMilliseconds::Now() >= tWait; }, 50);
	}
	ASSERT_TRUE(RunUntil(Proxy, A, B, [&] { return EventsB.Packets.size() >= 5; }, 500));
	// Let final ACK arrive so RTT updates and OPackets clears
	C4TimeMilliseconds tAckWait = C4TimeMilliseconds::Now() + 100;
	RunUntil(Proxy, A, B, [&] { return C4TimeMilliseconds::Now() >= tAckWait; }, 120);

	int iMeasuredRTT = 0;
	ASSERT_TRUE(A.GetConnRTT(AddrToB, &iMeasuredRTT));
	EXPECT_GE(iMeasuredRTT, 35);
	EXPECT_LE(iMeasuredRTT, 150);
	// No spurious retransmits during lossless 38Hz stream
	EXPECT_EQ(Proxy.DataSeenAtoB, 5);

	// Now drop the tail control packet
	bool fDropNextData = true;
	Proxy.DropAtoB = [&](const std::vector<uint8_t> &pkt)
	{
		if (fDropNextData && (pkt[0] & 0x7F) == 4)
		{
			fDropNextData = false;
			return true;
		}
		return false;
	};

	const std::string TailPayload = "internet-tail-tick";
	C4TimeMilliseconds tStart = C4TimeMilliseconds::Now();
	ASSERT_TRUE(A.Send(C4NetIOPacket(TailPayload.data(), TailPayload.size(), false, AddrToB)));
	ASSERT_TRUE(RunUntil(Proxy, A, B, [&] { return EventsB.Packets.size() >= 6; }, 1000));
	int32_t iRecoveryMs = C4TimeMilliseconds::Now() - tStart;

	EXPECT_EQ(EventsB.Packets[5].second, TailPayload);
	EXPECT_LT(iRecoveryMs, 350) << "60ms-RTT tail-loss recovery took " << iRecoveryMs << " ms (expected < 350 ms)";

	A.Close();
	B.Close();
}

// If both a data packet AND the receiver's first NACK are lost, adaptive
// re-check interval (instead of fixed 1000ms iReCheckInterval) must recover quickly.
TEST_F(C4NetIOTest, UDPDoubleLossAndNackRecovery)
{
	C4NetIOUDP A, B;
	UDPEvents EventsA, EventsB;
	A.SetCallback(&EventsA);
	B.SetCallback(&EventsB);
	uint16_t PortA = 0, PortB = 0;
	ASSERT_TRUE(InitUDPOnFreePort(A, PortA));
	ASSERT_TRUE(InitUDPOnFreePort(B, PortB));

	LossyUDPProxy Proxy;
	ASSERT_TRUE(Proxy.Init(PortB));
	Proxy.DelayAtoBMs = 10;
	Proxy.DelayBtoAMs = 10; // 20ms RTT

	C4NetIO::addr_t AddrToB = Proxy.GetProxyAddrForA();
	ASSERT_TRUE(A.Connect(AddrToB));
	ASSERT_TRUE(RunUntil(Proxy, A, B, [&] { return !EventsA.Connected.empty() && !EventsB.Connected.empty(); }, 1000));

	// Warm up RTT
	const char szWarm[] = "warm";
	ASSERT_TRUE(A.Send(C4NetIOPacket(szWarm, sizeof(szWarm), false, AddrToB)));
	ASSERT_TRUE(RunUntil(Proxy, A, B, [&] { return EventsB.Packets.size() >= 1; }, 500));
	C4TimeMilliseconds tAck = C4TimeMilliseconds::Now() + 60;
	RunUntil(Proxy, A, B, [&] { return C4TimeMilliseconds::Now() >= tAck; }, 80);

	// Drop first data packet ("pkt-A") AND drop the first Check/NACK from B -> A
	bool fDropDataOnce = true;
	bool fDropCheckOnce = true;
	Proxy.DropAtoB = [&](const std::vector<uint8_t> &pkt)
	{
		if (fDropDataOnce && (pkt[0] & 0x7F) == 4)
		{
			fDropDataOnce = false;
			return true;
		}
		return false;
	};
	Proxy.DropBtoA = [&](const std::vector<uint8_t> &pkt)
	{
		if (fDropCheckOnce && (pkt[0] & 0x7F) == 5)
		{
			fDropCheckOnce = false;
			return true;
		}
		return false;
	};

	C4TimeMilliseconds tStart = C4TimeMilliseconds::Now();
	const std::string PktA = "pkt-A", PktB = "pkt-B";
	ASSERT_TRUE(A.Send(C4NetIOPacket(PktA.data(), PktA.size(), false, AddrToB)));
	ASSERT_TRUE(A.Send(C4NetIOPacket(PktB.data(), PktB.size(), false, AddrToB)));
	ASSERT_TRUE(RunUntil(Proxy, A, B, [&] { return EventsB.Packets.size() >= 3; }, 1000));
	int32_t iRecoveryMs = C4TimeMilliseconds::Now() - tStart;

	EXPECT_EQ(Proxy.DataDroppedAtoB, 1);
	EXPECT_EQ(Proxy.CheckDroppedBtoA, 1);
	EXPECT_EQ(EventsB.Packets[1].second, PktA);
	EXPECT_EQ(EventsB.Packets[2].second, PktB);
	EXPECT_LT(iRecoveryMs, 450) << "Double-loss recovery took " << iRecoveryMs << " ms (expected < 450 ms)";

	A.Close();
	B.Close();
}

// Simulate lockstep ping-pong (each tick waits for the peer's previous tick before
// sending the next, so every dropped packet is a tail-loss stall) under 15% loss + 40ms RTT.
TEST_F(C4NetIOTest, UDPLockstepPingPongUnderPacketLoss)
{
	C4NetIOUDP A, B;
	UDPEvents EventsA, EventsB;
	A.SetCallback(&EventsA);
	B.SetCallback(&EventsB);
	uint16_t PortA = 0, PortB = 0;
	ASSERT_TRUE(InitUDPOnFreePort(A, PortA));
	ASSERT_TRUE(InitUDPOnFreePort(B, PortB));

	LossyUDPProxy Proxy;
	ASSERT_TRUE(Proxy.Init(PortB));
	Proxy.DelayAtoBMs = 20;
	Proxy.DelayBtoAMs = 20; // 40ms RTT

	C4NetIO::addr_t AddrToB = Proxy.GetProxyAddrForA();
	ASSERT_TRUE(A.Connect(AddrToB));
	ASSERT_TRUE(RunUntil(Proxy, A, B, [&] { return !EventsA.Connected.empty() && !EventsB.Connected.empty(); }, 1000));
	C4NetIO::addr_t AddrToA = EventsB.Connected.front();

	// Deterministic 15% packet loss on both directions (after handshake)
	std::mt19937 RngA(1337), RngB(7331);
	Proxy.DropAtoB = [&](const std::vector<uint8_t> &pkt)
	{
		uint8_t id = pkt[0] & 0x7F;
		return (id == 4 || id == 5) && (RngA() % 100 < 15);
	};
	Proxy.DropBtoA = [&](const std::vector<uint8_t> &pkt)
	{
		uint8_t id = pkt[0] & 0x7F;
		return (id == 4 || id == 5) && (RngB() % 100 < 15);
	};

	const int kTicks = 25;
	int32_t iMaxTickMs = 0;
	for (int tick = 0; tick < kTicks; ++tick)
	{
		std::string payloadA = "A:" + std::to_string(tick);
		std::string payloadB = "B:" + std::to_string(tick);
		C4TimeMilliseconds tTickStart = C4TimeMilliseconds::Now();
		ASSERT_TRUE(A.Send(C4NetIOPacket(payloadA.data(), payloadA.size(), false, AddrToB)));
		ASSERT_TRUE(B.Send(C4NetIOPacket(payloadB.data(), payloadB.size(), false, AddrToA)));
		ASSERT_TRUE(RunUntil(Proxy, A, B, [&]
		{
			return static_cast<int>(EventsA.Packets.size()) > tick &&
			       static_cast<int>(EventsB.Packets.size()) > tick;
		}, 2000)) << "Stalled on tick " << tick;
		int32_t iTickMs = C4TimeMilliseconds::Now() - tTickStart;
		iMaxTickMs = std::max(iMaxTickMs, iTickMs);
		EXPECT_EQ(EventsB.Packets[tick].second, payloadA);
		EXPECT_EQ(EventsA.Packets[tick].second, payloadB);
	}

	// Verify packets were actually dropped and recovered without multi-second stalls
	EXPECT_GT(Proxy.DataDroppedAtoB, 0);
	EXPECT_LT(iMaxTickMs, 750) << "Max lockstep tick stall was " << iMaxTickMs << " ms";
	EXPECT_TRUE(EventsA.Disconnected.empty());
	EXPECT_TRUE(EventsB.Disconnected.empty());

	A.Close();
	B.Close();
}

// Fragmented packet (> 512 bytes) with both a middle fragment and the final tail
// fragment dropped must selectively recover and reassemble intact.
TEST_F(C4NetIOTest, UDPFragmentedPacketLossRecovery)
{
	C4NetIOUDP A, B;
	UDPEvents EventsA, EventsB;
	A.SetCallback(&EventsA);
	B.SetCallback(&EventsB);
	uint16_t PortA = 0, PortB = 0;
	ASSERT_TRUE(InitUDPOnFreePort(A, PortA));
	ASSERT_TRUE(InitUDPOnFreePort(B, PortB));

	LossyUDPProxy Proxy;
	ASSERT_TRUE(Proxy.Init(PortB));
	Proxy.DelayAtoBMs = 10;
	Proxy.DelayBtoAMs = 10;

	C4NetIO::addr_t AddrToB = Proxy.GetProxyAddrForA();
	ASSERT_TRUE(A.Connect(AddrToB));
	ASSERT_TRUE(RunUntil(Proxy, A, B, [&] { return !EventsA.Connected.empty() && !EventsB.Connected.empty(); }, 1000));

	// Drop fragment #2 and fragment #4 (tail fragment) on their first transmission
	int iDataCount = 0;
	Proxy.DropAtoB = [&](const std::vector<uint8_t> &pkt)
	{
		if ((pkt[0] & 0x7F) == 4)
		{
			++iDataCount;
			if (iDataCount == 2 || iDataCount == 4)
				return true;
		}
		return false;
	};

	std::string LargePayload(1800, '\0');
	for (size_t i = 0; i < LargePayload.size(); ++i)
		LargePayload[i] = static_cast<char>('A' + (i % 26));

	C4TimeMilliseconds tStart = C4TimeMilliseconds::Now();
	ASSERT_TRUE(A.Send(C4NetIOPacket(LargePayload.data(), LargePayload.size(), false, AddrToB)));
	ASSERT_TRUE(RunUntil(Proxy, A, B, [&] { return EventsB.Packets.size() >= 1; }, 1000));
	int32_t iRecoveryMs = C4TimeMilliseconds::Now() - tStart;

	EXPECT_EQ(Proxy.DataDroppedAtoB, 2);
	EXPECT_EQ(EventsB.Packets[0].second, LargePayload);
	EXPECT_LT(iRecoveryMs, 500) << "Fragmented recovery took " << iRecoveryMs << " ms";

	A.Close();
	B.Close();
}

namespace
{
	// Two C4NetIOUDP that talk through a proxy, for tests that deliver packets
	// late, twice or not at all. Apart from the handshake, nothing here depends
	// on how fast things happen: the limits are only there to end a failed test.
	struct ProxiedUDPPair
	{
		typedef std::vector<uint8_t> Pkt;
		enum { ID_Conn = 2, ID_Data = 4, ID_Check = 5, ID_Close = 6 };
		static constexpr int kLimit = 20000; // (ms)

		UDPEvents EventsA, EventsB; // (used by A and B until they are gone)
		C4NetIOUDP A, B;
		LossyUDPProxy Proxy;
		C4NetIO::addr_t AddrToB; // as seen by A
		int iSentAtoB = 0, iSentBtoA = 0;

		static int GetID(const Pkt &pkt) { return pkt[0] & 0x7f; }
		// field of the packet header, see the structures in C4NetIO.cpp
		static uint32_t GetField(const Pkt &pkt, size_t iIndex)
		{
			uint32_t iValue = 0;
			if (pkt.size() >= 1 + (iIndex + 1) * 4) std::memcpy(&iValue, &pkt[1 + iIndex * 4], 4);
			return iValue;
		}
		static uint32_t GetNr(const Pkt &pkt) { return GetField(pkt, 0); }
		static uint32_t GetAskCount(const Pkt &pkt) { return GetField(pkt, 1); }
		static uint32_t GetAckNr(const Pkt &pkt) { return GetField(pkt, 3); }

		bool Init()
		{
			uint16_t PortA = 0, PortB = 0;
			A.SetCallback(&EventsA);
			B.SetCallback(&EventsB);
			if (!InitUDPOnFreePort(A, PortA) || !InitUDPOnFreePort(B, PortB) || !Proxy.Init(PortB)) return false;
			AddrToB = Proxy.GetProxyAddrForA();
			return true;
		}
		bool Run(const std::function<bool()> &Done, int iLimit = kLimit) { return RunUntil(Proxy, A, B, Done, iLimit); }
		bool Connect()
		{
			return A.Connect(AddrToB) && Run([&] { return !EventsA.Connected.empty() && !EventsB.Connected.empty(); });
		}
		// numbered messages, some of them big enough to be sent in fragments
		static std::string Message(int i) { return std::to_string(i) + std::string(i % 10 == 9 ? 1500 : 0, '.'); }
		bool SendAtoB() { std::string Msg = Message(iSentAtoB++); return A.Send(C4NetIOPacket(Msg.data(), Msg.size(), false, AddrToB)); }
		bool SendBtoA() { std::string Msg = Message(iSentBtoA++); return B.Send(C4NetIOPacket(Msg.data(), Msg.size(), false, EventsB.Connected.back())); }
		bool Received() const { return (int)EventsB.Packets.size() >= iSentAtoB && (int)EventsA.Packets.size() >= iSentBtoA; }
		// everything arrived once and in order, over the first connection?
		void ExpectHealthy() const
		{
			EXPECT_TRUE(EventsA.Disconnected.empty());
			EXPECT_TRUE(EventsB.Disconnected.empty());
			ASSERT_EQ((int)EventsB.Packets.size(), iSentAtoB);
			ASSERT_EQ((int)EventsA.Packets.size(), iSentBtoA);
			for (int i = 0; i < iSentAtoB; ++i) EXPECT_EQ(EventsB.Packets[i].second, Message(i));
			for (int i = 0; i < iSentBtoA; ++i) EXPECT_EQ(EventsA.Packets[i].second, Message(i));
		}
	};
}

// The receiver asks for a missing packet, gets it and acknowledges it, and the
// acknowledgment overtakes the request. The sender does not have the packet
// any more, but nothing is wrong.
TEST_F(C4NetIOTest, UDPRequestOvertakenByAck)
{
	typedef ProxiedUDPPair P;
	P Net;
	ASSERT_TRUE(Net.Init());
	ASSERT_TRUE(Net.Connect());

	// the second packet gets lost the first time, the first request for it is held back
	bool fLost = false;
	P::Pkt HeldBack;
	uint32_t iAcked = 0;
	Net.Proxy.DropAtoB = [&](const P::Pkt &pkt)
	{
		if (fLost || P::GetID(pkt) != P::ID_Data || P::GetNr(pkt) != 1) return false;
		return fLost = true;
	};
	Net.Proxy.DropBtoA = [&](const P::Pkt &pkt)
	{
		if (P::GetID(pkt) != P::ID_Check) return false;
		if (HeldBack.empty() && P::GetAskCount(pkt)) { HeldBack = pkt; return true; }
		iAcked = std::max(iAcked, P::GetAckNr(pkt));
		return false;
	};
	for (int i = 0; i < 3; ++i) ASSERT_TRUE(Net.SendAtoB());
	ASSERT_TRUE(Net.Run([&] { return Net.Received() && !HeldBack.empty() && iAcked >= 3; }));

	// now the request arrives, twice
	Net.Proxy.InjectBtoA(HeldBack);
	Net.Proxy.InjectBtoA(HeldBack);
	ASSERT_TRUE(Net.SendBtoA());
	ASSERT_TRUE(Net.Run([&] { return Net.Received(); }));
	ASSERT_TRUE(Net.SendAtoB());
	EXPECT_TRUE(Net.Run([&] { return Net.Received() || !Net.EventsA.Disconnected.empty(); }));
	Net.ExpectHealthy();
}

// Packets get lost, duplicated and delivered in any order, then all of them
// arrive once more. Every message has to be delivered once and in order.
TEST_F(C4NetIOTest, UDPReorderedDuplicatedAndLostPackets)
{
	typedef ProxiedUDPPair P;
	P Net;
	ASSERT_TRUE(Net.Init());
	ASSERT_TRUE(Net.Connect());

	std::mt19937 Rng(42);
	std::vector<P::Pkt> Late[2], All[2];
	auto Disturb = [&](int iDir, const P::Pkt &pkt)
	{
		All[iDir].push_back(pkt);
		unsigned int iWhat = Rng() % 20;
		if (iWhat < 1) return true; // lost
		if (iWhat < 10) Late[iDir].push_back(pkt); // late, or late a second time
		return iWhat < 8;
	};
	auto DeliverLate = [&](std::vector<P::Pkt> &From, int iDir)
	{
		size_t i = Rng() % From.size();
		iDir ? Net.Proxy.InjectBtoA(From[i]) : Net.Proxy.InjectAtoB(From[i]);
		From.erase(From.begin() + i);
	};
	Net.Proxy.DropAtoB = [&](const P::Pkt &pkt) { return Disturb(0, pkt); };
	Net.Proxy.DropBtoA = [&](const P::Pkt &pkt) { return Disturb(1, pkt); };
	const int iMessages = 200;
	bool fOK = Net.Run([&]
	{
		if (Net.iSentAtoB < iMessages) { Net.SendAtoB(); Net.SendBtoA(); }
		for (int iDir : { 0, 1 })
			if (!Late[iDir].empty() && Rng() % 2)
				DeliverLate(Late[iDir], iDir);
		return !Net.EventsA.Disconnected.empty() || !Net.EventsB.Disconnected.empty() ||
		       (Net.iSentAtoB >= iMessages && Net.Received());
	}, 60000);
	EXPECT_TRUE(fOK);
	Net.ExpectHealthy();
	if (HasFailure()) return;

	// all of it again
	Net.Proxy.DropAtoB = Net.Proxy.DropBtoA = nullptr;
	EXPECT_TRUE(Net.Run([&]
	{
		for (int iDir : { 0, 1 })
			for (int i = 0; i < 20 && !All[iDir].empty(); ++i)
				DeliverLate(All[iDir], iDir);
		return All[0].empty() && All[1].empty();
	}));
	Net.SendAtoB(); Net.SendBtoA();
	EXPECT_TRUE(Net.Run([&] { return Net.Received() || !Net.EventsA.Disconnected.empty() || !Net.EventsB.Disconnected.empty(); }));
	Net.ExpectHealthy();
}

// The packets that open the connection arrive a second time, after the first
// messages. That does not mean that the peer has started over.
TEST_F(C4NetIOTest, UDPLateDuplicatedConn)
{
	typedef ProxiedUDPPair P;
	// A late Conn is only expected shortly after the connection was opened.
	// Should this machine be too busy for that, try again.
	for (int iTry = 0; iTry < 10; ++iTry)
	{
		P Net;
		ASSERT_TRUE(Net.Init());
		C4TimeMilliseconds tStart = C4TimeMilliseconds::Now();
		P::Pkt ConnA, ConnB;
		Net.Proxy.DropAtoB = [&](const P::Pkt &pkt) { if (P::GetID(pkt) == P::ID_Conn) ConnA = pkt; return false; };
		Net.Proxy.DropBtoA = [&](const P::Pkt &pkt) { if (P::GetID(pkt) == P::ID_Conn) ConnB = pkt; return false; };
		ASSERT_TRUE(Net.Connect());
		ASSERT_TRUE(Net.SendAtoB());
		ASSERT_TRUE(Net.SendBtoA());
		ASSERT_TRUE(Net.Run([&] { return Net.Received(); }));
		ASSERT_FALSE(ConnA.empty());
		ASSERT_FALSE(ConnB.empty());
		Net.Proxy.InjectAtoB(ConnA);
		Net.Proxy.InjectBtoA(ConnB);
		ASSERT_TRUE(Net.SendAtoB());
		ASSERT_TRUE(Net.SendBtoA());
		ASSERT_TRUE(Net.Run([&] { return Net.Received() || !Net.EventsA.Disconnected.empty() || !Net.EventsB.Disconnected.empty(); }));
		if (C4TimeMilliseconds::Now() - tStart >= 900) continue;
		Net.ExpectHealthy();
		return;
	}
	GTEST_SKIP() << "machine too busy";
}

// A peer that is gone without a word and starts over from the same address gets
// a new connection, even right after the old one was opened.
TEST_F(C4NetIOTest, UDPPeerStartsOver)
{
	typedef ProxiedUDPPair P;
	P Net;
	ASSERT_TRUE(Net.Init());
	ASSERT_TRUE(Net.Connect());
	for (int i = 0; i < 3; ++i) { ASSERT_TRUE(Net.SendAtoB()); ASSERT_TRUE(Net.SendBtoA()); }
	ASSERT_TRUE(Net.Run([&] { return Net.Received(); }));

	Net.Proxy.DropAtoB = [](const P::Pkt &pkt) { return true; };
	Net.A.Close();
	Net.Proxy.Pump();
	Net.Proxy.DropAtoB = nullptr;
	EXPECT_TRUE(Net.EventsB.Disconnected.empty());

	UDPEvents EventsA2;
	C4NetIOUDP A2;
	uint16_t Port = 0;
	A2.SetCallback(&EventsA2);
	ASSERT_TRUE(InitUDPOnFreePort(A2, Port));
	ASSERT_TRUE(A2.Connect(Net.AddrToB));
	ASSERT_TRUE(RunUntil(Net.Proxy, A2, Net.B, [&] { return !EventsA2.Connected.empty() && Net.EventsB.Connected.size() == 2; }, P::kLimit));
	EXPECT_EQ(Net.EventsB.Disconnected.size(), 1u);
	ASSERT_TRUE(A2.Send(C4NetIOPacket("again", 5, false, Net.AddrToB)));
	ASSERT_TRUE(Net.B.Send(C4NetIOPacket("hello", 5, false, Net.EventsB.Connected.back())));
	EXPECT_TRUE(RunUntil(Net.Proxy, A2, Net.B, [&] { return !EventsA2.Packets.empty() && Net.EventsB.Packets.size() == 4; }, P::kLimit));
	EXPECT_EQ(Net.EventsB.Packets.back().second, "again");
	EXPECT_TRUE(EventsA2.Disconnected.empty());
}

// A peer that missed more than we keep can never catch up. That connection has
// to be closed.
TEST_F(C4NetIOTest, UDPStarvation)
{
	typedef ProxiedUDPPair P;
	P Net;
	ASSERT_TRUE(Net.Init());
	ASSERT_TRUE(Net.Connect());
	Net.Proxy.DropAtoB = [](const P::Pkt &pkt) { return P::GetID(pkt) == P::ID_Data; };
	for (int i = 0; i < 10100; ++i) // (iMaxOPacketBacklog = 10000)
	{
		ASSERT_TRUE(Net.A.Send(C4NetIOPacket("x", 1, false, Net.AddrToB)));
		if (i % 100 == 0) Net.Proxy.Pump();
	}
	Net.Proxy.Pump();
	Net.Proxy.DropAtoB = nullptr;
	ASSERT_TRUE(Net.A.Send(C4NetIOPacket("x", 1, false, Net.AddrToB)));
	EXPECT_TRUE(Net.Run([&] { return !Net.EventsA.Disconnected.empty() && !Net.EventsB.Disconnected.empty(); }));
	EXPECT_TRUE(Net.EventsB.Packets.empty());
}

// Verify that when C4NetIOUDP runs inside StdSchedulerThread (sleeping idle on
// its 1000ms check interval), a Send() from another thread unblocks the scheduler
// so adaptive tail-loss probing fires promptly instead of waiting 1000ms.
TEST_F(C4NetIOTest, UDPSchedulerThreadTailLossWakeup)
{
	struct ThreadEvents : public C4NetIO::CBClass
	{
		std::mutex Lock;
		int Connected = 0;
		std::vector<std::string> Packets;
		bool OnConn(const C4NetIO::addr_t &, const C4NetIO::addr_t &, const C4NetIO::addr_t *, C4NetIO *) override
		{
			std::lock_guard<std::mutex> Guard(Lock);
			++Connected;
			return true;
		}
		void OnPacket(const C4NetIOPacket &rPacket, C4NetIO *) override
		{
			std::lock_guard<std::mutex> Guard(Lock);
			Packets.emplace_back(getBufPtr<char>(rPacket), rPacket.getSize());
		}
	};

	C4NetIOUDP A, B;
	ThreadEvents EventsA, EventsB;
	A.SetCallback(&EventsA);
	B.SetCallback(&EventsB);
	uint16_t PortA = 0, PortB = 0;
	ASSERT_TRUE(InitUDPOnFreePort(A, PortA));
	ASSERT_TRUE(InitUDPOnFreePort(B, PortB));

	LossyUDPProxy Proxy;
	ASSERT_TRUE(Proxy.Init(PortB));
	C4NetIO::addr_t AddrToB = Proxy.GetProxyAddrForA();

	StdSchedulerThread ThreadA;
	ThreadA.Add(&A);
	ASSERT_TRUE(ThreadA.Start());

	std::atomic<bool> fStopProxy(false);
	std::mutex ProxyLock;
	std::thread ProxyThread([&]
	{
		while (!fStopProxy)
		{
			{
				std::lock_guard<std::mutex> Guard(ProxyLock);
				Proxy.Pump();
			}
			B.Execute(2);
		}
	});

	ASSERT_TRUE(A.Connect(AddrToB));
	auto WaitCond = [](const std::function<bool()> &Pred, int iMaxMs)
	{
		C4TimeMilliseconds tEnd = C4TimeMilliseconds::Now() + iMaxMs;
		while (!Pred() && C4TimeMilliseconds::Now() < tEnd)
			std::this_thread::sleep_for(std::chrono::milliseconds(2));
		return Pred();
	};
	ASSERT_TRUE(WaitCond([&]
	{
		std::lock_guard<std::mutex> G1(EventsA.Lock), G2(EventsB.Lock);
		return EventsA.Connected > 0 && EventsB.Connected > 0;
	}, 1000));

	// Let A go completely idle (sleeping on its 1000ms tNextCheck)
	std::this_thread::sleep_for(std::chrono::milliseconds(100));

	// Configure proxy to drop the next Data packet from A -> B
	bool fDropOnce = true;
	{
		std::lock_guard<std::mutex> Guard(ProxyLock);
		Proxy.DropAtoB = [&](const std::vector<uint8_t> &pkt)
		{
			if (fDropOnce && (pkt[0] & 0x7F) == 4)
			{
				fDropOnce = false;
				return true;
			}
			return false;
		};
	}

	// Send from main thread while ThreadA is sleeping in WaitForMultipleObjects/poll
	const std::string Msg = "wakeup-tail-packet";
	C4TimeMilliseconds tStart = C4TimeMilliseconds::Now();
	ASSERT_TRUE(A.Send(C4NetIOPacket(Msg.data(), Msg.size(), false, AddrToB)));
	ASSERT_TRUE(WaitCond([&]
	{
		std::lock_guard<std::mutex> Guard(EventsB.Lock);
		return !EventsB.Packets.empty();
	}, 1000));
	int32_t iRecoveryMs = C4TimeMilliseconds::Now() - tStart;

	fStopProxy = true;
	ProxyThread.join();
	ThreadA.Stop();
	ThreadA.Remove(&A);

	EXPECT_EQ(EventsB.Packets[0], Msg);
	EXPECT_LT(iRecoveryMs, 350) << "Idle scheduler-thread tail-loss recovery took " << iRecoveryMs << " ms (expected < 350 ms)";

	A.Close();
	B.Close();
}
