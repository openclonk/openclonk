/*
 * OpenClonk, http://www.openclonk.org
 *
 * Copyright (c) 2001-2009, RedWolf Design GmbH, http://www.clonk.de/
 * Copyright (c) 2009-2026, The OpenClonk Team and contributors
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
/* Adaptive lockstep PreSend and control send-time estimation */

#ifndef INC_C4ControlPreSend
#define INC_C4ControlPreSend

#include <algorithm>
#include <cstdint>
#include <vector>

struct C4ControlPreSendInput
{
	bool fDecentral{true};
	bool fHost{false};
	int32_t iHostPing{-1}; // ms, < 0 if unknown or we are host
	int32_t iNumTunnels{0}; // remote peers reached via host forwarding
	std::vector<int32_t> DirectPeerPings; // ms, non-host directly connected peers (< 0 ignored)
	int32_t iElapsedMs{26}; // wall-clock time since previous update
	int32_t iTargetFPS{38}; // <= 0 means fixed PreSend = -iTargetFPS
	int32_t iManualPreSend{-1}; // > 0 overrides automatic calculation
	int32_t iMaxPreSend{15};
};

class C4ControlPreSendEstimator
{
public:
	static constexpr int32_t kTauUpMs = 1000;
	static constexpr int32_t kTauDownMs = 1500;
	static constexpr int32_t kMaxSampleMs = 30000;
	static constexpr int32_t kMaxSpikeStepUs = 80000; // cap single-step upward jump

	void Reset()
	{
		fHasEstimate = false;
		iAvgControlSendTimeUs = 0;
	}

	int32_t GetAvgControlSendTimeUs() const { return iAvgControlSendTimeUs; }
	bool HasEstimate() const { return fHasEstimate; }

	// Compute instantaneous one-way (decentral) or round-trip (central) control send time in ms.
	// Returns false if no valid peer ping sample is available.
	static bool ComputeControlSendTimeMs(const C4ControlPreSendInput &in, int32_t &iOutSendTimeMs)
	{
		if (in.fDecentral)
		{
			bool fHaveSample = false;
			int32_t iMaxOneWayMs = 0;
			if (!in.fHost && in.iHostPing >= 0)
			{
				iMaxOneWayMs = std::max(iMaxOneWayMs, in.iHostPing / 2);
				fHaveSample = true;
			}
			for (int32_t iPing : in.DirectPeerPings)
			{
				if (iPing >= 0)
				{
					iMaxOneWayMs = std::max(iMaxOneWayMs, iPing / 2);
					fHaveSample = true;
				}
			}
			// Tunneled peers go client -> host -> peer (~2 half-RTT hops, approximated by host RTT).
			// Direct peers still use half their RTT instead of dropping the /2 for everyone.
			if (!in.fHost && in.iNumTunnels > 0 && in.iHostPing >= 0)
			{
				iMaxOneWayMs = std::max(iMaxOneWayMs, in.iHostPing);
				fHaveSample = true;
			}
			if (!fHaveSample)
				return false;
			iOutSendTimeMs = std::clamp<int32_t>(iMaxOneWayMs, 0, kMaxSampleMs);
			return true;
		}
		else
		{
			// Central / Async mode: clients wait for client -> host -> client round-trip.
			// The host packs locally and does not need to pre-send for a round-trip to itself.
			if (in.fHost || in.iHostPing < 0)
				return false;
			iOutSendTimeMs = std::clamp<int32_t>(in.iHostPing, 0, kMaxSampleMs);
			return true;
		}
	}

