/*
 * OpenClonk, http://www.openclonk.org
 *
 * Copyright (c) 2005-2009, RedWolf Design GmbH, http://www.clonk.de/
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

/* A wrapper class to OS dependent event and window interfaces, SDL version */

#include "C4Include.h"
#include "platform/C4KeyCodes.h"
#include "game/C4Game.h"
#include "platform/C4App.h"
#include "platform/C4StdInProc.h"
#include <SDL3/SDL.h>

#include "C4Version.h"
#include "game/C4Application.h"
#include "graphics/C4DrawGL.h"
#include "gui/C4Gui.h"
#include "gui/C4MouseControl.h"
#include "platform/C4GamePadCon.h"
#include "platform/C4Window.h"

#include <utility>

// Drawable pixels per window coordinate unit (2 on most high-DPI screens)
static float WindowPixelDensity(SDL_WindowID id)
{
	SDL_Window *window = SDL_GetWindowFromID(id);
	const float density = window ? SDL_GetWindowPixelDensity(window) : 0.0f;
	return density > 0.0f ? density : 1.0f;
}

static void sdlToC4MCBtn(const SDL_MouseButtonEvent &e, int32_t& button, uint32_t& flags)
{
	button = C4MC_Button_None;
	flags = SDL_GetModState();

	switch (e.button)
	{
	case SDL_BUTTON_LEFT:
		if (e.down)
			button = e.clicks == 2 ? C4MC_Button_LeftDouble : C4MC_Button_LeftDown;
		else
			button = C4MC_Button_LeftUp;
		break;
	case SDL_BUTTON_RIGHT:
		if (e.down)
			button = e.clicks == 2 ? C4MC_Button_RightDouble : C4MC_Button_RightDown;
		else
			button = C4MC_Button_RightUp;
		break;
	case SDL_BUTTON_MIDDLE:
		if (e.down)
			button = e.clicks == 2 ? C4MC_Button_MiddleDouble : C4MC_Button_MiddleDown;
		else
			button = C4MC_Button_MiddleUp;
		break;
	case SDL_BUTTON_X1:
		if (e.down)
			button = e.clicks == 2 ? C4MC_Button_X1Double : C4MC_Button_X1Down;
		else
			button = C4MC_Button_X1Up;
		break;
	case SDL_BUTTON_X2:
		if (e.down)
			button = e.clicks == 2 ? C4MC_Button_X2Double : C4MC_Button_X2Down;
		else
			button = C4MC_Button_X2Up;
		break;
	}
}

/* C4AbstractApp */

// Enabled via --hidden-window before SDL_Init for background UI/screenshot tests.
bool g_oc_hidden_window = false;

C4AbstractApp::C4AbstractApp():
	Active(false), pWindow(nullptr), fQuitMsgReceived(false),
	fDspModeSet(false)
{
}

C4AbstractApp::~C4AbstractApp() = default;

bool C4AbstractApp::Init(int argc, char * argv[])
{
	// Set locale
	setlocale(LC_ALL,"");

	for (int i = 1; i < argc; ++i)
	{
		if (argv[i] && strcmp(argv[i], "--hidden-window") == 0)
		{
			g_oc_hidden_window = true;
			SDL_SetHint(SDL_HINT_MAC_BACKGROUND_APP, "1");
			break;
		}
	}

	if (!SDL_Init(SDL_INIT_VIDEO))
	{
		LogF("SDL_Init: %s", SDL_GetError());
		return false;
	}

	//SDL_EnableKeyRepeat(SDL_DEFAULT_REPEAT_DELAY, SDL_DEFAULT_REPEAT_INTERVAL);

#ifdef __APPLE__
	// macOS does not pass files opened in the Finder or clonk:// links on
	// the command line. SDL delivers them as drop events at startup instead;
	// treat them like command line arguments, as on the other platforms.
	static std::vector<std::string> dropped;
	static std::vector<char *> args;
	SDL_PumpEvents();
	SDL_Event event;
	while (SDL_PeepEvents(&event, 1, SDL_GETEVENT, SDL_EVENT_DROP_FILE, SDL_EVENT_DROP_FILE) == 1)
		if (event.drop.data)
			dropped.emplace_back(event.drop.data);
	if (!dropped.empty())
	{
		args.assign(argv, argv + argc);
		for (auto &arg : dropped)
			args.push_back(arg.data());
		args.push_back(nullptr);
		argc = static_cast<int>(args.size()) - 1;
		argv = args.data();
	}
#endif

	// Custom initialization
	return DoInit (argc, argv);
}


