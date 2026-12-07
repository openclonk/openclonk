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
#include "C4ForbidLibraryCompilation.h"
#include "platform/C4GamePadCon.h"

#include "game/C4Game.h"

#if defined(HAVE_SDL) && !defined(USE_CONSOLE)

#include <SDL.h>

C4GamePadControl::C4GamePadControl()
{
	// The Win32 and Cocoa backends use SDL controllers without an SDL window.
#ifndef USE_SDL_MAINLOOP
	SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
#endif

	if (SDL_InitSubSystem(SDL_INIT_GAMECONTROLLER | SDL_INIT_EVENTS) != 0)
	{
		LogF("SDL_InitSubSystem(SDL_INIT_GAMECONTROLLER): %s", SDL_GetError());
		return;
	}
	controllersInitialized = true;
#ifndef OC_PLATFORM_WEB
	hapticsInitialized = SDL_InitSubSystem(SDL_INIT_HAPTIC) == 0;
#endif
	SDL_GameControllerEventState(SDL_ENABLE);
	const int joystickCount = SDL_NumJoysticks();
	for (int index = 0; index < joystickCount; ++index)
		if (SDL_IsGameController(index))
			AddGamePad(index);
	if (Gamepads.empty()) Log("No Gamepad found");
}

C4GamePadControl::~C4GamePadControl()
{
	// Players may still hold shared references to these devices.
	for (auto &gamepad : Gamepads)
		gamepad.second.device->Close();
	if (hapticsInitialized) SDL_QuitSubSystem(SDL_INIT_HAPTIC);
	if (controllersInitialized) SDL_QuitSubSystem(SDL_INIT_GAMECONTROLLER | SDL_INIT_EVENTS);
}

void C4GamePadControl::Execute()
{
#ifndef USE_SDL_MAINLOOP
	if (!controllersInitialized) return;
	// Native window backends pump only their own queues. Leave unrelated SDL
	// events queued. With SDL windows, C4AbstractApp owns the entire SDL queue.
	SDL_PumpEvents();
	SDL_Event event;
	while (SDL_PeepEvents(&event, 1, SDL_GETEVENT, SDL_JOYDEVICEADDED, SDL_JOYDEVICEADDED) == 1)
		CheckGamePad(event);
	while (SDL_PeepEvents(&event, 1, SDL_GETEVENT, SDL_CONTROLLERAXISMOTION, SDL_CONTROLLERDEVICEREMOVED) == 1)
	{
		switch (event.type)
		{
		case SDL_CONTROLLERAXISMOTION:
		case SDL_CONTROLLERBUTTONDOWN:
		case SDL_CONTROLLERBUTTONUP:
			FeedEvent(event);
			break;
		case SDL_CONTROLLERDEVICEADDED:
		case SDL_CONTROLLERDEVICEREMOVED:
			CheckGamePad(event);
			break;
		}
	}
#endif
}

namespace
{
	const int deadZone = 16000;

	// Axis strength uses the full signed 16 bit integer range. As we're
	// splitting axes in left/right and up/down, it's preferable to have
	// symmetrical ranges [0, 2^15 - 1] in both directions.
	inline int32_t abs_strength(int32_t strength)
	{
		return strength >= 0 ? strength : -(strength + 1);
	}

	void SendGamepadInput(SDL_JoystickID id, C4KeyCode key, C4KeyEventType event, int32_t strength = -1)
	{
		Game.DoKeyboardInput(C4KeyCodeEx(key, KEYS_None, false, id), event, nullptr, false, strength);
	}
}

void C4GamePadControl::FeedEvent(const SDL_Event& event)
{
	switch (event.type)
	{
	case SDL_CONTROLLERAXISMOTION:
	{
		const SDL_JoystickID id = event.caxis.which;
		auto gamepad = Gamepads.find(id);
		if (gamepad == Gamepads.end() || event.caxis.axis >= SDL_CONTROLLER_AXIS_MAX) break;

		auto &axes = gamepad->second.axes;
		const int32_t value = event.caxis.value;
		C4KeyCode released = KEY_Default, pressed = KEY_Default;
		for (bool positive : {false, true})
		{
			// SDL controller triggers only have a positive direction.
			if (!positive && event.caxis.axis >= SDL_CONTROLLER_AXIS_TRIGGERLEFT) continue;
			const C4KeyCode key = KEY_Gamepad(KEY_CONTROLLER_Axis(event.caxis.axis, positive));
			const int32_t strength = (positive == (value >= 0)) ? abs_strength(value) : 0;
			auto previous = axes.find(key);
			const int32_t oldStrength = previous == axes.end() ? 0 : previous->second.strength;
			if (oldStrength == strength) continue;
			axes[key] = {strength, true};
			if (oldStrength > deadZone && strength <= deadZone) released = key;
			if (oldStrength <= deadZone && strength > deadZone) pressed = key;
		}
		if (released != KEY_Default) SendGamepadInput(id, released, KEYEV_Up);
		if (pressed != KEY_Default && Gamepads.count(id)) SendGamepadInput(id, pressed, KEYEV_Down);
		break;
	}
	case SDL_CONTROLLERBUTTONDOWN:
	case SDL_CONTROLLERBUTTONUP:
	{
		const SDL_JoystickID id = event.cbutton.which;
		auto gamepad = Gamepads.find(id);
		if (gamepad == Gamepads.end() || event.cbutton.button > SDL_CONTROLLER_BUTTON_DPAD_RIGHT) break;
		const C4KeyCode key = KEY_Gamepad(KEY_CONTROLLER_Button(event.cbutton.button));
		auto &buttons = gamepad->second.pressedButtons;
		if (event.type == SDL_CONTROLLERBUTTONDOWN)
		{
			if (buttons.insert(key).second) SendGamepadInput(id, key, KEYEV_Down);
		}
		else if (buttons.erase(key))
		{
			SendGamepadInput(id, key, KEYEV_Up);
		}
		break;
	}
	}
}

