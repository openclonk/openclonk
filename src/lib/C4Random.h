/*
 * OpenClonk, http://www.openclonk.org
 *
 * Copyright (c) 1998-2000, Matthes Bender
 * Copyright (c) 2001-2009, RedWolf Design GmbH, http://www.clonk.de/
 * Copyright (c) 2013-2016, The OpenClonk Team and contributors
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

/* Network-safe random number generator */

#ifndef INC_C4Random
#define INC_C4Random

#include <cinttypes>
#include <functional>
#include <memory>
#include <utility>

class C4RandomStream
{
public:
	using Recorder = std::function<void(int count, uint32_t range, uint32_t value)>;
	C4RandomStream();
	~C4RandomStream();
	void Seed(uint64_t seed);
	void CopyStateFrom(const C4RandomStream &source);
	uint32_t Draw(uint32_t range);
	int Count() const { return count; }
	// Peek at the next two outputs without advancing the stream or recording.
	uint64_t Fingerprint() const;
	void SetRecorder(Recorder callback) { recorder = std::move(callback); }

private:
	struct State;
	std::unique_ptr<State> state;
	int count = 0;
	Recorder recorder = nullptr;
};

// Legacy script and object calls share the owning game's stream. Tools
// without a game use a separate default stream.
C4RandomStream &SynchronizedRandom();
class C4RandomScope
{
public:
	explicit C4RandomScope(C4RandomStream &stream);
	~C4RandomScope();
	C4RandomScope(const C4RandomScope &) = delete;
	C4RandomScope &operator=(const C4RandomScope &) = delete;
private:
	C4RandomStream *previous;
};

void FixedRandom(uint64_t seed);
uint32_t Random(uint32_t range);
// Unsynchronized RNG.
uint32_t UnsyncedRandom();
uint32_t UnsyncedRandom(uint32_t range);
// Generates a single random value from a seed.
uint32_t SeededRandom(uint64_t iSeed, uint32_t iRange);

#endif // INC_C4Random
