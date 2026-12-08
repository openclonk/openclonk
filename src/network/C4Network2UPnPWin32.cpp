/*
 * OpenClonk, http://www.openclonk.org
 *
 * Copyright (c) 2012-2016, The OpenClonk Team and contributors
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
/* Win32 implementation of a UPnP port mapper */

#include "C4Include.h"
#include "c4group/C4Language.h"
#include "game/C4Application.h"
#include "platform/C4windowswrapper.h"
#include "network/C4Network2UPnP.h"
#include "C4Version.h"

#include <ws2tcpip.h>

#ifdef __GNUC__
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wnon-virtual-dtor"
#pragma GCC diagnostic ignored "-Wredundant-decls"
#pragma GCC diagnostic ignored "-Wunknown-pragmas"
#endif
#include <natupnp.h>
#ifdef __GNUC__
#pragma GCC diagnostic pop
#endif

#include <chrono>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>

#if defined(__MINGW32__) || defined(__MINGW64__)
// MinGW doesn't usually have these
extern "C" const CLSID CLSID_UPnPNAT = { 0xAE1E00AA, 0x3FD5, 0x403C, { 0x8A, 0x27, 0x2B, 0xBD, 0xC3, 0x0C, 0xD0, 0xE1 } };
extern "C" const IID IID_IUPnPNAT = { 0xB171C812, 0xCC76, 0x485A, { 0x94, 0xD8, 0xB6, 0xB3, 0xA2, 0x79, 0x4E, 0x99 } };
#endif

namespace
{
	struct BstrGuard
	{
		BSTR value{nullptr};
		explicit BstrGuard(const wchar_t *str = nullptr) : value(str ? ::SysAllocString(str) : nullptr) {}
		~BstrGuard() { if (value) ::SysFreeString(value); }
		BstrGuard(const BstrGuard &) = delete;
		BstrGuard &operator=(const BstrGuard &) = delete;
		operator BSTR() const { return value; }
		BSTR *operator&() { return &value; }
	};

	template<class T> inline void SafeRelease(T* &t)
	{
		if (t) t->Release();
		t = nullptr;
	}

	std::string GetLocalIPv4Address()
	{
		char hostname[256];
		if (gethostname(hostname, sizeof(hostname)) != 0)
			return {};

		addrinfo hints{};
		hints.ai_family = AF_INET;
		hints.ai_socktype = SOCK_STREAM;
		addrinfo *result = nullptr;
		if (getaddrinfo(hostname, nullptr, &hints, &result) != 0 || !result)
			return {};

		char ip[INET_ADDRSTRLEN]{};
		auto *sin = reinterpret_cast<const sockaddr_in *>(result->ai_addr);
		const char *ok = inet_ntop(AF_INET, &sin->sin_addr, ip, sizeof(ip));
		freeaddrinfo(result);
		return ok ? std::string(ip) : std::string();
	}
}

class C4Network2UPnPP
{
public:
	C4Network2UPnPP()
	{
		upnp_hint = LoadResStr("IDS_MSG_UPNPHINT");
		worker = std::thread(&C4Network2UPnPP::WorkerMain, this);
	}

	~C4Network2UPnPP()
	{
		{
			std::lock_guard<std::mutex> lock(mtx);
			stop = true;
		}
		cv.notify_all();
		if (worker.joinable())
			worker.join();
	}

	void AddMapping(C4Network2IOProtocol protocol, uint16_t intport, uint16_t extport)
	{
		{
			std::lock_guard<std::mutex> lock(mtx);
			if (stop) return;
			tasks.push_back(Task{Task::Kind::Add, protocol, intport, extport});
		}
		cv.notify_one();
	}

	void ClearMappings()
	{
		{
			std::lock_guard<std::mutex> lock(mtx);
			if (stop) return;
			tasks.push_back(Task{Task::Kind::Clear, P_NONE, 0, 0});
		}
		cv.notify_one();
	}

private:
	struct Task
	{
		enum class Kind { Add, Clear } kind;
		C4Network2IOProtocol protocol;
		uint16_t intport;
		uint16_t extport;
	};

	std::string upnp_hint;
	std::mutex mtx;
	std::condition_variable cv;
	std::deque<Task> tasks;
	bool stop{false};
	std::thread worker;

	// Owned exclusively by the worker STA thread
	IStaticPortMappingCollection *mappings{nullptr};
	std::set<IStaticPortMapping *> added_mappings;