void C4AbstractApp::Clear()
{
	SDL_Quit();
}

void C4AbstractApp::Quit()
{
	fQuitMsgReceived = true;
}

void C4AbstractApp::UpdateTextInput()
{
	// Only enable SDL text input when a GUI control actually accepts text.
	// Keeping it active during gameplay triggers OS IMEs and macOS's
	// press-and-hold character accent popup when holding movement keys.
	bool want = C4Application::Instance().pGUI && C4Application::Instance().pGUI->WantsTextInput();
	auto sync = [want](SDL_Window *window)
	{
		if (!window) return;
		if (want == SDL_TextInputActive(window)) return;
		if (want)
			SDL_StartTextInput(window);
		else
			SDL_StopTextInput(window);
	};
	SDL_Window *main_window = pWindow ? pWindow->window : nullptr;
	sync(main_window);
	SDL_Window *focused = SDL_GetKeyboardFocus();
	if (focused && focused != main_window)
		sync(focused);
}

bool C4AbstractApp::FlushMessages()
{
	// Always fail after quit message
	if (fQuitMsgReceived)
		return false;

	UpdateTextInput();

	// Handle pending SDL messages
	SDL_Event event;
	while (SDL_PollEvent(&event))
	{
		HandleSDLEvent(event);
		UpdateTextInput();
	}
	if (C4Game::HasActive()) C4Game::Active().MultiMouse.Poll();
	return true;
}

