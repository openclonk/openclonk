/*
 * OpenClonk, http://www.openclonk.org
 *
 * Copyright (c) 2026, The OpenClonk Team and contributors
 *
 * Distributed under the terms of the ISC license; see accompanying file
 * "COPYING" for details.
 */

#include "C4Include.h"
#include "platform/C4KeyCodes.h"
#include "platform/C4RawMouse.h"

#if defined(_WIN32) && !defined(USE_CONSOLE)

#include "game/C4Application.h"
#include "game/C4FullScreen.h"
#include "game/C4MultiMouse.h"
#include "gui/C4MouseControl.h"

#include <SDL3/SDL.h>
#include <optional>
#include <utility>
#include <cfgmgr32.h>
#include <initguid.h>
#include <devpkey.h>

namespace
{
constexpr USHORT desktop_usage_page = 1;
constexpr USHORT mouse_usage = 2;
constexpr UINT raw_input_error = UINT(-1);

std::wstring DevicePath(HANDLE device)
{
	UINT length = 0;
	if (GetRawInputDeviceInfoW(device, RIDI_DEVICENAME, nullptr, &length) == raw_input_error || !length)
		return {};
	std::wstring path(length, L'\0');
	if (GetRawInputDeviceInfoW(device, RIDI_DEVICENAME, path.data(), &length) == raw_input_error)
		return {};
	return path;
}

std::string MouseDeviceId(const std::wstring &path)
{
	// FNV-1a of the device interface path. The profile needn't contain the
	// path itself, and case changes in Windows' path don't affect the ID.
	uint64_t hash = 14695981039346656037ull;
	for (auto value : path)
	{
		if (!value) break;
		if (value >= L'A' && value <= L'Z') value += L'a' - L'A';
		hash = (hash ^ value) * 1099511628211ull;
	}
	return FormatString("win32-%016llx", static_cast<unsigned long long>(hash));
}

std::optional<DEVINST> DeviceParent(const std::wstring &path)
{
	wchar_t instance[MAX_DEVICE_ID_LEN]{};
	ULONG length = sizeof(instance);
	DEVPROPTYPE type = 0;
	if (CM_Get_Device_Interface_PropertyW(path.c_str(), &DEVPKEY_Device_InstanceId, &type,
	                                      reinterpret_cast<PBYTE>(instance), &length, 0) != CR_SUCCESS
	    || type != DEVPROP_TYPE_STRING)
		return std::nullopt;
	DEVINST device, parent;
	if (CM_Locate_DevNodeW(&device, instance, CM_LOCATE_DEVNODE_NORMAL) != CR_SUCCESS
	    || CM_Get_Parent(&parent, device, 0) != CR_SUCCESS)
		return std::nullopt;
	return parent;
}

bool IsPrecisionTouchpad(const RAWINPUTDEVICELIST &device)
{
	if (device.dwType != RIM_TYPEHID) return false;
	RID_DEVICE_INFO info{};
	info.cbSize = sizeof(info);
	UINT size = sizeof(info);
	return GetRawInputDeviceInfoW(device.hDevice, RIDI_DEVICEINFO, &info, &size) != raw_input_error
	       && info.hid.usUsagePage == 0x0d && info.hid.usUsage == 0x05; // HID Digitizers / Touch Pad
}

class WindowsRawMouse final : public C4RawMouse
{
public:
	WindowsRawMouse(C4MultiMouse &session, HWND window) : session(session), window(window) {}

	bool Start()
	{
		UINT count = 0;
		GetRegisteredRawInputDevices(nullptr, &count, sizeof(RAWINPUTDEVICE));
		if (count)
		{
			std::vector<RAWINPUTDEVICE> devices(count);
			const UINT received = GetRegisteredRawInputDevices(devices.data(), &count, sizeof(RAWINPUTDEVICE));
			if (received != raw_input_error)
				for (UINT i = 0; i < received; ++i)
					if (devices[i].usUsagePage == desktop_usage_page && devices[i].usUsage == mouse_usage)
						previous_registration = devices[i];
		}
		const RAWINPUTDEVICE registration{desktop_usage_page, mouse_usage, RIDEV_DEVNOTIFY, window};
		if (!RegisterRawInputDevices(&registration, 1, sizeof(registration)))
		{
			LogF("Cannot register raw mouse input (Windows error %lu)", static_cast<unsigned long>(GetLastError()));
			return false;
		}
		SDL_SetWindowsMessageHook(&HandleMessage, this);
		return started = true;
	}

