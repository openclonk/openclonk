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
/* Is a peer that closed its TCP connection still there on UDP? */

#ifndef INC_C4PeerProbe
#define INC_C4PeerProbe

#include "platform/C4TimeMilliseconds.h"

class C4PeerProbe
{
public:
	// An idle peer still sends several packets per second (pings, answers to
	// ours, acknowledgements), and lost ones again after at most a second. So a
	// peer that is alive is not silent for this time plus some round trips.
	static constexpr int SilenceBase = 1000; // ms
	static constexpr int SilenceRoundTrips = 3;

	bool isActive() const { return fActive; }

	void Start(C4TimeMilliseconds tNow)
	{
		if (fActive) return;
		fActive = true;
		tStart = tLastSeen = tNow;
		iSilence = 0;
	}

	// To be called regularly, every iInterval ms. Returns true if the peer is gone.
	// tLastRecv: last time any packet came in
	// tLastPong, iPingTime: last answer to a ping, and how long it took (< 0: none yet)
	bool Check(int iInterval, C4TimeMilliseconds tLastRecv, C4TimeMilliseconds tLastPong, int iPingTime)
	{
		// Round trip time unknown? Leave it to the ping timeout.
		if (!fActive || iPingTime < 0) return false;
		// Answer to a ping sent after the start: the peer is alive. (Any other
		// packet may have been on its way since before.)
		if (tLastPong - iPingTime > tStart)
		{
			fActive = false;
			return false;
		}
		// Count the checks instead of comparing times: if this process was
		// stopped meanwhile, the packets of the peer may not be read yet.
		if (tLastRecv > tLastSeen)
		{
			tLastSeen = tLastRecv;
			iSilence = 0;
		}
		else
			iSilence += iInterval;
		return iSilence > SilenceBase + SilenceRoundTrips * iPingTime;
	}

private:
	bool fActive{false};
	C4TimeMilliseconds tStart, tLastSeen;
	int iSilence{0}; // ms
};

#endif