#define SDL_SCANCODE_KEYCODE \
	X(SDL_SCANCODE_LSHIFT, K_SHIFT_L) \
	X(SDL_SCANCODE_RSHIFT, K_SHIFT_R) \
	X(SDL_SCANCODE_LCTRL, K_CONTROL_L) \
	X(SDL_SCANCODE_RCTRL, K_CONTROL_R) \
	X(SDL_SCANCODE_LALT, K_ALT_L) \
	X(SDL_SCANCODE_RALT, K_ALT_R) \
	X(SDL_SCANCODE_F1, K_F1) \
	X(SDL_SCANCODE_F2, K_F2) \
	X(SDL_SCANCODE_F3, K_F3) \
	X(SDL_SCANCODE_F4, K_F4) \
	X(SDL_SCANCODE_F5, K_F5) \
	X(SDL_SCANCODE_F6, K_F6) \
	X(SDL_SCANCODE_F7, K_F7) \
	X(SDL_SCANCODE_F8, K_F8) \
	X(SDL_SCANCODE_F9, K_F9) \
	X(SDL_SCANCODE_F10, K_F10) \
	X(SDL_SCANCODE_F11, K_F11) \
	X(SDL_SCANCODE_F12, K_F12) \
	X(SDL_SCANCODE_KP_PLUS, K_ADD) \
	X(SDL_SCANCODE_KP_MINUS, K_SUBTRACT) \
	X(SDL_SCANCODE_KP_MULTIPLY, K_MULTIPLY) \
	X(SDL_SCANCODE_ESCAPE, K_ESCAPE) \
	X(SDL_SCANCODE_PAUSE, K_PAUSE) \
	X(SDL_SCANCODE_TAB, K_TAB) \
	X(SDL_SCANCODE_RETURN, K_RETURN) \
	X(SDL_SCANCODE_DELETE, K_DELETE) \
	X(SDL_SCANCODE_INSERT, K_INSERT) \
	X(SDL_SCANCODE_BACKSPACE, K_BACK) \
	X(SDL_SCANCODE_SPACE, K_SPACE) \
	X(SDL_SCANCODE_UP, K_UP) \
	X(SDL_SCANCODE_DOWN, K_DOWN) \
	X(SDL_SCANCODE_LEFT, K_LEFT) \
	X(SDL_SCANCODE_RIGHT, K_RIGHT) \
	X(SDL_SCANCODE_HOME, K_HOME) \
	X(SDL_SCANCODE_END, K_END) \
	X(SDL_SCANCODE_SCROLLLOCK, K_SCROLL) \
	X(SDL_SCANCODE_MENU, K_MENU) \
	X(SDL_SCANCODE_PAGEUP, K_PAGEUP) \
	X(SDL_SCANCODE_PAGEDOWN, K_PAGEDOWN) \
	X(SDL_SCANCODE_1, K_1) \
	X(SDL_SCANCODE_2, K_2) \
	X(SDL_SCANCODE_3, K_3) \
	X(SDL_SCANCODE_4, K_4) \
	X(SDL_SCANCODE_5, K_5) \
	X(SDL_SCANCODE_6, K_6) \
	X(SDL_SCANCODE_7, K_7) \
	X(SDL_SCANCODE_8, K_8) \
	X(SDL_SCANCODE_9, K_9) \
	X(SDL_SCANCODE_0, K_0) \
	X(SDL_SCANCODE_A, K_A) \
	X(SDL_SCANCODE_B, K_B) \
	X(SDL_SCANCODE_C, K_C) \
	X(SDL_SCANCODE_D, K_D) \
	X(SDL_SCANCODE_E, K_E) \
	X(SDL_SCANCODE_F, K_F) \
	X(SDL_SCANCODE_G, K_G) \
	X(SDL_SCANCODE_H, K_H) \
	X(SDL_SCANCODE_I, K_I) \
	X(SDL_SCANCODE_J, K_J) \
	X(SDL_SCANCODE_K, K_K) \
	X(SDL_SCANCODE_L, K_L) \
	X(SDL_SCANCODE_M, K_M) \
	X(SDL_SCANCODE_N, K_N) \
	X(SDL_SCANCODE_O, K_O) \
	X(SDL_SCANCODE_P, K_P) \
	X(SDL_SCANCODE_Q, K_Q) \
	X(SDL_SCANCODE_R, K_R) \
	X(SDL_SCANCODE_S, K_S) \
	X(SDL_SCANCODE_T, K_T) \
	X(SDL_SCANCODE_U, K_U) \
	X(SDL_SCANCODE_V, K_V) \
	X(SDL_SCANCODE_W, K_W) \
	X(SDL_SCANCODE_X, K_X) \
	X(SDL_SCANCODE_Y, K_Y) \
	X(SDL_SCANCODE_Z, K_Z) \
	X(SDL_SCANCODE_MINUS, K_MINUS) \
	X(SDL_SCANCODE_EQUALS, K_EQUAL) \
	X(SDL_SCANCODE_LEFTBRACKET, K_LEFT_BRACKET) \
	X(SDL_SCANCODE_RIGHTBRACKET, K_RIGHT_BRACKET) \
	X(SDL_SCANCODE_SEMICOLON, K_SEMICOLON) \
	X(SDL_SCANCODE_APOSTROPHE, K_APOSTROPHE) \
	X(SDL_SCANCODE_GRAVE, K_GRAVE_ACCENT) \
	X(SDL_SCANCODE_BACKSLASH, K_BACKSLASH) \
	X(SDL_SCANCODE_COMMA, K_COMMA) \
	X(SDL_SCANCODE_PERIOD, K_PERIOD) \
	X(SDL_SCANCODE_SLASH, K_SLASH) \
	X(SDL_SCANCODE_CAPSLOCK, K_CAPS) \
	X(SDL_SCANCODE_NUMLOCKCLEAR, K_NUM) \
	X(SDL_SCANCODE_KP_7, K_NUM7) \
	X(SDL_SCANCODE_KP_8, K_NUM8) \
	X(SDL_SCANCODE_KP_9, K_NUM9) \
	X(SDL_SCANCODE_KP_4, K_NUM4) \
	X(SDL_SCANCODE_KP_5, K_NUM5) \
	X(SDL_SCANCODE_KP_6, K_NUM6) \
	X(SDL_SCANCODE_KP_1, K_NUM1) \
	X(SDL_SCANCODE_KP_2, K_NUM2) \
	X(SDL_SCANCODE_KP_3, K_NUM3) \
	X(SDL_SCANCODE_KP_0, K_NUM0) \
	X(SDL_SCANCODE_KP_PERIOD, K_DECIMAL) \
	X(SDL_SCANCODE_NONUSBACKSLASH, K_86) \
	X(SDL_SCANCODE_KP_ENTER, K_NUM_RETURN) \
	X(SDL_SCANCODE_KP_DIVIDE, K_DIVIDE) \
	X(SDL_SCANCODE_LGUI, K_WIN_L) \
	X(SDL_SCANCODE_RGUI, K_WIN_R) \
	X(SDL_SCANCODE_PRINTSCREEN, K_PRINT) \