	~WindowsRawMouse() override
	{
		if (!started) return;
		SDL_SetWindowsMessageHook(nullptr, nullptr);
		const auto registration = previous_registration.value_or(
			RAWINPUTDEVICE{desktop_usage_page, mouse_usage, RIDEV_REMOVE, nullptr});
		RegisterRawInputDevices(&registration, 1, sizeof(registration));
	}

	bool HasFocus() const override { return GetForegroundWindow() == window; }

	void Poll() override
	{
		if (refresh_devices) refresh_devices = !RefreshDevices();
		// SDL dispatches its focus and menu events before we route these packets.
		packets.swap(dispatching);
		for (const auto &packet : dispatching) Dispatch(packet);
		dispatching.clear();
	}

private:
	struct Packet
	{
		C4MultiMouse::DeviceHandle handle;
		RAWMOUSE mouse;
		uint32_t modifiers;
	};

	C4MultiMouse &session;
	HWND window;
	std::optional<RAWINPUTDEVICE> previous_registration;
	std::optional<C4MultiMouse::DeviceHandle> touchpad;
	std::vector<Packet> packets;
	std::vector<Packet> dispatching;
	bool started{false};
	bool refresh_devices{true};

	bool RefreshDevices()
	{
		UINT count = 0;
		if (GetRawInputDeviceList(nullptr, &count, sizeof(RAWINPUTDEVICELIST)) == raw_input_error)
			return false;
		std::vector<RAWINPUTDEVICELIST> devices(count);
		const UINT received = count ? GetRawInputDeviceList(devices.data(), &count, sizeof(RAWINPUTDEVICELIST)) : 0;
		// Keep existing assignments and try again if devices changed during enumeration.
		if (received == raw_input_error) return false;
		devices.resize(received);

		// Windows can report touchpad mouse packets with a null device handle.
		// Use the first precision touchpad's mouse collection if it has one,
		// so both packet forms drive the same cursor and retain its saved ID.
		const auto digitizer = std::ranges::find_if(devices, IsPrecisionTouchpad);
		const auto pad_path = digitizer == devices.end() ? std::wstring{} : DevicePath(digitizer->hDevice);
		const auto pad_parent = pad_path.empty() ? std::nullopt : DeviceParent(pad_path);
		touchpad.reset();
		C4MultiMouse::DeviceList attached;
		for (const auto &device : devices)
		{
			if (device.dwType != RIM_TYPEMOUSE) continue;
			const auto path = DevicePath(device.hDevice);
			if (path.empty() || !path.front()) continue;
			const auto handle = reinterpret_cast<C4MultiMouse::DeviceHandle>(device.hDevice);
			attached.emplace(handle, MouseDeviceId(path));
			if (!touchpad && pad_parent && DeviceParent(path) == pad_parent) touchpad = handle;
		}
		if (!touchpad && !pad_path.empty() && pad_path.front())
		{
			touchpad = 0;
			attached.emplace(*touchpad, MouseDeviceId(pad_path));
		}
		LogF("Raw mouse input: %u pointing devices%s", static_cast<unsigned>(attached.size()),
		     touchpad ? ", including a precision touchpad" : "");
		session.UpdateDevices(attached);
		return true;
	}

	static bool SDLCALL HandleMessage(void *userdata, MSG *message)
	{
		auto &self = *static_cast<WindowsRawMouse *>(userdata);
		if (message->hwnd != self.window) return true;
		if (message->message == WM_INPUT_DEVICE_CHANGE)
		{
			self.refresh_devices = true;
			return true;
		}
		if (message->message != WM_INPUT) return true;
		RAWINPUT input{};
		UINT size = sizeof(input);
		const UINT read = GetRawInputData(reinterpret_cast<HRAWINPUT>(message->lParam),
		                                 RID_INPUT, &input, &size, sizeof(RAWINPUTHEADER));
		if (read == raw_input_error || input.header.dwType != RIM_TYPEMOUSE) return true;
		if (self.HasFocus() && self.session.UsesRawInput())
		{
			uint32_t modifiers = 0;
			if (GetKeyState(VK_SHIFT) < 0) modifiers |= MK_SHIFT;
			if (GetKeyState(VK_CONTROL) < 0) modifiers |= MK_CONTROL;
			if (GetKeyState(VK_MENU) < 0) modifiers |= MK_ALT;
			self.packets.push_back({reinterpret_cast<C4MultiMouse::DeviceHandle>(input.header.hDevice),
			                        input.data.mouse, modifiers});
		}
		// Foreground WM_INPUT needs default processing to release the OS packet.
		DefWindowProcW(message->hwnd, message->message, message->wParam, message->lParam);
		return false;
	}