	void WorkerMain()
	{
		C4Application::Instance().InteractiveThread.ThreadLog("UPnP init...");
		if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)))
		{
			C4Application::Instance().InteractiveThread.ThreadLog("UPnP fail (no COM).");
			return;
		}

		IUPnPNAT *nat = nullptr;
		if (FAILED(CoCreateInstance(CLSID_UPnPNAT, nullptr, CLSCTX_INPROC_SERVER, IID_IUPnPNAT, reinterpret_cast<void **>(&nat))))
		{
			C4Application::Instance().InteractiveThread.ThreadLog("UPnP fail (no service).");
			CoUninitialize();
			return;
		}

		// Usually it doesn't work on the first try; give Windows time to query the IGD
		// without blocking the main thread, and exit immediately if stopped.
		for (int ctr = 0; ctr < 10; ++ctr)
		{
			if (SUCCEEDED(nat->get_StaticPortMappingCollection(&mappings)) && mappings)
			{
				C4Application::Instance().InteractiveThread.ThreadLog("UPnP: Got NAT port mapping table after %d tries", ctr + 1);
				break;
			}
			if (ctr == 2 && !upnp_hint.empty())
				C4Application::Instance().InteractiveThread.ThreadLog("%s", upnp_hint.c_str());

			std::unique_lock<std::mutex> lock(mtx);
			if (cv.wait_for(lock, std::chrono::seconds(1), [this] { return stop; }))
				break;
		}

		SafeRelease(nat);

		if (!mappings)
		{
			bool was_stopped = false;
			{
				std::lock_guard<std::mutex> lock(mtx);
				was_stopped = stop;
			}
			if (!was_stopped)
				C4Application::Instance().InteractiveThread.ThreadLog("UPnP fail (no mapping).");
			CoUninitialize();
			return;
		}

		for (;;)
		{
			Task task{};
			{
				std::unique_lock<std::mutex> lock(mtx);
				cv.wait(lock, [this] { return stop || !tasks.empty(); });
				if (stop)
					break;
				task = tasks.front();
				tasks.pop_front();
			}
			if (task.kind == Task::Kind::Add)
				DoAddMapping(task.protocol, task.intport, task.extport);
			else
				DoClearNatMappings();
		}

		DoClearNatMappings();
		SafeRelease(mappings);
		CoUninitialize();
	}

	void DoAddMapping(C4Network2IOProtocol protocol, uint16_t intport, uint16_t extport)
	{
		if (!mappings)
			return;
		const std::string local_ip = GetLocalIPv4Address();
		if (local_ip.empty())
			return;

		BstrGuard proto(protocol == P_TCP ? L"TCP" : L"UDP");
		BstrGuard description(ADDL(C4ENGINECAPTION));
		BstrGuard client(GetWideChar(local_ip.c_str()));
		IStaticPortMapping *mapping = nullptr;
		if (SUCCEEDED(mappings->Add(extport, proto, intport, client, VARIANT_TRUE, description, &mapping)) && mapping)
		{
			C4Application::Instance().InteractiveThread.ThreadLog("UPnP: Successfully opened port %d->%s:%d (%s)", extport, local_ip.c_str(), intport, protocol == P_TCP ? "TCP" : "UDP");
			added_mappings.insert(mapping);
		}
	}

	void DoClearNatMappings()
	{
		if (!mappings)
			return;
		for (IStaticPortMapping *mapping : added_mappings)
		{
			BstrGuard proto;
			BstrGuard client;
			long intport = 0, extport = 0;
			mapping->get_ExternalPort(&extport);
			mapping->get_InternalPort(&intport);
			mapping->get_InternalClient(&client);
			mapping->get_Protocol(&proto);
			if (SUCCEEDED(mappings->Remove(extport, proto)))
				C4Application::Instance().InteractiveThread.ThreadLog("UPnP: Closed port %d->%s:%d (%s)", static_cast<int>(extport), WStrToString(client).c_str(), static_cast<int>(intport), WStrToString(proto).c_str());
			SafeRelease(mapping);
		}
		added_mappings.clear();
	}
};

C4Network2UPnP::C4Network2UPnP()
	: p(std::make_unique<C4Network2UPnPP>())
{
}

C4Network2UPnP::~C4Network2UPnP() = default;

void C4Network2UPnP::AddMapping(C4Network2IOProtocol protocol, uint16_t intport, uint16_t extport)
{
	p->AddMapping(protocol, intport, extport);
}

void C4Network2UPnP::ClearMappings()
{
	p->ClearMappings();
}