static C4KeyCode sdl_scancode_to_keycode(SDL_Scancode scancode)
{
	switch (scancode)
	{
#define X(sdl, oc) case sdl: return oc;
	SDL_SCANCODE_KEYCODE
#undef X
		default: return 0; // silence warnings.
	}
}

const char* KeycodeToString(C4KeyCode code)
{
	SDL_Scancode scancode;
	switch (code)
	{
#define X(sdl, oc) case oc: scancode = sdl; break;
	SDL_SCANCODE_KEYCODE
#undef X
	default:
		return nullptr;
	}
	return SDL_GetScancodeName(scancode);
}

#ifdef __APPLE__
// Mac virtual key codes (index) to SDL scancodes. From SDL's
// src/events/scancodes_darwin.h, Copyright (C) 1997-2025 Sam Lantinga,
// zlib license (see SDL's LICENSE.txt).
static const SDL_Scancode darwin_scancode_table[] = {
	SDL_SCANCODE_A, SDL_SCANCODE_S, SDL_SCANCODE_D, SDL_SCANCODE_F,
	SDL_SCANCODE_H, SDL_SCANCODE_G, SDL_SCANCODE_Z, SDL_SCANCODE_X,
	SDL_SCANCODE_C, SDL_SCANCODE_V, SDL_SCANCODE_NONUSBACKSLASH, SDL_SCANCODE_B,
	SDL_SCANCODE_Q, SDL_SCANCODE_W, SDL_SCANCODE_E, SDL_SCANCODE_R,
	SDL_SCANCODE_Y, SDL_SCANCODE_T, SDL_SCANCODE_1, SDL_SCANCODE_2,
	SDL_SCANCODE_3, SDL_SCANCODE_4, SDL_SCANCODE_6, SDL_SCANCODE_5,
	SDL_SCANCODE_EQUALS, SDL_SCANCODE_9, SDL_SCANCODE_7, SDL_SCANCODE_MINUS,
	SDL_SCANCODE_8, SDL_SCANCODE_0, SDL_SCANCODE_RIGHTBRACKET, SDL_SCANCODE_O,
	SDL_SCANCODE_U, SDL_SCANCODE_LEFTBRACKET, SDL_SCANCODE_I, SDL_SCANCODE_P,
	SDL_SCANCODE_RETURN, SDL_SCANCODE_L, SDL_SCANCODE_J, SDL_SCANCODE_APOSTROPHE,
	SDL_SCANCODE_K, SDL_SCANCODE_SEMICOLON, SDL_SCANCODE_BACKSLASH, SDL_SCANCODE_COMMA,
	SDL_SCANCODE_SLASH, SDL_SCANCODE_N, SDL_SCANCODE_M, SDL_SCANCODE_PERIOD,
	SDL_SCANCODE_TAB, SDL_SCANCODE_SPACE, SDL_SCANCODE_GRAVE, SDL_SCANCODE_BACKSPACE,
	SDL_SCANCODE_KP_ENTER, SDL_SCANCODE_ESCAPE, SDL_SCANCODE_RGUI, SDL_SCANCODE_LGUI,
	SDL_SCANCODE_LSHIFT, SDL_SCANCODE_CAPSLOCK, SDL_SCANCODE_LALT, SDL_SCANCODE_LCTRL,
	SDL_SCANCODE_RSHIFT, SDL_SCANCODE_RALT, SDL_SCANCODE_RCTRL, SDL_SCANCODE_RGUI,
	SDL_SCANCODE_F17, SDL_SCANCODE_KP_PERIOD, SDL_SCANCODE_UNKNOWN, SDL_SCANCODE_KP_MULTIPLY,
	SDL_SCANCODE_UNKNOWN, SDL_SCANCODE_KP_PLUS, SDL_SCANCODE_UNKNOWN, SDL_SCANCODE_NUMLOCKCLEAR,
	SDL_SCANCODE_VOLUMEUP, SDL_SCANCODE_VOLUMEDOWN, SDL_SCANCODE_MUTE, SDL_SCANCODE_KP_DIVIDE,
	SDL_SCANCODE_KP_ENTER, SDL_SCANCODE_UNKNOWN, SDL_SCANCODE_KP_MINUS, SDL_SCANCODE_F18,
	SDL_SCANCODE_F19, SDL_SCANCODE_KP_EQUALS, SDL_SCANCODE_KP_0, SDL_SCANCODE_KP_1,
	SDL_SCANCODE_KP_2, SDL_SCANCODE_KP_3, SDL_SCANCODE_KP_4, SDL_SCANCODE_KP_5,
	SDL_SCANCODE_KP_6, SDL_SCANCODE_KP_7, SDL_SCANCODE_UNKNOWN, SDL_SCANCODE_KP_8,
	SDL_SCANCODE_KP_9, SDL_SCANCODE_INTERNATIONAL3, SDL_SCANCODE_INTERNATIONAL1, SDL_SCANCODE_KP_COMMA,
	SDL_SCANCODE_F5, SDL_SCANCODE_F6, SDL_SCANCODE_F7, SDL_SCANCODE_F3,
	SDL_SCANCODE_F8, SDL_SCANCODE_F9, SDL_SCANCODE_LANG2, SDL_SCANCODE_F11,
	SDL_SCANCODE_LANG1, SDL_SCANCODE_PRINTSCREEN, SDL_SCANCODE_F16, SDL_SCANCODE_SCROLLLOCK,
	SDL_SCANCODE_UNKNOWN, SDL_SCANCODE_F10, SDL_SCANCODE_APPLICATION, SDL_SCANCODE_F12,
	SDL_SCANCODE_UNKNOWN, SDL_SCANCODE_PAUSE, SDL_SCANCODE_INSERT, SDL_SCANCODE_HOME,
	SDL_SCANCODE_PAGEUP, SDL_SCANCODE_DELETE, SDL_SCANCODE_F4, SDL_SCANCODE_END,
	SDL_SCANCODE_F2, SDL_SCANCODE_PAGEDOWN, SDL_SCANCODE_F1, SDL_SCANCODE_LEFT,
	SDL_SCANCODE_RIGHT, SDL_SCANCODE_DOWN, SDL_SCANCODE_UP, SDL_SCANCODE_POWER,
};

