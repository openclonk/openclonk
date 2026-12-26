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

#ifndef INC_C4WindowVisibility
#define INC_C4WindowVisibility

#include <SDL3/SDL_video.h>

// Whether nobody can see a window with these flags, so that it need not be drawn at full rate.
// Losing the focus is not enough: people stream the game or play next to another window.
inline bool IsConcealedWindow(SDL_WindowFlags flags, bool hidden_on_purpose)
{
	// Automation (--hidden-window) captures from a window that is never shown and needs every frame.
	if (hidden_on_purpose)
		return false;
	return (flags & (SDL_WINDOW_MINIMIZED | SDL_WINDOW_HIDDEN | SDL_WINDOW_OCCLUDED)) != 0;
}

#endif
