/*
 * OpenClonk, http://www.openclonk.org
 *
 * Copyright (c) 2001-2009, RedWolf Design GmbH, http://www.clonk.de/
 * Copyright (c) 2011-2016, The OpenClonk Team and contributors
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
/* synchronization helper classes */

#ifndef INC_StdSync
#define INC_StdSync

#include <condition_variable>
#include <chrono>
#include <mutex>
#include <thread>

// Recursive critical section
class CStdCSec
{
public:
	CStdCSec() = default;
	virtual ~CStdCSec() = default;
	CStdCSec(const CStdCSec &) = delete;
	CStdCSec &operator=(const CStdCSec &) = delete;

protected:
	std::recursive_mutex mutex;

public:
	virtual void Enter() { mutex.lock(); }
	virtual void Leave() { mutex.unlock(); }
};

#ifdef _WIN32
#include "platform/C4windowswrapper.h"

// The Windows scheduler waits on the event handle together with other
// handles, so this has to stay a native event.
class CStdEvent
{
public:
	CStdEvent(bool fManualReset) { hEvent = CreateEvent(nullptr, fManualReset, false, nullptr); }
	~CStdEvent() { CloseHandle(hEvent); }
	CStdEvent(const CStdEvent &) = delete;
	CStdEvent &operator=(const CStdEvent &) = delete;

protected:
	HANDLE hEvent;

public:
	void Set() { SetEvent(hEvent); }
	void Reset() { ResetEvent(hEvent); }
	bool WaitFor(int iMillis) { return WaitForSingleObject(hEvent, iMillis) == WAIT_OBJECT_0; }

	HANDLE GetEvent() { return hEvent; }
};

#else
// Value to specify infinite wait.
#define INFINITE (~0u)

class CStdEvent
{
public:
	CStdEvent(bool fManualReset) : fManualReset(fManualReset) { }
	CStdEvent(const CStdEvent &) = delete;
	CStdEvent &operator=(const CStdEvent &) = delete;

protected:
	std::mutex mutex;
	std::condition_variable cond;
	bool fManualReset, fSet = false;

public:
	void Set()
	{
		{
			std::lock_guard<std::mutex> lock(mutex);
			fSet = true;
		}
		cond.notify_all();
	}
	void Reset()
	{
		std::lock_guard<std::mutex> lock(mutex);
		fSet = false;
	}
	bool WaitFor(unsigned int iMillis)
	{
		std::unique_lock<std::mutex> lock(mutex);
		auto is_set = [this] { return fSet; };
		if (iMillis == INFINITE)
			cond.wait(lock, is_set);
		else if (!cond.wait_for(lock, std::chrono::milliseconds(iMillis), is_set))
			return false;
		if (!fManualReset) fSet = false;
		return true;
	}
};
#endif // _WIN32

class CStdLock
{
public:
	CStdLock(CStdCSec *pSec) : sec(pSec)
	{ sec->Enter(); }
	~CStdLock()
	{ Clear(); }
	CStdLock(const CStdLock &) = delete;
	CStdLock &operator=(const CStdLock &) = delete;
	CStdLock(CStdLock &&other) noexcept : sec(other.sec)
	{ other.sec = nullptr; }
	CStdLock &operator=(CStdLock &&other) noexcept
	{
		if (this != &other)
		{
			Clear();
			sec = other.sec;
			other.sec = nullptr;
		}
		return *this;
	}

protected:
	CStdCSec *sec;

public:
	void Clear()
	{ if (sec) sec->Leave(); sec = nullptr; }
};

class CStdCSecExCallback
{
public:
	// is called with CSec exlusive locked!
	virtual void OnShareFree(class CStdCSecEx *pCSec) = 0;
	virtual ~CStdCSecExCallback() = default;
};

class CStdCSecEx : public CStdCSec
{
public:
	CStdCSecEx() = default;
	CStdCSecEx(CStdCSecExCallback *pCallb)
			: pCallbClass(pCallb)
	{ }
	~CStdCSecEx() override = default;

protected:
	// share counter
	size_t lShareCnt{0};
	// condition variable: exclusive access permitted
	std::condition_variable_any ShareFreeCond;
	// callback
	CStdCSecExCallback *pCallbClass{nullptr};

public:

	// (cycles forever if shared locked by calling thread!)
	void Enter() override
	{
		CStdCSec::Enter();
		ShareFreeCond.wait(mutex, [this] { return lShareCnt == 0; });
	}

	void Leave() override
	{
		CStdCSec::Leave();
		ShareFreeCond.notify_all();
	}

	void EnterShared()
	{
		CStdCSec::Enter();
		lShareCnt++;
		CStdCSec::Leave();
	}

	void LeaveShared()
	{
		CStdCSec::Enter();
		bool notify = false;
		if (!--lShareCnt)
		{
			if (pCallbClass)
				pCallbClass->OnShareFree(this);
			notify = true;
		}
		CStdCSec::Leave();
		if (notify)
			ShareFreeCond.notify_all();
	}
};

class CStdShareLock
{
public:
	CStdShareLock(CStdCSecEx *pSec) : sec(pSec)
	{ sec->EnterShared(); }
	~CStdShareLock()
	{ Clear(); }
	CStdShareLock(const CStdShareLock &) = delete;
	CStdShareLock &operator=(const CStdShareLock &) = delete;
	CStdShareLock(CStdShareLock &&other) noexcept : sec(other.sec)
	{ other.sec = nullptr; }
	CStdShareLock &operator=(CStdShareLock &&other) noexcept
	{
		if (this != &other)
		{
			Clear();
			sec = other.sec;
			other.sec = nullptr;
		}
		return *this;
	}

protected:
	CStdCSecEx *sec;

public:
	void Clear()
	{ if (sec) sec->LeaveShared(); sec = nullptr; }
};

/* Debug helper class: Set current thread in Set(); assert that it's still the same thread in Check(); */
class StdThreadCheck
{
#ifdef _DEBUG
	std::thread::id idThread;
public:
	StdThreadCheck() = default;

	inline void Set() { idThread = std::this_thread::get_id(); }
	inline void Check() { assert(idThread == std::this_thread::get_id()); }
#else
public:
	inline void Set() {}
	inline void Check() { }
#endif
};

#endif // INC_StdSync
