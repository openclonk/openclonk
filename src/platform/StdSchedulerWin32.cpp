/*
 * OpenClonk, http://www.openclonk.org
 *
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

// Events are Windows-specific
#include "C4Include.h"
#include "platform/StdScheduler.h"
#ifdef STDSCHEDULER_USE_EVENTS

#include <mmsystem.h>
#include <process.h>

bool StdSchedulerProc::IsSignaled()
{
	return GetEvent() && WaitForSingleObject(GetEvent(), 0) == WAIT_OBJECT_0;
}

CStdNotifyProc::CStdNotifyProc() : Event(true) {}
void CStdNotifyProc::Notify() { Event.Set(); }
bool CStdNotifyProc::CheckAndReset()
{
	if (!Event.WaitFor(0)) return false;
	Event.Reset();
	return true;
}

bool StdScheduler::DoScheduleProcs(int iTimeout)
{
	size_t i;
	// Collect event handles
	int iEventCnt = 0; HANDLE hEvent;
	StdSchedulerProc *pMessageProc = nullptr;
	for (i = 0u; i < procs.size(); i++)
	{
		auto proc = procs[i];
		if ( (hEvent = proc->GetEvent()) )
		{
			if (hEvent == STDSCHEDULER_EVENT_MESSAGE)
				pMessageProc = proc;
			else
			{
				eventHandles[iEventCnt] = hEvent;
				eventProcs[iEventCnt] = proc;
				iEventCnt++;
			}
		}
	}

	// Wait for something to happen
	DWORD ret; DWORD dwMsec = iTimeout < 0 ? INFINITE : iTimeout;
	if (pMessageProc)
		ret = MsgWaitForMultipleObjects(iEventCnt, eventHandles.data(), false, dwMsec, QS_ALLINPUT);
	else
		ret = WaitForMultipleObjects(iEventCnt, eventHandles.data(), false, dwMsec);

	bool fSuccess = true;

	// Event?
	std::vector<StdSchedulerProc *> executedEventProcs;
	if (ret != WAIT_TIMEOUT)
	{
		// Which event?
		int iEventNr = ret - WAIT_OBJECT_0;

		// Execute the signaled process
		StdSchedulerProc *pProc = iEventNr < iEventCnt ? eventProcs[iEventNr] : pMessageProc;
		executedEventProcs.push_back(pProc);
		if (!pProc->Execute(0))
		{
			OnError(pProc);
			fSuccess = false;
		}

		// WaitForMultipleObjects only reports the first signalled event. Also
		// execute the processes whose events are signalled after it: an event
		// that stays signalled (the game timer with --unthrottled) would
		// otherwise starve all processes added later, e.g. the HTTP client of
		// --join, which then never got its reply.
		for (int j = iEventNr + 1; j < iEventCnt; j++)
		{
			StdSchedulerProc *proc = eventProcs[j];
			// The procedures executed so far may have removed this one.
			if (std::find(procs.begin(), procs.end(), proc) == procs.end())
				continue;
			if (proc->IsSignaled())
			{
				executedEventProcs.push_back(proc);
				if (!proc->Execute(0))
				{
					OnError(proc);
					fSuccess = false;
				}
			}
		}
	}

	// Execute all processes with timeout
	// Iterate over the index because procedures may be added or removed during execution
	// (If they are removed, we skip one execution, which doesn't really matter in practice)
	auto tNow = C4TimeMilliseconds::Now();
	for (size_t i_proc = 0u; i_proc < procs.size(); ++i_proc)
	{
		StdSchedulerProc *proc = procs[i_proc];
		if (std::find(executedEventProcs.begin(), executedEventProcs.end(), proc) != executedEventProcs.end())
			continue;
		auto tProcTick = proc->GetNextTick(tNow);
		if (tProcTick <= tNow)
			if (!proc->Execute(0))
			{
				OnError(proc);
				fSuccess = false;
			}
	}
	return fSuccess;
}

/* CStdMultimediaTimerProc */

int CStdMultimediaTimerProc::iTimePeriod = 0;

CStdMultimediaTimerProc::CStdMultimediaTimerProc(uint32_t iDelay) :
		uCriticalTimerDelay(28),
		idCriticalTimer(0),
		uCriticalTimerResolution(1),
		Event(true)
{

	if (!iTimePeriod)
	{
		// Get resolution caps
		TIMECAPS tc;
		timeGetDevCaps(&tc, sizeof(tc));
		// Establish minimum resolution
		uCriticalTimerResolution = Clamp(uCriticalTimerResolution, tc.wPeriodMin, tc.wPeriodMax);
		timeBeginPeriod(uCriticalTimerResolution);
	}
	iTimePeriod++;

	SetDelay(iDelay);

}

CStdMultimediaTimerProc::~CStdMultimediaTimerProc()
{
	if (idCriticalTimer)
	{
		timeKillEvent(idCriticalTimer);
		idCriticalTimer = 0;
	}
	// The constructor always begins a period, even if no timer is running (delay 0)
	iTimePeriod--;
	if (!iTimePeriod)
		timeEndPeriod(uCriticalTimerResolution);
}

void CStdMultimediaTimerProc::SetDelay(uint32_t iDelay)
{

	// Kill old timer (of any)
	if (idCriticalTimer)
		timeKillEvent(idCriticalTimer);

	// Set new delay
	uCriticalTimerDelay = iDelay;

	// timeSetEvent rejects a delay of 0 (--unthrottled): keep the event
	// signalled instead, so the timer fires on every scheduler cycle
	if (!uCriticalTimerDelay)
	{
		idCriticalTimer = 0;
		Event.Set();
		return;
	}

	// Set critical timer
	idCriticalTimer=timeSetEvent(
	                  uCriticalTimerDelay,uCriticalTimerResolution,
	                  (LPTIMECALLBACK) Event.GetEvent(),0,TIME_PERIODIC | TIME_CALLBACK_EVENT_SET);

	if(idCriticalTimer == 0)
		DebugLogF("Creating Critical Timer failed: %d", GetLastError());
}

void StdScheduler::Added(StdSchedulerProc *pProc)
{
	if (procs.size() > eventProcs.size())
	{
		eventProcs.resize(procs.size());
		eventHandles.resize(procs.size()+1);
	}
}

void StdScheduler::Removing(StdSchedulerProc *pProc)
{
}

void StdScheduler::Changed(StdSchedulerProc* pProc)
{
}

void StdScheduler::StartOnCurrentThread()
{
}

bool CStdMultimediaTimerProc::CheckAndReset()
{
	if (!Check()) return false;
	if (uCriticalTimerDelay) Event.Reset();
	return true;
}
#endif