C4KeyCode MacVirtualKeyToKeyCode(unsigned int mac_key)
{
	if (mac_key >= std::size(darwin_scancode_table)) return 0;
	return sdl_scancode_to_keycode(darwin_scancode_table[mac_key]);
}

C4KeyCode ConvertCocoaKeyCode(C4KeyCode code)
{
	// The former Cocoa frontend saved Mac virtual key codes plus 300. SDL key
	// codes stay below that, so the ranges cannot be confused.
	const C4KeyCode CocoaKeycodeOffset = 300;
	if (code < CocoaKeycodeOffset || code - CocoaKeycodeOffset >= std::size(darwin_scancode_table))
		return code;
	C4KeyCode converted = MacVirtualKeyToKeyCode(code - CocoaKeycodeOffset);
	return converted ? converted : code;
}
#endif

void C4AbstractApp::HandleSDLEvent(SDL_Event& e)
{
	uint32_t flags;
	// Window events have one event type each; forward them to the C4Window instance.
	if (e.type >= SDL_EVENT_WINDOW_FIRST && e.type <= SDL_EVENT_WINDOW_LAST)
	{
		SDL_Window *sdl_window = SDL_GetWindowFromID(e.window.windowID);
		auto window = sdl_window ? static_cast<C4Window*>(SDL_GetPointerProperty(SDL_GetWindowProperties(sdl_window), "C4Window", nullptr)) : nullptr;
		if (window) window->HandleSDLEvent(e.window);
		return;
	}
	switch (e.type)
	{
	case SDL_EVENT_DROP_FILE:
		// Only handled at startup (see Init)
		if (e.drop.data) LogF("Ignoring %s: open it while the game is not running", e.drop.data);
		break;
	case SDL_EVENT_QUIT:
		Quit();
		break;
	case SDL_EVENT_TEXT_INPUT:
		C4Application::Instance().pGUI->CharIn(e.text.text);
		break;
	case SDL_EVENT_KEY_DOWN:
	{
		C4Game::Active().DoKeyboardInput(sdl_scancode_to_keycode(e.key.scancode), KEYEV_Down,
		                     e.key.mod & SDL_KMOD_ALT,
		                     e.key.mod & SDL_KMOD_CTRL,
		                     e.key.mod & SDL_KMOD_SHIFT,
		                     e.key.repeat, nullptr);
		break;
	}
	case SDL_EVENT_KEY_UP:
		C4Game::Active().DoKeyboardInput(sdl_scancode_to_keycode(e.key.scancode), KEYEV_Up,
		                     e.key.mod & SDL_KMOD_ALT,
		                     e.key.mod & SDL_KMOD_CTRL,
		                     e.key.mod & SDL_KMOD_SHIFT, false, nullptr);
		break;
	// SDL reports mouse positions in window coordinates (points on high-DPI
	// screens); the game works in drawable pixels.
	case SDL_EVENT_MOUSE_MOTION:
	{
		const float density = WindowPixelDensity(e.motion.windowID);
		C4GUI::MouseMove(C4MC_Button_None, static_cast<int32_t>(e.motion.x * density), static_cast<int32_t>(e.motion.y * density), 0, nullptr);
		break;
	}
	case SDL_EVENT_MOUSE_BUTTON_UP:
	case SDL_EVENT_MOUSE_BUTTON_DOWN:
	{
		int32_t button;
		sdlToC4MCBtn(e.button, button, flags);
		const float density = WindowPixelDensity(e.button.windowID);
		C4GUI::MouseMove(button, static_cast<int32_t>(e.button.x * density), static_cast<int32_t>(e.button.y * density), flags, nullptr);
		break;
	}
	case SDL_EVENT_MOUSE_WHEEL:
	{
		if (e.wheel.y == 0) break;
		flags = e.wheel.y > 0 ? (+32) << 16 : (uint32_t) (-32) << 16;
		flags += SDL_GetModState();
		const float density = WindowPixelDensity(e.wheel.windowID);
		C4GUI::MouseMove(C4MC_Button_Wheel, static_cast<int32_t>(e.wheel.mouse_x * density), static_cast<int32_t>(e.wheel.mouse_y * density), flags, nullptr);
		break;
	}
	case SDL_EVENT_GAMEPAD_AXIS_MOTION:
	case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
	case SDL_EVENT_GAMEPAD_BUTTON_UP:
		if (C4Application::Instance().pGamePadControl)
			C4Application::Instance().pGamePadControl->FeedEvent(e, C4GamePadControl::FEED_BUTTONS);
		break;
	case SDL_EVENT_JOYSTICK_ADDED:
	case SDL_EVENT_GAMEPAD_ADDED:
	case SDL_EVENT_GAMEPAD_REMOVED:
		if (C4Application::Instance().pGamePadControl)
			C4Application::Instance().pGamePadControl->CheckGamePad(e);
		break;
	}
}

