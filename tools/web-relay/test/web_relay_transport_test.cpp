/* OpenClonk, distributed under the ISC license. See COPYING. */
#include "network/C4NetIOWebStream.h"

#include <cstdlib>
#include <iostream>
#include <string>

using namespace C4NetIOTCPFrame;
using namespace C4NetIOWebStream;

static void Check(bool passed, const char *description)
{
	if (passed) return;
	std::cerr << description << '\n';
	std::exit(1);
}

static void TestWireCodec()
{
	std::array<uint8_t, HeaderSize + 1> buffer{};
	const uint32_t size = 0x01020304;
	auto *header = buffer.data() + 1;
	WriteHeader(header, size, ByteOrder::LittleEndian);
	const std::array<uint8_t, HeaderSize> wire{{0xff, 0x04, 0x03, 0x02, 0x01}};
	Check(std::equal(wire.begin(), wire.end(), header), "Web header uses little endian");
	Check(ReadLength(header, ByteOrder::LittleEndian) == size, "Web length round trip");
	WriteHeader(header, size, ByteOrder::Native);
	Check(header[0] == Marker && !std::memcmp(header + 1, &size, sizeof(size)), "native bytes are preserved");
	Check(ReadLength(header, ByteOrder::Native) == size, "unaligned native length round trip");
}

static void TestFrames()
{
	const std::vector<uint8_t> first{0x42, 0xff, 0x17};
	const std::vector<uint8_t> second(258, 0xa5);
	std::vector<uint8_t> bytes{0xff, 3, 0, 0, 0, 0x42, 0xff, 0x17, 0xff, 2, 1, 0, 0};
	bytes.insert(bytes.end(), second.begin(), second.end());
	for (std::size_t split = 0; split <= bytes.size(); ++split)
	{
		FrameReader reader;
		std::vector<std::vector<uint8_t>> packets;
		const auto collect = [&packets](const uint8_t *data, std::size_t size)
		{
			packets.emplace_back(data, data + size);
			return true;
		};
		Check(reader.Feed(bytes.data(), split, collect) == FrameReader::Result::Ok, "first split is valid");
		Check(reader.Feed(bytes.data() + split, bytes.size() - split, collect) == FrameReader::Result::Ok, "second split is valid");
		Check(reader.AtBoundary() && packets == std::vector<std::vector<uint8_t>>{first, second}, "exact packets in order");
	}

	const auto unexpected = [](const uint8_t *, std::size_t)
	{
		Check(false, "malformed or partial input emitted a packet");
		return true;
	};
	const std::vector<std::vector<uint8_t>> invalid{
		{0xfe}, {0xff, 0, 0, 0, 0}, {0xff, 0, 0, 0, 1}, {0xff, 1, 0, 16, 0},
	};
	for (const auto &bad : invalid)
		Check(FrameReader{}.Feed(bad.data(), bad.size(), unexpected) == FrameReader::Result::Invalid, "malformed frame rejected");
	FrameReader partial;
	Check(partial.Feed(bytes.data(), 2, unexpected) == FrameReader::Result::Ok && !partial.AtBoundary(), "partial header retained");
	Check(partial.Feed(bytes.data() + 2, 4, unexpected) == FrameReader::Result::Ok && !partial.AtBoundary(), "partial payload retained");
	unsigned calls = 0;
	const auto stop = [&calls](const uint8_t *, std::size_t) { return ++calls > 1; };
	FrameReader interrupted;
	std::size_t consumed = 0;
	Check(interrupted.Feed(bytes.data(), bytes.size(), stop, &consumed) == FrameReader::Result::Stopped &&
	      calls == 1 && consumed == HeaderSize + first.size(), "callback stop yields the consumed prefix");
	Check(interrupted.Feed(bytes.data() + consumed, bytes.size() - consumed, stop) == FrameReader::Result::Ok &&
	      interrupted.AtBoundary() && calls == 2, "reading resumes at the next frame");
}

static void TestInbox()
{
	Inbox inbox;
	Inbox::Event event;
	uint8_t source = 9;
	Check(!inbox.Push(&source, 1), "data requires an earlier open event");
	inbox.Open();
	inbox.Open();
	Check(inbox.Push(&source, 1), "message accepted");
	source = 5;
	inbox.End("first terminal event");
	inbox.End("duplicate terminal event");
	Check(!inbox.TerminalAfterDrain() && !inbox.Push(&source, 1), "terminal follows queued data and seals the queue");
	Check(inbox.Pop(event) && event.kind == Inbox::Kind::Open, "one open first");
	Check(inbox.Pop(event) && event.kind == Inbox::Kind::Data && event.bytes == std::vector<uint8_t>{9}, "queued data owns its bytes");
	Check(!inbox.Pop(event) && std::string(inbox.TerminalAfterDrain()) == "first terminal event", "one terminal event after drain");

	Inbox capped;
	capped.Open();
	std::vector<uint8_t> message(MaxMessage + 1, 1);
	Check(!capped.Push(message.data(), message.size()), "single-message cap enforced");
	for (std::size_t i = 0; i < MaxInboxBytes / MaxMessage; ++i)
		Check(capped.Push(message.data(), MaxMessage), "receive byte capacity is usable");
	Check(!capped.Push(&source, 1), "receive byte cap enforced");
	capped.Cancel("local cancellation");
	Check(!capped.Pop(event) && capped.Cancelled() && std::string(capped.TerminalAfterDrain()) == "local cancellation", "local cancel discards work");

	Inbox tiny;
	tiny.Open();
	for (std::size_t i = 1; i < MaxInboxEvents; ++i)
		Check(tiny.Push(&source, 1), "receive event capacity is usable");
	Check(!tiny.Push(&source, 1), "receive event cap enforced");
}

int main()
{
	TestWireCodec();
	TestFrames();
	TestInbox();
	std::cout << "Web relay transport unit checks passed\n";
}
