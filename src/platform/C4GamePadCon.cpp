/*
 * OpenClonk, http://www.openclonk.org
 *
 * Copyright (c) 1998-2000, Matthes Bender
 * Copyright (c) 2001-2009, RedWolf Design GmbH, http://www.clonk.de/
 * Copyright (c) 2010-2016, The OpenClonk Team and contributors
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

/* Gamepad control */

#include "C4Include.h"
#include "game/C4Game.h"
#include "C4ForbidLibraryCompilation.h"
#include "platform/C4GamePadCon.h"

#include "game/C4Application.h"
#include "object/C4ObjectCom.h"

#if defined(HAVE_SDL) && !defined(USE_CONSOLE)

#include <SDL3/SDL.h>

C4GamePadControl::C4GamePadControl()
{
	// SDL will only report events when the window has focus, so set
	// this hint as we don't have a window
	SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");

	if (!SDL_InitSubSystem(SDL_INIT_GAMEPAD | SDL_INIT_EVENTS))
		LogF("SDL_InitSubSystem(SDL_INIT_GAMEPAD): %s", SDL_GetError());
	SDL_SetGamepadEventsEnabled(true);
	if (!GetGamePadCount()) Log("No Gamepad found");
}

C4GamePadControl::~C4GamePadControl()
{
	// All gamepads have to be released before quitting SDL.
	Gamepads.clear();
	SDL_QuitSubSystem(SDL_INIT_GAMEPAD | SDL_INIT_EVENTS);
}

void C4GamePadControl::Execute()
{
	DoRepeatInput();
#ifdef USE_SDL_MAINLOOP
	if (!C4Application::Instance().isEditor) return;
#endif
	SDL_Event event;
	while (SDL_PollEvent(&event))
	{
		switch (event.type)
		{
		case SDL_EVENT_GAMEPAD_AXIS_MOTION:
		case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
		case SDL_EVENT_GAMEPAD_BUTTON_UP:
			FeedEvent(event, FEED_BUTTONS);
			break;
		case SDL_EVENT_JOYSTICK_ADDED:
		case SDL_EVENT_GAMEPAD_ADDED:
		case SDL_EVENT_GAMEPAD_REMOVED:
			CheckGamePad(event);
			break;
		}
	}
}

namespace
{
	const int deadZone = 16000;
	const uint32_t repeatInitialDelayMs = 350;
	const uint32_t repeatIntervalMs = 110;

	inline bool isDpadButton(uint8_t button)
	{
		C4KeyCode code = KEY_CONTROLLER_Button(button);
		return code == KEY_CONTROLLER_ButtonDpadUp
			|| code == KEY_CONTROLLER_ButtonDpadDown
			|| code == KEY_CONTROLLER_ButtonDpadLeft
			|| code == KEY_CONTROLLER_ButtonDpadRight;
	}

	// Axis strength uses the full signed 16 bit integer range. As we're
	// splitting axes in left/right and up/down, it's preferable to have
	// symmetrical ranges [0, 2^15 - 1] in both directions.
	inline int32_t abs_strength(int32_t strength)
	{
		return strength >= 0 ? strength : -(strength + 1);
	}
}

void C4GamePadControl::DoRepeatInput()
{
	const C4TimeMilliseconds now = C4TimeMilliseconds::Now();
	std::vector<std::pair<SDL_JoystickID, C4KeyCode>> due;
	auto collect = [&](std::map<std::pair<SDL_JoystickID, C4KeyCode>, C4TimeMilliseconds> &held)
	{
		for (auto &entry : held)
		{
			if (now >= entry.second)
			{
				due.push_back(entry.first);
				entry.second = now + repeatIntervalMs;
			}
		}
	};
	collect(PressedAxis);
	collect(PressedDpad);
	for (const auto &item : due)
	{
		C4Game::Active().DoKeyboardInput(
		  C4KeyCodeEx(item.second, KEYS_None, true, static_cast<int32_t>(item.first)),
		  KEYEV_Down, nullptr, false, -1);
	}
}

