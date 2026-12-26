/*
 * OpenClonk, http://www.openclonk.org
 *
 * Copyright (c) 2026, The OpenClonk Team and contributors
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
// decides how many resource chunks to request at once from one source

#ifndef INC_C4Network2ResWindow
#define INC_C4Network2ResWindow

#include "platform/C4TimeMilliseconds.h"

#include <algorithm>

#ifdef OC_PLATFORM_WEB
// The relay closes connections that exceed 2 MB/s, and the browser side may not
// have more than 512 KB waiting: at most 320 KB under way, 1.4 MB/s.
const int32_t C4NetResMaxWindow = 32, // (chunks)
              C4NetResRequestInterval = 7; // (ms)
#else
const int32_t C4NetResMaxWindow = 128, // (chunks)
              C4NetResRequestInterval = 0; // (ms)
#endif

const int32_t C4NetResMaxQueueDelay = 20, // (ms)
              C4NetResSlowChunkTime = 10, // (ms)
              C4NetResRequestBurst = 250; // (ms)

// The chunks share the connection with the control of a running game, so they
// must not queue up on the way. The time from the request to the arrival of a
// chunk tells: the window grows while it stays near the shortest time seen, and
// shrinks when all chunks take longer than that.
// Used by the network thread only.
class C4Network2ResWindow
{
public:
	C4Network2ResWindow(int32_t iMaxSize = C4NetResMaxWindow, int32_t iRequestInterval = C4NetResRequestInterval)
			: iMaxSize(iMaxSize), iRequestInterval(iRequestInterval) {}

private:
	const int32_t iMaxSize, iRequestInterval;
	int32_t iSize{1};
	bool fStart{true}; // double the size each round trip until chunks queue up
	int32_t iGrowth{0}; // chunks received since the size grew
	int32_t iBaseDelay{-1}; // delay without queueing (ms)
	int32_t iChunkTime{-1}; // time the connection needs to send one chunk (ms, rather too high)
	C4TimeMilliseconds tLastRequested{C4TimeMilliseconds::NegativeInfinity}, tLastArrival{C4TimeMilliseconds::NegativeInfinity};
	// chunks requested alone in a row, and their shortest delay
	int32_t iSingleCnt{0}, iSingleDelay{0};
	// chunks requested since the last decision
	C4TimeMilliseconds tRound{C4TimeMilliseconds::NegativeInfinity};
	int32_t iRoundCnt{0}, iRoundDelay{0};
	C4TimeMilliseconds tNextRequest{C4TimeMilliseconds::NegativeInfinity};

public:
	int32_t getSize() const { return iSize; }

	// Limits the request rate: may another chunk be requested now? Counts it if so.
	bool Request(C4TimeMilliseconds tNow)
	{
		if (!iRequestInterval) return true;
		if (tNextRequest > tNow + C4NetResRequestBurst) return false;
		tNextRequest = std::max(tNextRequest, tNow) + iRequestInterval;
		return true;
	}

	// A chunk has arrived. iLoading: chunks that were under way, including this one
	void OnChunk(int32_t iLoading, C4TimeMilliseconds tRequested, C4TimeMilliseconds tNow)
	{
		const int32_t iDelay = std::max<int32_t>(tNow - tRequested, 0);
		if (iBaseDelay < 0 || iDelay < iBaseDelay)
			iBaseDelay = iDelay;
		// Still late when requested one by one? Then the way has changed. (Not at
		// once: these may be the chunks of other clients that queue up.)
		if (iSize > 1 || tRequested < tRound)
			iSingleCnt = 0;
		else
		{
			iSingleDelay = iSingleCnt ? std::min(iSingleDelay, iDelay) : iDelay;
			if (++iSingleCnt >= 16)
			{
				if (iSingleDelay > iBaseDelay + C4NetResMaxQueueDelay)
				{
					iBaseDelay = iSingleDelay;
					fStart = true;
				}
				iSingleCnt = 0;
			}
		}
		// Chunks requested together arrive one after the other
		if (tRequested == tLastRequested)
		{
			const int32_t iTime = std::max<int32_t>(tNow - tLastArrival, 0);
			iChunkTime = iChunkTime < 0 ? iTime : std::min(iTime, iChunkTime + 1);
		}
		tLastRequested = tRequested;
		tLastArrival = tNow;
		const int32_t iMaxDelay = iBaseDelay + C4NetResMaxQueueDelay;
		// Grow, if the window is in use. (Chunks requested later will take longer:
		// after doubling the size, twice as long.)
		if (iDelay <= (fStart ? iBaseDelay + C4NetResMaxQueueDelay / 2 : iMaxDelay) && iLoading >= iSize && iSize < iMaxSize)
			if (fStart || ++iGrowth >= 8)
			{
				++iSize;
				iGrowth = 0;
			}
		// Several chunks in a row were late? A lost packet delays only some.
		if (tRequested < tRound) return;
		iRoundDelay = iRoundCnt ? std::min(iRoundDelay, iDelay) : iDelay;
		if (++iRoundCnt < std::min(iSize, 16)) return;
		if (iRoundDelay > iMaxDelay)
		{
			// leave out what is queued
			iSize = std::max({iSize * iBaseDelay / iRoundDelay, iSize / 2, 1});
			// On a fast connection this was a loss rather than a queue. But several
			// clients that share a slow one would all double again, and fill the queue.
			fStart = iSize == 1 && iChunkTime <= C4NetResSlowChunkTime;
			iGrowth = 0;
		}
		tRound = tNow;
		iRoundCnt = 0;
	}

	// Chunks were lost
	void OnTimeout()
	{
		iSize = 1;
		fStart = true;
	}
};

#endif // INC_C4Network2ResWindow
