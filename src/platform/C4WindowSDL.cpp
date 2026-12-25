/*
 * OpenClonk, http://www.openclonk.org
 *
 * Copyright (c) 2005-2009, RedWolf Design GmbH, http://www.clonk.de/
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

/* A wrapper class to OS dependent event and window interfaces, SDL version */

#include "C4Include.h"
#include "config/C4Config.h"
#include "c4group/C4Language.h"
#include "platform/C4Window.h"
#include "platform/C4WindowVisibility.h"
#include <SDL3/SDL.h>

static_assert(MK_SHIFT == SDL_KMOD_SHIFT);
static_assert(MK_CONTROL == SDL_KMOD_CTRL);
static_assert(MK_ALT == SDL_KMOD_ALT);

#include "C4Version.h"
#include "lib/C4Rect.h"
#include "editor/C4Console.h"
#include "editor/C4ViewportWindow.h"
#include "game/C4Application.h"
#include "graphics/C4DrawGL.h"
#include "graphics/C4Surface.h"
#include "gui/C4Gui.h"

/* C4Window */

C4Window::C4Window ():
		Active(false), eKind(W_Fullscreen), window(nullptr)
#ifdef WITH_QT_EDITOR
, glwidget(nullptr)
#endif
{
}

C4Window::~C4Window ()
{
	Clear();
}

static void SetMultisamplingAttributes(int samples)
{
	SDL_GL_SetAttribute(SDL_GL_MULTISAMPLEBUFFERS, samples > 0 ? 1 : 0);
	SDL_GL_SetAttribute(SDL_GL_MULTISAMPLESAMPLES, samples);
}

static int ClampMultiSamples(int requested)
{
	int samples = 0;
	for (int s = 2; s <= 16; s *= 2)
		if (s <= requested)
			samples = s;
	return samples;
}

static bool ShouldPreferGLES()
{
#if defined(OC_PLATFORM_WEB) || defined(OC_PREFER_GLES)
	return true;
#else
	const char *env = std::getenv("OPENCLONK_GLES");
	return env && env[0] == '1' && env[1] == '\0';
#endif
}

static void SetGLContextAttributes(bool gles)
{
	if (gles)
	{
		SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
		SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
		SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
		SDL_GL_SetAttribute(SDL_GL_CONTEXT_FLAGS, 0);
	}
	else
	{
		SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, /*REQUESTED_GL_CTX_MAJOR*/ 3);
		SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, /*REQUESTED_GL_CTX_MINOR*/ 2);
		SDL_GL_SetAttribute(SDL_GL_CONTEXT_FLAGS, (C4Config::Active().Graphics.DebugOpenGL ? SDL_GL_CONTEXT_DEBUG_FLAG : 0));
		SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
	}
}

C4Window * C4Window::Init(WindowKind windowKind, C4AbstractApp * pApp, const char * Title, const C4Rect * size)
{
	eKind = windowKind;
#ifdef WITH_QT_EDITOR
	if (windowKind == W_Viewport)
	{
		// embed into editor: Viewport widget creation handled by C4ConsoleQt
		C4Application::Instance().Console.AddViewport(static_cast<C4ViewportWindow *>(this));
		return this;
	}
#endif
/*	    SDL_GL_MULTISAMPLEBUFFERS,
	    SDL_GL_MULTISAMPLESAMPLES,*/
	const bool prefer_gles = ShouldPreferGLES();
	SDL_GL_SetAttribute(SDL_GL_RED_SIZE, 8);
	SDL_GL_SetAttribute(SDL_GL_GREEN_SIZE, 8);
	SDL_GL_SetAttribute(SDL_GL_BLUE_SIZE, 8);
	SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
	SetGLContextAttributes(prefer_gles);
	int samples = ClampMultiSamples(C4Config::Active().Graphics.MultiSampling);
	// Draw at the full resolution of high-DPI screens. The UI is scaled to the
	// screen size in pixels (see C4Application::GetUIScale).
	// In --hidden-window mode, create a 1x hidden window so captures run in the
	// background without stealing focus and use identical pixel sizes across displays.
	extern bool g_oc_hidden_window;
	SDL_WindowFlags flags = SDL_WINDOW_OPENGL | (g_oc_hidden_window ? SDL_WINDOW_HIDDEN : SDL_WINDOW_HIGH_PIXEL_DENSITY);
#ifdef OC_PLATFORM_WEB
	// Follow the size the page gives the canvas, including browser fullscreen.
	flags |= SDL_WINDOW_RESIZABLE;
#endif
	int width = size->Wdt, height = size->Hgt;
	// Fullscreen windows start borderless at desktop resolution; SetVideoMode
	// switches to an exclusive mode if a specific resolution is configured.
	if (!g_oc_hidden_window && windowKind == W_Fullscreen && (size->Wdt == -1 || !C4Config::Active().Graphics.Windowed))
		flags |= SDL_WINDOW_FULLSCREEN;
	if (width <= 0 || height <= 0)
	{
		const SDL_DisplayMode *desktop_mode = SDL_GetDesktopDisplayMode(SDL_GetPrimaryDisplay());
		width = desktop_mode ? desktop_mode->w : 1024;
		height = desktop_mode ? desktop_mode->h : 768;
	}
	auto try_create_window = [&](bool use_gles, int req_samples) -> SDL_Window *
	{
		SetGLContextAttributes(use_gles);
		SetMultisamplingAttributes(req_samples);
		SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
		SDL_Window *w = SDL_CreateWindow(Title, width, height, flags);
		if (!w)
		{
			SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 8);
			w = SDL_CreateWindow(Title, width, height, flags);
		}
		return w;
	};
	auto try_create_with_msaa = [&](bool use_gles, int &out_samples) -> SDL_Window *
	{
		int s = out_samples;
		for (;;)
		{
			if (SDL_Window *w = try_create_window(use_gles, s))
			{
				out_samples = s;
				return w;
			}
			if (s == 0)
				return nullptr;
			s = (s > 2) ? (s / 2) : 0;
		}
	};
	window = try_create_with_msaa(prefer_gles, samples);
	if (!window && !prefer_gles)
	{
		samples = ClampMultiSamples(C4Config::Active().Graphics.MultiSampling);
		window = try_create_with_msaa(true, samples);
	}
	if (!window)
	{
		Log(SDL_GetError());
		return nullptr;
	}
	created_borderless_fullscreen = (flags & SDL_WINDOW_FULLSCREEN) != 0;
	C4Config::Active().Graphics.MultiSampling = samples;
	SDL_SetPointerProperty(SDL_GetWindowProperties(window), "C4Window", this);
	Active = true;
	SDL_HideCursor();
	return this;
}

