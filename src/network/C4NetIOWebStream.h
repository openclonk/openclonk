/* OpenClonk, distributed under the ISC license. See COPYING. */
#ifndef INC_C4NetIOWebStream
#define INC_C4NetIOWebStream

#include "network/C4NetIOTCPFrame.h"

#include <algorithm>
#include <array>
#include <deque>
#include <utility>
#include <vector>

namespace C4NetIOWebStream
{
constexpr std::size_t MaxFramePayload = 1024 * 1024;
constexpr std::size_t MaxMessage = 256 * 1024;
constexpr std::size_t MaxInboxBytes = 512 * 1024;
constexpr std::size_t MaxInboxEvents = 1024;

class FrameReader
{
	std::array<uint8_t, C4NetIOTCPFrame::HeaderSize> header{};
	std::size_t headerBytes = 0;
	std::vector<uint8_t> payload;
	std::size_t payloadBytes = 0;

public:
	enum class Result { Ok, Invalid, Stopped };
	bool AtBoundary() const { return headerBytes == 0 && payload.empty(); }

	template<typename Callback>
	Result Feed(const uint8_t *data, std::size_t size, Callback onPacket, std::size_t *consumed = nullptr)
	{
		using namespace C4NetIOTCPFrame;
		const auto total = size;
		const auto finish = [&](Result result)
		{
			if (consumed) *consumed = total - size;
			return result;
		};
		while (size)
		{
			if (payload.empty())
			{
				if (!headerBytes && *data != Marker) return finish(Result::Invalid);
				const auto n = std::min(size, HeaderSize - headerBytes);
				std::copy_n(data, n, header.data() + headerBytes);
				headerBytes += n;
				data += n;
				size -= n;
				if (headerBytes < HeaderSize) break;
				const auto length = ReadLength(header.data(), ByteOrder::LittleEndian);
				if (!length || length > MaxFramePayload) return finish(Result::Invalid);
				if (payload.capacity() < length) std::vector<uint8_t>(length).swap(payload);
				else payload.resize(length);
			}
			const auto n = std::min(size, payload.size() - payloadBytes);
			std::copy_n(data, n, payload.data() + payloadBytes);
			payloadBytes += n;
			data += n;
			size -= n;
			if (payloadBytes != payload.size()) continue;
			const bool keepReading = onPacket(payload.data(), payload.size());
			payload.clear();
			headerBytes = payloadBytes = 0;
			if (!keepReading) return finish(Result::Stopped);
		}
		return finish(Result::Ok);
	}
};

// Single browser event thread. Terminal events follow queued input and occupy no data slot.
class Inbox
{
public:
	enum class Kind { Open, Data };
	struct Event
	{
		Kind kind;
		std::vector<uint8_t> bytes;
	};

private:
	std::deque<Event> events;
	std::size_t bytes = 0;
	bool openQueued = false;
	bool cancelled = false;
	const char *terminal = nullptr;

public:
	void Open()
	{
		if (terminal || openQueued) return;
		openQueued = true;
		events.push_back({Kind::Open, {}});
	}

	bool Push(const uint8_t *data, std::size_t size)
	{
		if (terminal || !openQueued || !size || size > MaxMessage ||
		    events.size() >= MaxInboxEvents || size > MaxInboxBytes - bytes) return false;
		events.push_back({Kind::Data, {data, data + size}});
		bytes += size;
		return true;
	}

	bool Pop(Event &event)
	{
		if (events.empty()) return false;
		event = std::move(events.front());
		events.pop_front();
		bytes -= event.bytes.size();
		return true;
	}

	void End(const char *reason) { if (!terminal) terminal = reason; }
	void Cancel(const char *reason)
	{
		events.clear();
		bytes = 0;
		cancelled = true;
		terminal = reason;
	}
	bool Cancelled() const { return cancelled; }
	bool Ended() const { return terminal != nullptr; }
	const char *TerminalAfterDrain() const { return events.empty() ? terminal : nullptr; }
};
}

#endif
