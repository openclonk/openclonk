/* OpenClonk, distributed under the ISC license. See COPYING. */
#include "C4Include.h"

#if defined(OC_PLATFORM_WEB) && defined(OC_WEB_PRIVATE_ROOMS)
#include "network/C4NetIOWeb.h"

#include <limits>

namespace
{
using namespace C4NetIOWebStream;
using namespace C4NetIOTCPFrame;
constexpr char Protocol[] = "oc-tcp-v1";
constexpr std::size_t MaxOutgoingBytes = 2 * 1024 * 1024;
constexpr std::size_t MaxBrowserBuffered = 512 * 1024;
constexpr std::size_t MaxEventsPerTick = 128;
constexpr std::size_t MaxFramesPerTick = 256;
constexpr int ConnectTimeout = 8000;

bool IsTokenChar(char value)
{
	return ('A' <= value && value <= 'Z') || ('a' <= value && value <= 'z') ||
	       ('0' <= value && value <= '9') || value == '_' || value == '-';
}

bool IsRoom(const C4NetIOWebRoom &room)
{
	if (!room.Port || room.Id.empty() || room.Id.size() > 48 ||
	    !std::all_of(room.Id.begin(), room.Id.end(), IsTokenChar)) return false;
	const auto dot = room.Grant.find('.');
	return dot != std::string::npos && dot > 0 && dot <= 768 && room.Grant.size() == dot + 44 &&
	       std::all_of(room.Grant.begin(), room.Grant.begin() + dot, IsTokenChar) &&
	       std::all_of(room.Grant.begin() + dot + 1, room.Grant.end(), IsTokenChar);
}

C4NetIO::addr_t MakePeerAlias()
{
	// Internal identity only. Use the IPv6 documentation prefix and a process-local serial.
	static uint64_t lastSerial = 0;
	const uint64_t serial = ++lastSerial;
	sockaddr_in6 address{};
	address.sin6_family = AF_INET6;
	address.sin6_port = htons(1);
	uint8_t *bytes = address.sin6_addr.s6_addr;
	bytes[0] = 0x20;
	bytes[1] = 0x01;
	bytes[2] = 0x0d;
	bytes[3] = 0xb8;
	for (unsigned i = 0; i < 8; ++i) bytes[15 - i] = static_cast<uint8_t>(serial >> (8 * i));
	C4NetIO::addr_t alias;
	alias.SetAddress(reinterpret_cast<const sockaddr *>(&address));
	return alias;
}
}

C4NetIOWeb::C4NetIOWeb(C4NetIOWebRoom room) : room(std::move(room)), peer(MakePeerAlias()) {}
C4NetIOWeb::~C4NetIOWeb() { Close(); }

bool C4NetIOWeb::Init(uint16_t port)
{
	if (port != addr_t::IPPORT_NONE || !IsRoom(room) || !emscripten_websocket_is_supported())
	{
		SetError("Invalid private room route or WebSocket unavailable");
		return false;
	}
	return true;
}

bool C4NetIOWeb::Connect(const addr_t &addr)
{
	if (state != State::New || addr != peer || room.Grant.empty()) return false;
	const std::string url = "wss://127.0.0.1:" + std::to_string(room.Port) + "/rooms/" + room.Id;
	const std::string protocols = std::string(Protocol) + ",grant." + room.Grant;
	room.Grant.clear();
	EmscriptenWebSocketCreateAttributes attributes{url.c_str(), protocols.c_str(), true};
	const auto handle = emscripten_websocket_new(&attributes);
	if (handle > 0)
	{
		socket = handle;
		if (emscripten_websocket_set_onopen_callback(socket, this, OnOpen) == EMSCRIPTEN_RESULT_SUCCESS &&
		    emscripten_websocket_set_onmessage_callback(socket, this, OnMessage) == EMSCRIPTEN_RESULT_SUCCESS &&
		    emscripten_websocket_set_onerror_callback(socket, this, OnError) == EMSCRIPTEN_RESULT_SUCCESS &&
		    emscripten_websocket_set_onclose_callback(socket, this, OnClose) == EMSCRIPTEN_RESULT_SUCCESS)
		{
			state = State::Connecting;
			connectDeadline = C4TimeMilliseconds::Now() + ConnectTimeout;
			return true;
		}
	}
	Close();
	SetError("Could not open private room WebSocket");
	return false;
}