// Displays are addressed by ID in SDL 3; the engine uses a monitor index.
static SDL_DisplayID GetDisplayID(uint32_t monitor)
{
	int count = 0;
	SDL_DisplayID *displays = SDL_GetDisplays(&count);
	SDL_DisplayID id = 0;
	if (displays && count > 0)
		id = displays[monitor < static_cast<uint32_t>(count) ? monitor : 0];
	SDL_free(displays);
	return id;
}

static int bits_per_pixel(SDL_PixelFormat format)
{
	// C4Draw::BITS_PER_PIXEL is 32, and other parts of the code expect
	// the mode's bpp to match exactly. 24 is fully compatible, so just
	// pretend it's 32 in that case to adhere to the expected interface.
	int bbp = SDL_BITSPERPIXEL(format);
	if (bbp == 24) bbp = 32;
	return bbp;
}

bool C4AbstractApp::GetIndexedDisplayMode(int32_t iIndex, int32_t *piXRes, int32_t *piYRes, int32_t *piBitDepth, int32_t *piRefreshRate, uint32_t iMonitor)
{
	int count = 0;
	SDL_DisplayMode **modes = SDL_GetFullscreenDisplayModes(GetDisplayID(iMonitor), &count);
	if (!modes) return false;
	bool found = iIndex >= 0 && iIndex < count;
	if (found)
	{
		const SDL_DisplayMode *mode = modes[iIndex];
		*piXRes = mode->w;
		*piYRes = mode->h;
		*piBitDepth = bits_per_pixel(mode->format);
		if (piRefreshRate) *piRefreshRate = static_cast<int32_t>(mode->refresh_rate + 0.5f);
	}
	SDL_free(modes);
	return found;
}