	// Update smoothed control send time and return the recommended PreSend (in frames).
	int32_t Update(const C4ControlPreSendInput &in, int32_t iCurrentPreSend)
	{
		const int32_t iMaxPreSend = std::max<int32_t>(in.iMaxPreSend, 1);

		// Fixed debug override (FnSetPreSend with negative TargetFPS)
		if (in.iTargetFPS <= 0)
			return std::clamp<int32_t>(-in.iTargetFPS, 1, iMaxPreSend);

		// Explicit config override
		if (in.iManualPreSend > 0)
			return std::clamp<int32_t>(in.iManualPreSend, 1, iMaxPreSend);

		int32_t iSendTimeMs = 0;
		if (!ComputeControlSendTimeMs(in, iSendTimeMs))
			return std::clamp<int32_t>(iCurrentPreSend, 1, iMaxPreSend);

		const int32_t iSampleUs = iSendTimeMs * 1000;
		if (!fHasEstimate)
		{
			// Converge immediately on the first valid sample instead of ramping up from 0
			iAvgControlSendTimeUs = iSampleUs;
			fHasEstimate = true;
		}
		else
		{
			const int32_t iDtMs = std::clamp<int32_t>(in.iElapsedMs, 1, 1000);
			// Limit extreme single-sample upward spikes so brief glitches don't pin PreSend high
			const int32_t iMaxTargetUs = std::max<int32_t>(iAvgControlSendTimeUs * 2, iAvgControlSendTimeUs + kMaxSpikeStepUs);
			const int32_t iFilteredUs = std::min<int32_t>(iSampleUs, iMaxTargetUs);
			const int64_t iTau = (iFilteredUs > iAvgControlSendTimeUs) ? kTauUpMs : kTauDownMs;
			iAvgControlSendTimeUs = static_cast<int32_t>(
				(static_cast<int64_t>(iAvgControlSendTimeUs) * iTau + static_cast<int64_t>(iFilteredUs) * iDtMs) /
				(iTau + iDtMs));
		}

		// Compute frame-based PreSend with asymmetric hysteresis:
		// step up immediately to prevent stalls, step down only once comfortably below the boundary
		const int32_t iRaw = std::clamp<int32_t>(
			static_cast<int32_t>((static_cast<int64_t>(in.iTargetFPS) * iAvgControlSendTimeUs) / 1000000) + 1,
			1, iMaxPreSend);
		const int32_t iCur = std::clamp<int32_t>(iCurrentPreSend, 1, iMaxPreSend);
		if (iRaw >= iCur)
			return iRaw;

		const int32_t iFrameUs = 1000000 / in.iTargetFPS;
		const int32_t iHysteresisUs = iFrameUs / 4; // 25% of one frame (~6.5 ms at 38 FPS)
		const int32_t iWithHysteresis = std::clamp<int32_t>(
			static_cast<int32_t>((static_cast<int64_t>(in.iTargetFPS) * (iAvgControlSendTimeUs + iHysteresisUs)) / 1000000) + 1,
			1, iMaxPreSend);
		return std::min<int32_t>(iCur, iWithHysteresis);
	}

private:
	bool fHasEstimate{false};
	int32_t iAvgControlSendTimeUs{0};
};

// Compute the minimum number of ready control ticks ahead of the current tick
// before catch-up (CtrlOverflow) triggers. Must exceed the normal PreSend window
// so steady-state play at ControlRate=1 does not falsely short-circuit frame timing.
inline int32_t ComputeControlOverflowLimit(int32_t iPreSendFrames, int32_t iControlRate, int32_t iBaseLimit = 3)
{
	const int32_t iRate = std::max<int32_t>(iControlRate, 1);
	const int32_t iPreSendTicks = (std::max<int32_t>(iPreSendFrames, 1) + iRate - 1) / iRate;
	return std::max<int32_t>(iBaseLimit, iPreSendTicks + 2);
}

// Decide whether a client that is catching up runs its next frame without drawing. After each draw,
// it plays on for three times as long as the draw took, so that drawing takes a quarter of the time
// (more if a draw takes over 83 ms, see iMaxPause). Must start well below C4NetMaxBehind4Activation,
// or a client that draws slowly never gets close enough to the host to be activated. Being a few
// frames behind is normal (network jitter).
inline bool SkipDrawForCatchUp(int32_t iFramesBehind, int32_t iMsSinceDraw, int32_t iDrawMs)
{
	constexpr int32_t iMinBehind = 10; // (frames)
	constexpr int32_t iMaxPause = 250; // (ms) - always show several pictures per second
	return iFramesBehind >= iMinBehind && iMsSinceDraw < std::min<int32_t>(3 * iDrawMs, iMaxPause);
}

// Compute adaptive application-level PID_ControlReq interval in ms.
inline uint32_t ComputeControlRequestIntervalMs(int32_t iAvgControlSendTimeUs, uint32_t iMinMs = 500, uint32_t iMaxMs = 2000)
{
	const uint32_t iSendMs = static_cast<uint32_t>(std::max<int32_t>(iAvgControlSendTimeUs, 0) / 1000);
	return std::clamp<uint32_t>(iSendMs * 4, iMinMs, iMaxMs);
}

#endif // INC_C4ControlPreSend