void C4NetIOWeb::CloseSocket()
{
	if (!socket) return;
	const auto handle = socket;
	socket = 0;
	emscripten_websocket_close(handle, 1000, nullptr);
	// Emscripten detaches all four handlers before releasing the socket handle.
	emscripten_websocket_delete(handle);
}

bool C4NetIOWeb::Close()
{
	CloseSocket();
	state = State::Closed;
	room.Grant.clear();
	inbox.Cancel("Private room cleared");
	std::vector<uint8_t>{}.swap(incoming);
	incomingOffset = 0;
	outgoing.clear();
	outgoingBytes = outgoingOffset = 0;
	return true;
}

bool C4NetIOWeb::Close(const addr_t &addr)
{
	// C4Network2IOConnection has no PeerAddr while waiting for OnConn.
	if (addr != peer && !(addr.IsNull() && state == State::Connecting)) return false;
	if (state == State::Connecting || state == State::Open)
	{
		inbox.Cancel("Private room closed locally");
		CloseSocket();
	}
	return true;
}

bool C4NetIOWeb::OnOpen(int, const EmscriptenWebSocketOpenEvent *event, void *data)
{
	auto &io = *static_cast<C4NetIOWeb *>(data);
	if (io.socket != event->socket) return false;
	char selected[sizeof(Protocol)]{};
	int length = 0;
	if (emscripten_websocket_get_protocol_length(io.socket, &length) == EMSCRIPTEN_RESULT_SUCCESS &&
	    length == static_cast<int>(sizeof(selected)) &&
	    emscripten_websocket_get_protocol(io.socket, selected, length) == EMSCRIPTEN_RESULT_SUCCESS &&
	    std::strcmp(selected, Protocol) == 0)
		io.inbox.Open();
	else
		io.inbox.End("Private room subprotocol mismatch");
	return true;
}

bool C4NetIOWeb::OnMessage(int, const EmscriptenWebSocketMessageEvent *event, void *data)
{
	auto &io = *static_cast<C4NetIOWeb *>(data);
	if (io.socket != event->socket) return false;
	if (event->isText || !io.inbox.Push(event->data, event->numBytes))
		io.inbox.End("Private room message or receive queue limit");
	return true;
}

bool C4NetIOWeb::OnError(int, const EmscriptenWebSocketErrorEvent *event, void *data)
{
	auto &io = *static_cast<C4NetIOWeb *>(data);
	if (io.socket != event->socket) return false;
	io.inbox.End("Private room WebSocket error");
	return true;
}

bool C4NetIOWeb::OnClose(int, const EmscriptenWebSocketCloseEvent *event, void *data)
{
	auto &io = *static_cast<C4NetIOWeb *>(data);
	if (io.socket != event->socket) return false;
	io.inbox.End("Private room WebSocket disconnected");
	return true;
}