// SDL 3 numbers gamepad buttons and axes like the SDL 2 game controller API
// did (south/A = 0, ..., left x axis = 0, ...), which the KEY_CONTROLLER_*
// codes and saved control settings rely on.
void C4GamePadControl::FeedEvent(const SDL_Event& event, int feed)
{
	switch (event.type)
	{
	case SDL_EVENT_GAMEPAD_AXIS_MOTION:
	{
		C4KeyCode minCode = KEY_Gamepad(KEY_CONTROLLER_Axis(event.gaxis.axis, false));
		C4KeyCode maxCode = KEY_Gamepad(KEY_CONTROLLER_Axis(event.gaxis.axis, true));
		int32_t value = abs_strength(event.gaxis.value);
		SDL_JoystickID which = event.gaxis.which;
		C4KeyCode keyCode = event.gaxis.value >= 0 ? maxCode : minCode;
		C4KeyCode oppositeCode = event.gaxis.value >= 0 ? minCode : maxCode;

		auto doInput = [&](C4KeyCode code, C4KeyEventType eventType, int32_t strength)
		{
			C4Game::Active().DoKeyboardInput(
			  C4KeyCodeEx(code, KEYS_None, false, static_cast<int32_t>(which)),
			  eventType, nullptr, false, strength);
		};

		if (feed & FEED_BUTTONS)
		{
			// Also emulate button presses.
			// If the axis crossed zero from the opposite direction in one event,
			// release that direction first so it does not stay stuck.
			if (PressedAxis.erase({which, oppositeCode}) > 0)
			{
				doInput(oppositeCode, KEYEV_Up, -1);
			}
			if (PressedAxis.count({which, keyCode}) && value <= deadZone)
			{
				PressedAxis.erase({which, keyCode});
				doInput(keyCode, KEYEV_Up, -1);
			}
			else if (!PressedAxis.count({which, keyCode}) && value > deadZone)
			{
				PressedAxis[{which, keyCode}] = C4TimeMilliseconds::Now() + repeatInitialDelayMs;
				doInput(keyCode, KEYEV_Down, -1);
			}
			AxisEvents[{which, event.gaxis.axis}] = event;
		}
		if (feed & FEED_MOVED)
			doInput(keyCode, KEYEV_Moved, value);

		break;
	}
	case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
		if (feed & FEED_BUTTONS)
		{
			C4KeyCode keyCode = KEY_Gamepad(KEY_CONTROLLER_Button(event.gbutton.button));
			if (isDpadButton(event.gbutton.button))
				PressedDpad[{event.gbutton.which, keyCode}] = C4TimeMilliseconds::Now() + repeatInitialDelayMs;
			C4Game::Active().DoKeyboardInput(
			  C4KeyCodeEx(keyCode, KEYS_None, false, static_cast<int32_t>(event.gbutton.which)),
			  KEYEV_Down);
		}
		break;
	case SDL_EVENT_GAMEPAD_BUTTON_UP:
		if (feed & FEED_BUTTONS)
		{
			C4KeyCode keyCode = KEY_Gamepad(KEY_CONTROLLER_Button(event.gbutton.button));
			if (isDpadButton(event.gbutton.button))
				PressedDpad.erase({event.gbutton.which, keyCode});
			C4Game::Active().DoKeyboardInput(
			  C4KeyCodeEx(keyCode, KEYS_None, false, static_cast<int32_t>(event.gbutton.which)),
			  KEYEV_Up);
		}
		break;
	}
}

void C4GamePadControl::CheckGamePad(const SDL_Event& e)
{
	switch (e.type)
	{
	case SDL_EVENT_JOYSTICK_ADDED:
		// Report that an unsupported joystick device has been detected, to help with controller issues.
		if (!SDL_IsGamepad(e.jdevice.which))
			LogF("Gamepad %s isn't supported.", SDL_GetJoystickNameForID(e.jdevice.which));
		break;
	case SDL_EVENT_GAMEPAD_ADDED:
	{
		auto device = std::make_shared<C4GamePadOpener>(e.gdevice.which);
		if (!device->IsAttached()) break;
		Gamepads[device->GetID()] = device;
		LogF("Gamepad #%d connected: %s", device->GetID(), SDL_GetGamepadName(device->controller));
		break;
	}
	case SDL_EVENT_GAMEPAD_REMOVED:
	{
		SDL_JoystickID which = e.gdevice.which;
		LogF("Gamepad #%d disconnected.", static_cast<int>(which));
		// Release any axes currently held by this gamepad so controls don't stay stuck.
		for (auto it = PressedAxis.begin(); it != PressedAxis.end(); )
		{
			if (it->first.first == which)
			{
				C4KeyCode code = it->first.second;
				it = PressedAxis.erase(it);
				C4Game::Active().DoKeyboardInput(
				  C4KeyCodeEx(code, KEYS_None, false, static_cast<int32_t>(which)),
				  KEYEV_Up, nullptr, false, -1);
			}
			else
			{
				++it;
			}
		}
		for (auto it = PressedDpad.begin(); it != PressedDpad.end(); )
		{
			if (it->first.first == which)
				it = PressedDpad.erase(it);
			else
				++it;
		}
		for (auto it = AxisEvents.begin(); it != AxisEvents.end(); )
		{
			if (it->first.first == which)
				it = AxisEvents.erase(it);
			else
				++it;
		}
		Gamepads.erase(static_cast<int32_t>(which));
		break;
	}
	}
}