void C4GamePadControl::AddGamePad(int deviceIndex)
{
	auto device = std::make_shared<C4GamePadOpener>(deviceIndex);
	const SDL_JoystickID id = device->GetID();
	if (id < 0 || Gamepads.count(id)) return;
	const char *name = SDL_JoystickNameForIndex(deviceIndex);
	Gamepads[id].device = std::move(device);
	LogF("Gamepad #%d connected: %s", id, name ? name : "unknown");
}

void C4GamePadControl::CheckGamePad(const SDL_Event& e)
{
	switch (e.type)
	{
	case SDL_JOYDEVICEADDED:
		// Report that an unsupported joystick device has been detected, to help with controller issues.
		if (const char *name = SDL_JoystickNameForIndex(e.jdevice.which))
			if (!SDL_IsGameController(e.jdevice.which))
				LogF("Gamepad %s isn't supported.", name);
		break;
	case SDL_CONTROLLERDEVICEADDED:
		AddGamePad(e.cdevice.which);
		break;
	case SDL_CONTROLLERDEVICEREMOVED:
	{
		const SDL_JoystickID id = e.cdevice.which;
		auto gamepad = Gamepads.find(id);
		if (gamepad == Gamepads.end()) break;
		auto state = std::move(gamepad->second);
		Gamepads.erase(gamepad);
		state.device->Close();
		for (auto key : state.pressedButtons)
			SendGamepadInput(id, key, KEYEV_Up);
		for (const auto &axis : state.axes)
		{
			if (axis.second.strength > deadZone) SendGamepadInput(id, axis.first, KEYEV_Up);
			SendGamepadInput(id, axis.first, KEYEV_Moved, 0);
		}
		LogF("Gamepad #%d disconnected.", id);
		break;
	}
	}
}

void C4GamePadControl::DoAxisInput()
{
	struct AxisUpdate
	{
		SDL_JoystickID id;
		C4KeyCode key;
		int32_t strength;
	};
	std::vector<AxisUpdate> updates;
	for (auto &gamepad : Gamepads)
	{
		auto &axes = gamepad.second.axes;
		for (auto axis = axes.begin(); axis != axes.end();)
		{
			auto &state = axis->second;
			if (state.pending) updates.push_back({gamepad.first, axis->first, state.strength});
			state.pending = false;
			if (state.strength == 0) axis = axes.erase(axis);
			else ++axis;
		}
	}
	// Input dispatch can pump events, so don't hold iterators across callbacks.
	for (const auto &update : updates)
		if (Gamepads.count(update.id))
			SendGamepadInput(update.id, update.key, KEYEV_Moved, update.strength);
}

int C4GamePadControl::GetGamePadCount()
{
	return static_cast<int>(Gamepads.size());
}

std::shared_ptr<C4GamePadOpener> C4GamePadControl::GetGamePad(int gamepad)
{
	if (gamepad >= 0)
		for (const auto& p : Gamepads)
			if (gamepad-- == 0)
				return p.second.device;
	return nullptr;
}

std::shared_ptr<C4GamePadOpener> C4GamePadControl::GetGamePadByID(int32_t id)
{
	auto it = Gamepads.find(id);
	if (it != Gamepads.end())
		return it->second.device;
	return nullptr;
}

std::shared_ptr<C4GamePadOpener> C4GamePadControl::GetAvailableGamePad()
{
	for (const auto& p : Gamepads)
		if (p.second.device->GetPlayer() < 0)
			return p.second.device;
	return nullptr;
}

C4GamePadOpener::C4GamePadOpener(int deviceIndex)
{
	controller = SDL_GameControllerOpen(deviceIndex);
	if (!controller)
	{
		LogF("SDL_GameControllerOpen(%d): %s", deviceIndex, SDL_GetError());
		return;
	}
	SDL_Joystick *joystick = SDL_GameControllerGetJoystick(controller);
	if (joystick) id = SDL_JoystickInstanceID(joystick);
	if (id < 0)
	{
		Close();
		return;
	}
	if (SDL_WasInit(SDL_INIT_HAPTIC))
	{
		haptic = SDL_HapticOpenFromJoystick(joystick);
		if (haptic && SDL_HapticRumbleInit(haptic) != 0)
		{
			SDL_HapticClose(haptic);
			haptic = nullptr;
		}
	}
}

C4GamePadOpener::~C4GamePadOpener()
{
	Close();
}

void C4GamePadOpener::Close()
{
	if (haptic) SDL_HapticClose(haptic);
	if (controller) SDL_GameControllerClose(controller);
	haptic = nullptr;
	controller = nullptr;
}

int32_t C4GamePadOpener::GetID()
{
	return id;
}

bool C4GamePadOpener::IsAttached()
{
	return controller && SDL_GameControllerGetAttached(controller);
}

void C4GamePadOpener::PlayRumble(float strength, uint32_t length)
{
	if (haptic)
		SDL_HapticRumblePlay(haptic, strength, length);
}

void C4GamePadOpener::StopRumble()
{
	if (haptic)
		SDL_HapticRumbleStop(haptic);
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

C4GamePadOpener::C4GamePadOpener(int deviceIndex) { }
C4GamePadOpener::~C4GamePadOpener() = default;
int32_t C4GamePadOpener::GetID() { return -1; }
bool C4GamePadOpener::IsAttached() { return false; }
void C4GamePadOpener::PlayRumble(float strength, uint32_t length) { }
void C4GamePadOpener::StopRumble() { }

#endif
