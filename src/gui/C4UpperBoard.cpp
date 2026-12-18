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
#include "C4Include.h"
#include "gui/C4Gui.h"
#include "game/C4Application.h"
#include "config/C4Config.h"
#include "game/C4Game.h"
#include "gui/C4UpperBoard.h"

#include "game/C4GraphicsSystem.h"
#include "graphics/C4Draw.h"
#include "graphics/C4GraphicsResource.h"

C4UpperBoard::C4UpperBoard() = default;

C4UpperBoard::~C4UpperBoard() = default;

void C4UpperBoard::Execute()
{
	if (!C4Config::Active().Graphics.UpperBoard) return;
	// Make the time strings
	cTimeString = FormatString("%02d:%02d:%02d", C4Game::Active().Time/3600,(C4Game::Active().Time%3600)/60,C4Game::Active().Time%60);
	time_t t = time(nullptr); strftime(cTimeString2, sizeof(cTimeString2), "[%H:%M:%S]", localtime(&t));
	Draw(Output);
}

int32_t C4UpperBoard::GetHeight()
{
	return std::max<int32_t>(C4UpperBoardHeight, C4Application::Instance().GraphicsResource.fctUpperBoard.Hgt);
}

int32_t C4UpperBoard::GetSolidHeight()
{
	// last row from which on the middle of the board graphics is (nearly) opaque
	// (only needed when the layout changes, so it is not cached)
	const C4Facet &fct = C4Application::Instance().GraphicsResource.fctUpperBoard;
	if (!fct.Surface || fct.Hgt <= 0) return C4UpperBoardHeight;
	int32_t height = fct.Hgt;
	if (fct.Surface->Lock())
	{
		const int32_t x = fct.X + fct.Wdt / 2;
		while (height > 1 && (fct.Surface->GetPixDw(x, fct.Y + height - 1, false) >> 24) < 0xf0)
			--height;
		fct.Surface->Unlock();
	}
	return std::max<int32_t>(C4UpperBoardHeight, height);
}

void C4UpperBoard::Draw(C4Facet &cgo)
{
	if (!cgo.Surface) return;
	// Background. The graphics tile horizontally only: when drawn zoomed, keep linear filtering from
	// blending the top and bottom edges of the graphics into each other (sample half a texel inside;
	// the last row is fully transparent shadow and can be left out).
	ZoomData zoom;
	C4Application::Instance().pDraw->GetZoom(&zoom);
	if (std::fabs(zoom.Zoom - 1.0f) > 0.001f && Output.Hgt > 1)
		C4Application::Instance().pDraw->BlitSurfaceTile(C4Application::Instance().GraphicsResource.fctUpperBoard.Surface,Output.Surface,0,0,Output.Wdt,Output.Hgt-1,0,0.5f,nullptr);
	else
		C4Application::Instance().pDraw->BlitSurfaceTile(C4Application::Instance().GraphicsResource.fctUpperBoard.Surface,Output.Surface,0,0,Output.Wdt,Output.Hgt,0,0,nullptr);
	// Logo
	C4Facet cgo2;
	// fit the logo into the board, so it does not cover the HUD below
	float fLogoZoom = 1.0f;
	if (C4Application::Instance().GraphicsResource.fctLogo.Hgt > Output.Hgt && Output.Hgt > 0)
		fLogoZoom = float(Output.Hgt) / C4Application::Instance().GraphicsResource.fctLogo.Hgt;
	cgo2.Set(cgo.Surface, (int32_t)(cgo.Wdt/2-(C4Application::Instance().GraphicsResource.fctLogo.Wdt/2)*fLogoZoom), 0,
	         (int32_t)(C4Application::Instance().GraphicsResource.fctLogo.Wdt*fLogoZoom), (int32_t)(C4Application::Instance().GraphicsResource.fctLogo.Hgt*fLogoZoom));
	C4Application::Instance().GraphicsResource.fctLogo.Draw(cgo2);
	// Right text sections
	int32_t iRightOff = 1;
	// Playing time
	C4Application::Instance().pDraw->TextOut(cTimeString.c_str(), C4Application::Instance().GraphicsResource.FontRegular, 1.0, cgo.Surface, C4GUI::GetScreenWdt() - (iRightOff++) * TextWidth - 10, TextYPosition, 0xFFFFFFFF);
	// Clock
	if (C4Config::Active().Graphics.ShowClock)
		C4Application::Instance().pDraw->TextOut(cTimeString2, C4Application::Instance().GraphicsResource.FontRegular, 1.0, cgo.Surface, C4GUI::GetScreenWdt() - (iRightOff++) * TextWidth - 30, TextYPosition, 0xFFFFFFFF);
	// FPS (render FPS and simulation TPS)
	if (C4Config::Active().General.FPS)
	{
		cTimeString = FormatString("%d FPS (%d TPS)", C4Application::Instance().GraphicsSystem.GetRenderFPS(), C4Game::Active().FPS);
		const int32_t fps_right = C4GUI::GetScreenWdt() - (iRightOff - 1) * TextWidth - (C4Config::Active().Graphics.ShowClock ? 45 : 25);
		C4Application::Instance().pDraw->TextOut(cTimeString.c_str(), C4Application::Instance().GraphicsResource.FontRegular, 1.0, cgo.Surface, fps_right, TextYPosition, 0xFFFFFFFF, ARight);
	}
	// Scenario title
	C4Application::Instance().pDraw->TextOut(C4Game::Active().ScenarioTitle.c_str(), C4Application::Instance().GraphicsResource.FontRegular, 1.0, cgo.Surface, 10, TextYPosition, 0xFFFFFFFF);
}

void C4UpperBoard::Init(C4Facet &cgo)
{
	// Save facet
	Output = cgo;
	if (!C4Application::Instance().GraphicsResource.fctUpperBoard.Surface) return;
	// in newgfx, the upperboard may be larger and overlap the scene
	Output.Hgt = std::max(Output.Hgt, C4Application::Instance().GraphicsResource.fctUpperBoard.Hgt);
	// Generate textposition
	cTimeString = FormatString("%02d:%02d:%02d", C4Game::Active().Time/3600,(C4Game::Active().Time%3600)/60,C4Game::Active().Time%60);
	TextWidth = C4Application::Instance().GraphicsResource.FontRegular.GetTextWidth(cTimeString.c_str());
	// all texts are centered on the opaque part of the board
	TextYPosition = GetSolidHeight() / 2 - C4Application::Instance().GraphicsResource.FontRegular.GetFontHeight() / 2;
}
