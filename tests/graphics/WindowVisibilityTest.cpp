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

#include "C4Include.h"
#include "platform/C4WindowVisibility.h"

#include <SDL3/SDL.h>
#include <gtest/gtest.h>

TEST(WindowVisibilityTest, UnfocusedWindowIsNotConcealed)
{
	EXPECT_FALSE(IsConcealedWindow(SDL_WINDOW_OPENGL | SDL_WINDOW_INPUT_FOCUS, false));
	EXPECT_FALSE(IsConcealedWindow(SDL_WINDOW_OPENGL, false));
	EXPECT_FALSE(IsConcealedWindow(SDL_WINDOW_FULLSCREEN | SDL_WINDOW_MAXIMIZED, false));
}

TEST(WindowVisibilityTest, MinimizedHiddenOrOccludedWindowIsConcealed)
{
	EXPECT_TRUE(IsConcealedWindow(SDL_WINDOW_OPENGL | SDL_WINDOW_MINIMIZED, false));
	EXPECT_TRUE(IsConcealedWindow(SDL_WINDOW_OPENGL | SDL_WINDOW_HIDDEN, false));
	EXPECT_TRUE(IsConcealedWindow(SDL_WINDOW_OPENGL | SDL_WINDOW_OCCLUDED, false));
	// e.g. a window on another workspace that still has the focus
	EXPECT_TRUE(IsConcealedWindow(SDL_WINDOW_INPUT_FOCUS | SDL_WINDOW_OCCLUDED, false));
}

TEST(WindowVisibilityTest, AutomationWindowIsNeverConcealed)
{
	EXPECT_FALSE(IsConcealedWindow(SDL_WINDOW_OPENGL | SDL_WINDOW_HIDDEN, true));
	EXPECT_FALSE(IsConcealedWindow(SDL_WINDOW_MINIMIZED | SDL_WINDOW_OCCLUDED, true));
}

// SDL has to keep the flags up to date by itself
TEST(WindowVisibilityTest, FollowsRealWindow)
{
	SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "dummy");
	if (!SDL_Init(SDL_INIT_VIDEO))
		GTEST_SKIP() << "no dummy video driver: " << SDL_GetError();
	SDL_Window *window = SDL_CreateWindow("test", 64, 64, SDL_WINDOW_HIDDEN);
	ASSERT_NE(nullptr, window) << SDL_GetError();
	EXPECT_TRUE(IsConcealedWindow(SDL_GetWindowFlags(window), false));
	EXPECT_FALSE(IsConcealedWindow(SDL_GetWindowFlags(window), true));
	for (int i = 0; i < 3; ++i)
	{
		SDL_ShowWindow(window);
		SDL_PumpEvents();
		EXPECT_FALSE(IsConcealedWindow(SDL_GetWindowFlags(window), false));
		SDL_HideWindow(window);
		SDL_PumpEvents();
		EXPECT_TRUE(IsConcealedWindow(SDL_GetWindowFlags(window), false));
	}
	SDL_DestroyWindow(window);
	SDL_Quit();
}
