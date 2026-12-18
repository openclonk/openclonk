/*
 * OpenClonk, http://www.openclonk.org
 *
 * Copyright (c) 1998-2000, Matthes Bender
 * Copyright (c) 2001-2009, RedWolf Design GmbH, http://www.clonk.de/
 * Copyright (c) 2009-2016, The OpenClonk Team and contributors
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

#include "C4Include.h"
#include "lib/C4Random.h"

#include <random>

#include <pcg/pcg_random.hpp>

struct C4RandomStream::State
{
	pcg32 generator;
};

C4RandomStream::C4RandomStream() : state(std::make_unique<State>()) {}
C4RandomStream::~C4RandomStream() = default;

void C4RandomStream::CopyStateFrom(const C4RandomStream &source)
{
	*state = *source.state;
	count = source.count;
}

void C4RandomStream::Seed(uint64_t seed)
{
	state->generator.seed(seed);
	count = 0;
}

uint32_t C4RandomStream::Draw(uint32_t range)
{
	if (!range) return 0;
	const uint32_t value = state->generator(range);
	++count;
	if (recorder) recorder(count, range, value);
	return value;
}

uint64_t C4RandomStream::Fingerprint() const
{
	auto copy = state->generator;
	const uint64_t high = copy();
	return (high << 32) | copy();
}

static C4RandomStream *gameStream = nullptr;

C4RandomStream &SynchronizedRandom()
{
	if (gameStream) return *gameStream;
	static C4RandomStream fallback;
	return fallback;
}

C4RandomScope::C4RandomScope(C4RandomStream &stream) : previous(gameStream)
{
	gameStream = &stream;
}

C4RandomScope::~C4RandomScope()
{
	gameStream = previous;
}

void FixedRandom(uint64_t seed)
{
	SynchronizedRandom().Seed(seed);
}

uint32_t Random(uint32_t range)
{
	return SynchronizedRandom().Draw(range);
}

static pcg32 SeededRng()
{
	pcg_extras::seed_seq_from<std::random_device> seed_source;
	return pcg32(seed_source);
}

static pcg32 UnsyncedRandomRng = SeededRng();

uint32_t UnsyncedRandom()
{
	return UnsyncedRandomRng();
}

uint32_t UnsyncedRandom(uint32_t iRange)
{
	if (!iRange) return 0u;
	return UnsyncedRandomRng(iRange);
}

uint32_t SeededRandom(uint64_t iSeed, uint32_t iRange)
{
	if (!iRange) return 0;
	pcg32 rng(iSeed);
	return rng(iRange);
}

