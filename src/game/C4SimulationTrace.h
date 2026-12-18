// Distributed under the ISC license. See COPYING.
#pragma once

#include <functional>
#include <utility>

enum C4RecordChunkType : int;

class C4SimulationTrace
{
public:
	using Receiver = std::function<void(C4RecordChunkType, const void *, int)>;

	void SetReceiver(Receiver callback)
	{
		receiver = std::move(callback);
		finished = false;
	}

	// Scheduling and relighting still depend on whether tracing was configured,
	// even while individual events are suppressed.
	explicit operator bool() const { return static_cast<bool>(receiver); }
	void Finish() { finished = true; }

	void operator()(C4RecordChunkType type, const void *data, int size) const
	{
		if (receiver && !paused && !finished) receiver(type, data, size);
	}

private:
	friend class C4DebugRecOff;
	Receiver receiver;
	int paused = 0;
	bool finished = false;
};

class C4DebugRecOff
{
public:
	explicit C4DebugRecOff(C4SimulationTrace &target, bool pause = true)
		: trace(pause ? &target : nullptr)
	{
		if (trace) ++trace->paused;
	}
	C4DebugRecOff(const C4DebugRecOff &) = delete;
	C4DebugRecOff &operator=(const C4DebugRecOff &) = delete;
	~C4DebugRecOff() { Clear(); }

	void Clear()
	{
		if (trace) --trace->paused;
		trace = nullptr;
	}

private:
	C4SimulationTrace *trace;
};