int32_t C4AbstractApp::GetDisplayRefreshRate(uint32_t iMonitor) const
{
	const SDL_DisplayMode *mode = SDL_GetCurrentDisplayMode(GetDisplayID(iMonitor));
	if (!mode)
		mode = SDL_GetDesktopDisplayMode(GetDisplayID(iMonitor));
	if (mode && mode->refresh_rate > 0.0f)
		return static_cast<int32_t>(mode->refresh_rate + 0.5f);
	return 0;
}

bool C4AbstractApp::SetVideoMode(int iXRes, int iYRes, unsigned int RefreshRate,  unsigned int iMonitor, bool fFullScreen)
{
	SDL_DisplayID display = GetDisplayID(iMonitor);
	// Only the first video mode set after window creation may rely on the creation flags
	const bool created_borderless_fullscreen = std::exchange(pWindow->created_borderless_fullscreen, false);
	auto fail = [this](const char *function)
	{
		Error(SDL_GetError());
		LogF("%s: %s", function, SDL_GetError());
		return false;
	};
	if (g_oc_hidden_window)
		fFullScreen = false;
	if (!fFullScreen)
	{
		if (iXRes == -1)
		{
			const SDL_DisplayMode *desktop_mode = SDL_GetDesktopDisplayMode(display);
			if (!desktop_mode) return fail("SDL_GetDesktopDisplayMode");
			iXRes = desktop_mode->w;
			iYRes = desktop_mode->h;
		}
		if (!SDL_SetWindowFullscreen(pWindow->window, false)) return fail("SDL_SetWindowFullscreen");
#ifdef OC_PLATFORM_WEB
		// The page's style sheet decides the canvas size; any other size would be stretched to it.
		SDL_GetWindowSize(pWindow->window, &iXRes, &iYRes);
#endif
		pWindow->SetSize(iXRes, iYRes);
		// window sizes are in points, the game works in pixels
		const float density = pWindow->GetPixelDensity();
		OnResolutionChanged(static_cast<unsigned int>(std::lround(iXRes * density)), static_cast<unsigned int>(std::lround(iYRes * density)));
		return true;
	}
	if (iXRes < 0 || iYRes < 0)
	{
		// Borderless fullscreen at desktop resolution. If the window was already created like this,
		// don't set it again: the transition is already underway (asynchronously on macOS). The
		// caller can wait for it with SyncVideoMode.
		if (!created_borderless_fullscreen)
		{
			if (!SDL_SetWindowFullscreenMode(pWindow->window, nullptr)) return fail("SDL_SetWindowFullscreenMode");
			if (!SDL_SetWindowFullscreen(pWindow->window, true)) return fail("SDL_SetWindowFullscreen");
		}
		const SDL_DisplayMode *desktop_mode = SDL_GetDesktopDisplayMode(display);
		if (!desktop_mode) return fail("SDL_GetDesktopDisplayMode");
		const float density = desktop_mode->pixel_density > 0.0f ? desktop_mode->pixel_density : 1.0f;
		OnResolutionChanged(static_cast<unsigned int>(std::lround(desktop_mode->w * density)), static_cast<unsigned int>(std::lround(desktop_mode->h * density)));
		return true;
	}

	int count = 0;
	SDL_DisplayMode **modes = SDL_GetFullscreenDisplayModes(display, &count);
	if (!modes) return fail("SDL_GetFullscreenDisplayModes");
	const SDL_DisplayMode *found = nullptr;
	for (int i = 0; i < count && !found; ++i)
	{
		const SDL_DisplayMode *mode = modes[i];
		if (mode->w == iXRes && mode->h == iYRes
		    && (RefreshRate == 0 || static_cast<unsigned int>(mode->refresh_rate + 0.5f) == RefreshRate)
		    && bits_per_pixel(mode->format) == C4Draw::COLOR_DEPTH)
			found = mode;
	}
	bool ok = false;
	if (!found)
		Error("No such resolution available");
	else if (!SDL_SetWindowFullscreenMode(pWindow->window, found))
		fail("SDL_SetWindowFullscreenMode");
	else if (!SDL_SetWindowFullscreen(pWindow->window, true))
		fail("SDL_SetWindowFullscreen");
	else
	{
		const float density = found->pixel_density > 0.0f ? found->pixel_density : 1.0f;
		OnResolutionChanged(static_cast<unsigned int>(std::lround(found->w * density)), static_cast<unsigned int>(std::lround(found->h * density)));
		ok = true;
	}
	SDL_free(modes);
	return ok;
}

