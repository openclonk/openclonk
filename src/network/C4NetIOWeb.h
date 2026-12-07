/* OpenClonk, distributed under the ISC license. See COPYING. */
#ifndef INC_C4NetIOWeb
#define INC_C4NetIOWeb

#if defined(OC_PLATFORM_WEB) && defined(OC_WEB_PRIVATE_ROOMS)
#include "network/C4NetIO.h"
#include "network/C4NetIOWebStream.h"

#include <emscripten/websocket.h>
#include <string>

// Set once from trusted HTTPS room metadata. The transport constructs the WSS URL itself.
struct C4NetIOWebRoom
{
	uint16_t Port = 0;
	std::string Id;
	std::string Grant;
};

class C4NetIOWeb final : public C4NetIO
{
public:
	explicit C4NetIOWeb(C4NetIOWebRoom room);
	~C4NetIOWeb() override;
	bool Init(uint16_t port = addr_t::IPPORT_NONE) override;
	bool Close() override;
	bool Execute(int, pollfd *) override;
	bool Connect(const addr_t &addr) override;
	bool Close(const addr_t &addr) override;
	bool Send(const C4NetIOPacket &packet) override;
	bool SetBroadcast(const addr_t &, bool) override { return false; }
	bool Broadcast(const C4NetIOPacket &) override { return false; }
	bool GetStatistic(int *broadcastRate) override;
	bool GetConnStatistic(const addr_t &addr, int *input, int *output, int *loss) override;
	void ClearStatistic() override;
	void SetCallback(CBClass *callback) override { this->callback = callback; }

	const addr_t &Peer() const { return peer; }
	bool IsClosed() const { return state == State::Closed; }

private:
	enum class State { New, Connecting, Open, Closed };
	State state = State::New;
	C4NetIOWebRoom room;
	addr_t peer;
	CBClass *callback = nullptr;
	EMSCRIPTEN_WEBSOCKET_T socket = 0;
	C4TimeMilliseconds connectDeadline{0};
	C4NetIOWebStream::Inbox inbox;
	C4NetIOWebStream::FrameReader reader;
	std::vector<uint8_t> incoming;
	std::size_t incomingOffset = 0;
	std::deque<std::vector<uint8_t>> outgoing;
	std::size_t outgoingBytes = 0;
	std::size_t outgoingOffset = 0;
	uint64_t received = 0, sent = 0;

	void Flush();
	void CloseSocket();
	static bool OnOpen(int, const EmscriptenWebSocketOpenEvent *, void *);
	static bool OnMessage(int, const EmscriptenWebSocketMessageEvent *, void *);
	static bool OnError(int, const EmscriptenWebSocketErrorEvent *, void *);
	static bool OnClose(int, const EmscriptenWebSocketCloseEvent *, void *);
};
#endif
#endif