bool C4NetIOWeb::Execute(int, pollfd *)
{
	if (state == State::New || state == State::Closed) return true;
	std::size_t frameCount = 0;
	for (std::size_t i = 0; i < MaxEventsPerTick; ++i)
	{
		if (incoming.empty())
		{
			Inbox::Event event;
			if (!inbox.Pop(event)) break;
			if (event.kind == Inbox::Kind::Open)
			{
				state = State::Open;
				if (!callback || !callback->OnConn(peer, peer, nullptr, this))
					inbox.Cancel("Private room connection rejected");
				continue;
			}
			incoming = std::move(event.bytes);
			received += incoming.size();
		}
		const auto onPacket = [this, &frameCount](const uint8_t *data, std::size_t size)
		{
			if (!socket || !callback || inbox.Cancelled()) return false;
			callback->OnPacket(C4NetIOPacket(data, size, true, peer), this);
			return ++frameCount < MaxFramesPerTick && socket && !inbox.Cancelled();
		};
		std::size_t consumed = 0;
		const auto result = reader.Feed(incoming.data() + incomingOffset, incoming.size() - incomingOffset, onPacket, &consumed);
		incomingOffset += consumed;
		if (result == FrameReader::Result::Invalid) inbox.Cancel("Invalid private room TCP frame");
		if (incomingOffset == incoming.size() || inbox.Cancelled())
		{
			incoming.clear();
			incomingOffset = 0;
		}
		if (result != FrameReader::Result::Ok) break;
	}
	if (state == State::Connecting && C4TimeMilliseconds::Now() >= connectDeadline)
		inbox.End("Private room WebSocket timed out");
	Flush();
	if (const char *reason = incoming.empty() ? inbox.TerminalAfterDrain() : nullptr)
	{
		if (!reader.AtBoundary() && !inbox.Cancelled()) reason = "Truncated private room TCP frame";
		Close();
		if (callback) callback->OnDisconn(peer, this, reason);
	}
	return true;
}

bool C4NetIOWeb::Send(const C4NetIOPacket &packet)
{
	if (state != State::Open || packet.getAddr() != peer || inbox.Ended()) return false;
	const auto size = packet.getSize();
	if (!size || size > MaxFramePayload || size + HeaderSize > MaxOutgoingBytes - outgoingBytes ||
	    outgoing.size() >= MaxInboxEvents)
	{
		inbox.Cancel("Private room frame or send queue limit");
		return false;
	}
	outgoing.emplace_back(HeaderSize + size);
	auto &frame = outgoing.back();
	WriteHeader(frame.data(), static_cast<uint32_t>(size), ByteOrder::LittleEndian);
	std::memcpy(frame.data() + HeaderSize, packet.getData(), size);
	outgoingBytes += frame.size();
	return true;
}

void C4NetIOWeb::Flush()
{
	if (state != State::Open || inbox.Ended() || outgoing.empty()) return;
	std::size_t buffered = 0;
	if (emscripten_websocket_get_buffered_amount(socket, &buffered) != EMSCRIPTEN_RESULT_SUCCESS)
	{
		inbox.Cancel("Private room WebSocket send unavailable");
		return;
	}
	for (std::size_t i = 0; i < MaxEventsPerTick && buffered < MaxBrowserBuffered && !outgoing.empty(); ++i)
	{
		auto &frame = outgoing.front();
		const auto size = std::min({MaxMessage, frame.size() - outgoingOffset, MaxBrowserBuffered - buffered});
		if (emscripten_websocket_send_binary(socket, frame.data() + outgoingOffset, static_cast<uint32_t>(size)) != EMSCRIPTEN_RESULT_SUCCESS)
		{
			inbox.Cancel("Private room WebSocket send failed");
			return;
		}
		buffered += size;
		sent += size;
		outgoingOffset += size;
		if (outgoingOffset == frame.size())
		{
			outgoingBytes -= frame.size();
			outgoing.pop_front();
			outgoingOffset = 0;
		}
	}
}

bool C4NetIOWeb::GetStatistic(int *broadcastRate)
{
	if (broadcastRate) *broadcastRate = 0;
	return true;
}

bool C4NetIOWeb::GetConnStatistic(const addr_t &addr, int *input, int *output, int *loss)
{
	if (addr != peer || state != State::Open) return false;
	const uint64_t max = std::numeric_limits<int>::max();
	if (input) *input = static_cast<int>(std::min(received, max));
	if (output) *output = static_cast<int>(std::min(sent, max));
	if (loss) *loss = 0;
	return true;
}

void C4NetIOWeb::ClearStatistic()
{
	received = sent = 0;
}
#endif
