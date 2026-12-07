/* OpenClonk, distributed under the ISC license. See COPYING. */
#include "C4Include.h"
#include "network/C4NetIOWeb.h"
#include <emscripten.h>

namespace
{
constexpr uint8_t Outgoing[] = {17, 24, 31};
constexpr uint8_t Incoming[] = {4, 7, 9, 11};
int state = 0;
std::unique_ptr<C4NetIOWeb> transport;

class Callback final : public C4NetIO::CBClass
{
public:
	bool OnConn(const C4NetIO::addr_t &peer, const C4NetIO::addr_t &connect,
	            const C4NetIO::addr_t *, C4NetIO *io) override
	{
		if (state != 1 || peer != connect || peer != transport->Peer() ||
		    !io->Send(C4NetIOPacket(Outgoing, sizeof(Outgoing), false, peer)))
		{
			state = -2;
			return false;
		}
		state = 2;
		return true;
	}

	void OnPacket(const C4NetIOPacket &packet, C4NetIO *io) override
	{
		if (state != 2 || packet.getAddr() != transport->Peer() ||
		    packet.getSize() != sizeof(Incoming) ||
		    std::memcmp(packet.getData(), Incoming, sizeof(Incoming)) != 0)
		{
			state = -3;
			io->Close(packet.getAddr());
			return;
		}
		state = 3;
		io->Close(packet.getAddr());
	}

	void OnDisconn(const C4NetIO::addr_t &peer, C4NetIO *, const char *) override
	{
		state = state == 3 && peer == transport->Peer() ? 4 : (state < 0 ? state : -4);
	}
} callback;
}

extern "C" EMSCRIPTEN_KEEPALIVE int StartBrowserTransport(int port, const char *grant)
{
	if (state != 0 || port < 1 || port > 65535) return -1;
	transport = std::make_unique<C4NetIOWeb>(C4NetIOWebRoom{
		static_cast<uint16_t>(port), "browser-test", grant
	});
	transport->SetCallback(&callback);
	state = transport->Init() && transport->Connect(transport->Peer()) ? 1 : -1;
	return state;
}

extern "C" EMSCRIPTEN_KEEPALIVE int PumpBrowserTransport()
{
	if (transport && state > 0 && state < 4)
	{
		transport->Execute(0, nullptr);
	}
	return state;
}