void C4AbstractApp::SyncVideoMode()
{
	if (!pWindow || !pWindow->window || !pWindow->pSurface) return;
	// Blocks until pending window state changes (like the macOS fullscreen animation) are applied
	SDL_SyncWindow(pWindow->window);
	// Resize events from the transition are now queued; drop them and apply the final size directly
	SDL_FlushEvent(SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED);
	C4Rect rc;
	if (pWindow->GetSize(&rc) && rc.Wdt > 0 && rc.Hgt > 0 && (rc.Wdt != pWindow->pSurface->Wdt || rc.Hgt != pWindow->pSurface->Hgt))
		OnResolutionChanged(rc.Wdt, rc.Hgt);
}

void C4AbstractApp::RestoreVideoMode()
{
	if (pWindow && pWindow->window)
		SDL_SetWindowFullscreen(pWindow->window, false);
}

bool C4AbstractApp::Copy(const std::string &text, bool fClipboard)
{
	return SDL_SetClipboardText(text.c_str());
}

std::string C4AbstractApp::Paste(bool fClipboard)
{
	char * text = SDL_GetClipboardText();
	std::string buf(text ? text : "");
	SDL_free(text);
	return buf;
}

bool C4AbstractApp::IsClipboardFull(bool fClipboard)
{
	return SDL_HasClipboardText();
}

void C4AbstractApp::MessageDialog(const char * message)
{
	SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, C4ENGINECAPTION, message, pWindow ? pWindow->window : nullptr);
}