	void Dispatch(const Packet &packet)
	{
		if (!packet.handle && !touchpad) return;
		const auto handle = packet.handle ? packet.handle : *touchpad;
		const auto &mouse = packet.mouse;
		if (mouse.usFlags & MOUSE_MOVE_ABSOLUTE)
		{
			const bool virtual_desktop = mouse.usFlags & MOUSE_VIRTUAL_DESKTOP;
			const int32_t left = virtual_desktop ? GetSystemMetrics(SM_XVIRTUALSCREEN) : 0;
			const int32_t top = virtual_desktop ? GetSystemMetrics(SM_YVIRTUALSCREEN) : 0;
			const int32_t width = GetSystemMetrics(virtual_desktop ? SM_CXVIRTUALSCREEN : SM_CXSCREEN);
			const int32_t height = GetSystemMetrics(virtual_desktop ? SM_CYVIRTUALSCREEN : SM_CYSCREEN);
			POINT point{left + MulDiv(mouse.lLastX, width, 65535), top + MulDiv(mouse.lLastY, height, 65535)};
			if (ScreenToClient(window, &point))
				session.Input(handle, point.x, point.y, true, C4MC_Button_None, packet.modifiers);
		}
		else if (mouse.lLastX || mouse.lLastY)
		{
			session.Input(handle, mouse.lLastX, mouse.lLastY, false, C4MC_Button_None, packet.modifiers);
		}

		static constexpr std::pair<USHORT, int32_t> buttons[] = {
			{RI_MOUSE_LEFT_BUTTON_DOWN, C4MC_Button_LeftDown}, {RI_MOUSE_LEFT_BUTTON_UP, C4MC_Button_LeftUp},
			{RI_MOUSE_RIGHT_BUTTON_DOWN, C4MC_Button_RightDown}, {RI_MOUSE_RIGHT_BUTTON_UP, C4MC_Button_RightUp},
			{RI_MOUSE_MIDDLE_BUTTON_DOWN, C4MC_Button_MiddleDown}, {RI_MOUSE_MIDDLE_BUTTON_UP, C4MC_Button_MiddleUp},
			{RI_MOUSE_BUTTON_4_DOWN, C4MC_Button_X1Down}, {RI_MOUSE_BUTTON_4_UP, C4MC_Button_X1Up},
			{RI_MOUSE_BUTTON_5_DOWN, C4MC_Button_X2Down}, {RI_MOUSE_BUTTON_5_UP, C4MC_Button_X2Up},
		};
		for (const auto &[flag, button] : buttons)
			if (mouse.usButtonFlags & flag) session.Input(handle, 0, 0, false, button, packet.modifiers);
		if (mouse.usButtonFlags & RI_MOUSE_WHEEL)
		{
			const auto amount = static_cast<int16_t>(mouse.usButtonData) * 32 / WHEEL_DELTA;
			if (amount)
				session.Input(handle, 0, 0, false, C4MC_Button_Wheel,
				              packet.modifiers | (uint32_t(amount) << 16));
		}
	}
};
}

std::unique_ptr<C4RawMouse> C4RawMouse::Create(C4MultiMouse &session)
{
	const auto *window = &C4Application::Instance().FullScreen;
	if (!window->window) return {};
	auto handle = static_cast<HWND>(SDL_GetPointerProperty(
		SDL_GetWindowProperties(window->window), SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr));
	if (!handle) return {};
	auto backend = std::make_unique<WindowsRawMouse>(session, handle);
	if (!backend->Start()) return {};
	return backend;
}

#else

std::unique_ptr<C4RawMouse> C4RawMouse::Create(C4MultiMouse &)
{
	return {};
}

#endif