bool C4Window::ReInit(C4AbstractApp* pApp)
{
	// TODO: Is there some way to do this without requiring a restart?
	// Maybe re-call SDL_SetVideoMode?
	C4Application::Instance().pGUI->ShowMessage(LoadResStr("IDS_CTL_ANTIALIASING_RESTART_MSG"), LoadResStr("IDS_CTL_ANTIALIASING_RESTART_TITLE"), C4GUI::Ico_Notify);
	return true;
}

void C4Window::Clear()
{
	if (window) SDL_DestroyWindow(window);
	window = nullptr;

#ifdef WITH_QT_EDITOR
	if (eKind == W_Viewport)
	{
		// embed into editor: Viewport widget creation handled by C4ConsoleQt
		C4Application::Instance().Console.RemoveViewport(static_cast<C4ViewportWindow *>(this));
	}
#endif
}

void C4Window::EnumerateMultiSamples(std::vector<int>& samples, int min_expected) const
{
	samples.clear();
	GLint max_samples = 0;
	if (SDL_GL_GetCurrentContext())
	{
		glGetIntegerv(GL_MAX_SAMPLES, &max_samples);
	}
	if (max_samples <= 0)
	{
		max_samples = std::max(min_expected, C4Config::Active().Graphics.MultiSampling);
	}
	max_samples = std::min<GLint>(max_samples, 16);
	for (int s = 2; s <= max_samples; s *= 2)
		samples.push_back(s);
}

bool C4Window::StorePosition(const char *, const char *, bool) { return true; }

bool C4Window::RestorePosition(const char *, const char *, bool) { return true; }

// Window size is automatically managed by C4AbstractApp's display mode management.
// Just remember the size for others to query.

bool C4Window::GetSize(C4Rect * pRect)
{
	pRect->x = pRect->y = 0;
	SDL_GetWindowSizeInPixels(window, &pRect->Wdt, &pRect->Hgt);
	return true;
}

float C4Window::GetPixelDensity()
{
	const float density = window ? SDL_GetWindowPixelDensity(window) : 0.0f;
	return density > 0.0f ? density : 1.0f;
}

bool C4Window::IsConcealed() const
{
	extern bool g_oc_hidden_window;
	// Ask SDL each time instead of tracking events, so this cannot get out of step with the window.
	return window && IsConcealedWindow(SDL_GetWindowFlags(window), g_oc_hidden_window);
}

void C4Window::SetSize(unsigned int X, unsigned int Y)
{
	SDL_SetWindowSize(window, X, Y);
}

void C4Window::SetTitle(const char * Title)
{
	SDL_SetWindowTitle(window, Title);
}

void C4Window::RequestUpdate()
{
	// just invoke directly
	PerformUpdate();
}

void C4Window::FlashWindow()
{
	SDL_FlashWindow(window, SDL_FLASH_UNTIL_FOCUSED);
}

void C4Window::GrabMouse(bool grab)
{
	SDL_SetWindowMouseGrab(window, grab);
}

void C4Window::HandleSDLEvent(SDL_WindowEvent &e)
{
	switch (e.type)
	{
	case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
		// Drawable size in pixels, as returned by GetSize. Ignore events that don't change the
		// size (e.g. already applied by C4AbstractApp::SyncVideoMode).
		if (C4Application::Instance().pWindow && C4Application::Instance().pWindow->pSurface
		    && C4Application::Instance().pWindow->pSurface->Wdt == e.data1 && C4Application::Instance().pWindow->pSurface->Hgt == e.data2)
			break;
		C4Application::Instance().OnResolutionChanged(e.data1, e.data2);
		break;
	default:
		// We don't care about most events. We should care about more, though.
		break;
	}
}