void C4GamePadControl::DoAxisInput()
{
	auto events = std::move(AxisEvents);
	AxisEvents.clear();
	for (auto const &e : events)
	{
		FeedEvent(e.second, FEED_MOVED);
	}
}

int C4GamePadControl::GetGamePadCount()
{
	int count = 0;
	SDL_JoystickID *gamepads = SDL_GetGamepads(&count);
	SDL_free(gamepads);
	return count;
}

std::shared_ptr<C4GamePadOpener> C4GamePadControl::GetGamePad(int gamepad)
{
	if (gamepad >= 0)
		for (const auto& p : Gamepads)
			if (gamepad-- == 0)
				return p.second;
	return nullptr;
}

std::shared_ptr<C4GamePadOpener> C4GamePadControl::GetGamePadByID(int32_t id)
{
	auto it = Gamepads.find(id);
	if (it != Gamepads.end())
		return it->second;
	return nullptr;
}

std::shared_ptr<C4GamePadOpener> C4GamePadControl::GetAvailableGamePad()
{
	for (const auto& p : Gamepads)
		if (p.second->GetPlayer() < 0)
			return p.second;
	return nullptr;
}

C4GamePadOpener::C4GamePadOpener(int32_t instance_id)
{
	controller = SDL_OpenGamepad(instance_id);
	if (!controller)
	{
		LogF("Gamepad %d not available: %s", static_cast<int>(instance_id), SDL_GetError());
		return;
	}
	if (!SDL_GetBooleanProperty(SDL_GetGamepadProperties(controller), SDL_PROP_GAMEPAD_CAP_RUMBLE_BOOLEAN, false))
		LogF("Gamepad #%d %s does not support rumbling.", static_cast<int>(instance_id), SDL_GetGamepadName(controller));
}

C4GamePadOpener::~C4GamePadOpener()
{
	if (controller) SDL_CloseGamepad(controller);
}

int32_t C4GamePadOpener::GetID()
{
	return controller ? SDL_GetGamepadID(controller) : -1;
}

bool C4GamePadOpener::IsAttached()
{
	return controller && SDL_GamepadConnected(controller);
}

void C4GamePadOpener::PlayRumble(float strength, uint32_t length)
{
	if (!controller) return;
	Uint16 intensity = static_cast<Uint16>(Clamp(strength, 0.0f, 1.0f) * 0xFFFF);
	SDL_RumbleGamepad(controller, intensity, intensity, length);
}

void C4GamePadOpener::StopRumble()
{
	if (controller) SDL_RumbleGamepad(controller, 0, 0, 0);
}

#else

// Dedicated server and everything else with neither Win32 nor SDL.

C4GamePadControl::C4GamePadControl() { Log("WARNING: Engine without Gamepad support"); }
C4GamePadControl::~C4GamePadControl() = default;
void C4GamePadControl::Execute() { }
void C4GamePadControl::DoAxisInput() { }
int C4GamePadControl::GetGamePadCount() { return 0; }
std::shared_ptr<C4GamePadOpener> C4GamePadControl::GetGamePad(int gamepad) { return nullptr; }
std::shared_ptr<C4GamePadOpener> C4GamePadControl::GetGamePadByID(int32_t id) { return nullptr; }
std::shared_ptr<C4GamePadOpener> C4GamePadControl::GetAvailableGamePad() { return nullptr; }

C4GamePadOpener::C4GamePadOpener(int32_t instance_id) { }
C4GamePadOpener::~C4GamePadOpener() = default;
int32_t C4GamePadOpener::GetID() { return -1; }
bool C4GamePadOpener::IsAttached() { return false; }
void C4GamePadOpener::PlayRumble(float strength, uint32_t length) { }
void C4GamePadOpener::StopRumble() { }

#endif
