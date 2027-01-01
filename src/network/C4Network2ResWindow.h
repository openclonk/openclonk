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
// The relay closes connections that exceed 2 MB/s: request 1.4 MB/s at most.
const int32_t C4NetResRequestInterval = 7; // (ms)
#else
const int32_t C4NetResRequestInterval = 0; // (ms)
#endif

const int32_t C4NetResMaxWindow = 16, // (chunks)
              C4NetResMaxChunkDelay = 15, // (ms)
              C4NetResMaxQueueDelay = 5, // (ms)
              C4NetResPingSettleTime = 3000, // (ms)
              C4NetResRequestBurst = 250; // (ms)

// The chunks share the connection with the control of a running game, so they
// must not make it wait. Several chunks are requested at once only as long as a
// chunk takes hardly longer than a ping. If the connection of the source is slow
// or busy with other downloads, or if the ping is not known yet, the chunks are
// requested one by one. Several downloads share what one alone would use.
// Used by the network thread only.
class C4Network2ResWindow
{
public:
	C4Network2ResWindow(int32_t iRequestInterval = C4NetResRequestInterval) : iRequestInterval(iRequestInterval) {}

private:
	const int32_t iRequestInterval;
	int32_t iSize{1};
	int32_t iGrowth{0}; // chunks received in time since the size changed
	int32_t iMinPing{-1}, iMinDelay{-1}; // shortest ping, and shortest delay of a chunk (ms)
	// chunks requested since the last decision, and how many of them were late (or very late)
	C4TimeMilliseconds tRound{C4TimeMilliseconds::NegativeInfinity};
	int32_t iRoundCnt{0}, iRoundLate{0}, iRoundVeryLate{0};
	C4TimeMilliseconds tSettled{C4TimeMilliseconds::NegativeInfinity}; // when the ping can be relied on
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

	// A chunk has arrived. iLoading: chunks that were under way, including this one.
	// iClients: clients that load the resource, including this one
	// iPing: ping time of the connection, -1 if not known
	void OnChunk(int32_t iLoading, int32_t iClients, int32_t iPing, C4TimeMilliseconds tRequested, C4TimeMilliseconds tNow)
	{
		if (iPing < 0 && iMinPing < 0) tSettled = tNow + C4NetResPingSettleTime;
		if (iPing >= 0 && (iMinPing < 0 || iPing < iMinPing)) iMinPing = iPing;
		if (iMinPing < 0) return;
		const int32_t iDelay = std::max<int32_t>(tNow - tRequested, 0);
		if (iMinDelay < 0 || iDelay < iMinDelay) iMinDelay = iDelay;
		// Some systems send a few chunks slowly if the way is long
		const bool fFew = iSize < 4;
		const bool fVeryLate = iDelay > iMinPing + (fFew ? std::max(C4NetResMaxChunkDelay, iMinPing / 4) : C4NetResMaxChunkDelay);
		const bool fLate = fVeryLate || (!fFew && iDelay > iMinDelay + C4NetResMaxQueueDelay);
		// Use up to 20 Mbit/s: this is much faster than one by one if the way is long,
		// and there is nothing to gain if it is short.
		int32_t iMaxSize = std::min(C4NetResMaxWindow, 1 + iMinPing / (4 * std::max(iClients, 1)));
		// The first ping may have waited for the chunks of others
		if (iClients > 1 && tNow < tSettled) iMaxSize = 1;
		iSize = std::min(iSize, iMaxSize);
		// Grow, if the window is in use
		if (fLate)
			{ if (iSize == 1) iGrowth = 0; }
		else if (iLoading >= iSize && iSize < iMaxSize)
			if (++iGrowth >= 4)
			{
				++iSize;
				iGrowth = 0;
			}
		// All of several chunks late? A lost packet delays only some.
		if (tRequested < tRound) return;
		++iRoundCnt; iRoundLate += fLate; iRoundVeryLate += fVeryLate;
		if (iRoundCnt < std::min(iSize, 8)) return;
		if (iRoundLate == iRoundCnt && iSize > 1)
		{
			iSize = iRoundVeryLate == iRoundCnt ? 1 : iSize / 2;
			iGrowth = 0;
		}
		tRound = tNow;
		iRoundCnt = iRoundLate = iRoundVeryLate = 0;
	}

	// Chunks were lost
	void OnTimeout()
	{
		iSize = 1;
	}
};

#endif // INC_C4Network2ResWindow
