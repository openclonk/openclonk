/*
 * OpenClonk, http://www.openclonk.org
 *
 * Copyright (c) 1998-2000, Matthes Bender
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

/* Fullscreen startup log and chat type-in */

#include "C4Include.h"
#include "game/C4Game.h"
#include "gui/C4MessageBoard.h"

#include "game/C4Application.h"
#include "game/C4FullScreen.h"
#include "game/C4GraphicsSystem.h"
#include "graphics/C4Draw.h"
#include "graphics/C4GraphicsResource.h"
#include "gui/C4Gui.h"
#include "gui/C4LoaderScreen.h"
#include "gui/C4MessageInput.h"
#include "lib/StdColors.h"
#include "player/C4Player.h"
#include "player/C4PlayerList.h"

const int C4LogSize=30000, C4LogMaxLines=1000;

C4MessageBoard::C4MessageBoard() : LogBuffer(C4LogSize, C4LogMaxLines, 0, "  ", false)
{
	Delay = DelayNotSet;
	Fader = 0;
	Speed = 2;
	Output.Default();
	Startup = false;
	ScreenFader = 0;
	iBackScroll = EndOfLog;
	ScrollUpBinding = nullptr;
	ScrollDownBinding = nullptr;
	iLineHgt = 1; // Prevent unitialized access with USE_CONSOLE
}

C4MessageBoard::~C4MessageBoard()
{
	LogBuffer.Clear();
	LogBuffer.SetLBWidth(0);
}

void C4MessageBoard::Tick()
{
	// Startup? nothing to animate
	if (Startup) return;

	// typein or messages waiting? fade in
	if (C4Game::Active().MessageInput.IsTypeIn() || iBackScroll >= 0)
		ScreenFader = std::max(ScreenFader - 0.20f, -1.0f);

	// no curr msg?
	if (iBackScroll<0)
	{
		if (!C4Game::Active().MessageInput.IsTypeIn())
			ScreenFader = std::min(ScreenFader + 0.05f, 1.0f);
		return;
	}

	// recalc fade/delay speed
	Speed = std::max(1, iBackScroll / 5);
	// fade msg in?
	if (Fader > 0)
		Fader = std::max(Fader - Speed, 0);
	// hold curr msg? (delay)
	if (Fader <= 0)
	{
		// no delay set yet?
		if (Delay == DelayNotSet)
		{
			// set delay based on msg length
			const char *szCurrMsg = LogBuffer.GetLine(std::min(-iBackScroll, -1), nullptr, nullptr, nullptr);
			if (szCurrMsg) Delay = strlen(szCurrMsg); else Delay = 0;
		}
		// wait...
		if (Delay > 0) Delay = std::max(Delay - Speed, 0);
		// end of delay
		if (Delay == 0)
		{
			// set cursor to next msg (or at end of log)
			iBackScroll = std::max(iBackScroll - 1, EndOfLog);
			// reset fade
			Fader = iLineHgt;
			Delay = DelayNotSet;
		}
	}
}

void C4MessageBoard::Execute()
{
	// Draw only (animation timing runs in Tick() at the fixed simulation rate)
	Draw(Output);
}

void C4MessageBoard::Init(C4Facet &cgo, bool fStartup)
{
	Output=cgo;
	Startup=fStartup;
	tLastStartupFlip = C4TimeMilliseconds::NegativeInfinity;
	bHadLoaderScreen = false;
	bStartupDirty = false;
	iLineHgt=C4Application::Instance().GraphicsResource.FontRegular.GetLineHeight();
	LogBuffer.SetLBWidth(Output.Wdt);

	if (!Startup)
	{
		// set cursor to end of log
		iBackScroll = EndOfLog;
		Fader = 0;
		Speed = 2;
		ScreenFader = 1.0f; // msgs faded out

		LogBuffer.SetLBWidth(Output.Wdt);
	}

	// messageboard
	ScrollUpBinding = std::make_unique<C4KeyBinding>(C4KeyCodeEx(K_UP, KEYS_Shift), "MsgBoardScrollUp", KEYSCOPE_Fullscreen, new C4KeyCB  <C4MessageBoard>(*C4Application::Instance().GraphicsSystem.MessageBoard, &C4MessageBoard::ControlScrollUp));
	ScrollDownBinding = std::make_unique<C4KeyBinding>(C4KeyCodeEx(K_DOWN, KEYS_Shift), "MsgBoardScrollDown", KEYSCOPE_Fullscreen, new C4KeyCB  <C4MessageBoard>(*C4Application::Instance().GraphicsSystem.MessageBoard, &C4MessageBoard::ControlScrollDown));
}

void C4MessageBoard::Draw(C4Facet &cgo)
{
	// the message board is laid out in GUI coordinates
	ZoomDataStackItem zoom(0.0f, 0.0f, C4GUI::GetZoom());
	if (!C4Application::Instance().Active) return;

	// Startup: draw Loader
	if (Startup)
	{
		if (C4Application::Instance().GraphicsSystem.pLoaderScreen)
		{
			// Application startup into the main menu and pre-lobby transitions show just the
			// background instead of a loading screen, so menus and the lobby appear seamlessly on top of it.
			// (Scenario loading happens after leaving the lobby and keeps the full loading screen.)
			const bool background_only = C4Application::Instance().IsInStartupState() || C4Game::Active().IsPreLobbyInit();
			C4Application::Instance().GraphicsSystem.pLoaderScreen->Draw(cgo, background_only ? C4LoaderScreen::Flag::BACKGROUND : C4LoaderScreen::Flag::ALL, C4Game::Active().InitProgress, &LogBuffer);
		}
		else
			// loader not yet loaded: black BG
			C4Application::Instance().pDraw->DrawBoxDw(cgo.Surface, 0,0, cgo.Wdt, cgo.Hgt, 0x00000000);
		return;
	}

	// Game running: message fader

	// draw messages
	// how many "extra" messages should be shown?
	int iMsgFader = C4MSGB_MaxMsgFading;
	// check screenfader range
	if (ScreenFader >= 1.0f)
	{
		return;
	}
	C4Application::Instance().GraphicsSystem.OverwriteBg();
	// show msgs
	for (int iMsg = -iMsgFader; iMsg < 0; iMsg++)
	{
		// get message at pos
		if (iMsg-iBackScroll >= 0) break;
		const char *Message = LogBuffer.GetLine(iMsg-iBackScroll, nullptr, nullptr, nullptr);
		if (!Message || !*Message) continue;
		// calc target position (y)
		int iMsgY = cgo.Y + cgo.Hgt + iMsg * iLineHgt + Fader;

		// player message color?
		C4Player *pPlr = GetMessagePlayer(Message);

		uint32_t dwColor;
		if (pPlr)
			dwColor = PlrClr2TxtClr(pPlr->ColorDw) & 0xffffff;
		else
			dwColor = 0xffffff;
		// fade out (msg fade)
		float fade = std::max(ScreenFader, 0.0f) + ((iMsg + 2.0f + float(Fader) / iLineHgt) / std::min(2-iMsgFader, -1));
		uint32_t dwFade = (0xff - Clamp(int(fade * 0xff), 0, 0xff)) << 24;
		dwColor |= dwFade;
		// Draw
		C4Application::Instance().pDraw->StringOut(Message,C4Application::Instance().GraphicsResource.FontRegular,1.0,cgo.Surface,cgo.X,iMsgY,dwColor);
	}
}

void C4MessageBoard::EnsureLastMessage()
{
	// Ignore if startup
	if (Startup) return;
	// jump to end of log; same state as Tick() leaves after the last message
	iBackScroll = EndOfLog;
	Fader = iLineHgt;
	Delay = DelayNotSet;
	// make sure it is readable even if older messages have faded out already
	ScreenFader = std::min(ScreenFader, 0.0f);
	// a single frame is enough: the caller is about to block
	C4Application::Instance().GraphicsSystem.Execute();
}

void C4MessageBoard::AddLog(const char *szMessage)
{
	// safety
	if (!szMessage || !*szMessage) return;
	// make sure new message will be drawn
	++iBackScroll;
	// register message in standard messageboard font
	LogBuffer.AppendLines(szMessage, &C4Application::Instance().GraphicsResource.FontRegular, 0, nullptr);
}

void C4MessageBoard::ClearLog()
{
	LogBuffer.Clear();
}

void C4MessageBoard::LogNotify()
{
	// do not show startup board if GUI is active, during pre-lobby startup transition, or while shutting down (keep the last frame)
	if (C4Application::Instance().pGUI->IsActive() || C4Game::Active().IsPreLobbyInit() || C4Application::Instance().fQuitMsgReceived) return;
	// Reset
	iBackScroll=0;
	// Running game: the next frame draws the board anyway, and nothing drawn here would be shown before that
	if (!Startup || !C4Application::Instance().pDraw) return;
	// Throttle startup progress redraws and VSync PageFlips (~30 FPS) so loading feels
	// smooth without blocking on VSync swaps on every log line / 1% progress tick.
	constexpr uint32_t kStartupFlipIntervalMs = 33;
	const bool has_loader = C4Application::Instance().GraphicsSystem.pLoaderScreen != nullptr;
	const auto tNow = C4TimeMilliseconds::Now();
	const bool loader_just_appeared = has_loader && !bHadLoaderScreen;
	if (!loader_just_appeared && !tLastStartupFlip.IsInfinite() && tNow < tLastStartupFlip + kStartupFlipIntervalMs)
	{
		bStartupDirty = true;
		return;
	}
	tLastStartupFlip = tNow;
	bHadLoaderScreen = has_loader;
	bStartupDirty = false;
	// Draw message board only and do page flip
	Draw(Output);
	C4Application::Instance().FullScreen.pSurface->PageFlip();
}

void C4MessageBoard::FlushStartup()
{
	if (!Startup || !bStartupDirty || C4Application::Instance().pGUI->IsActive() || C4Game::Active().IsPreLobbyInit() || !C4Application::Instance().pDraw || C4Application::Instance().fQuitMsgReceived) return;
	tLastStartupFlip = C4TimeMilliseconds::Now();
	bHadLoaderScreen = C4Application::Instance().GraphicsSystem.pLoaderScreen != nullptr;
	bStartupDirty = false;
	Draw(Output);
	C4Application::Instance().FullScreen.pSurface->PageFlip();
}

C4Player* C4MessageBoard::GetMessagePlayer(const char *szMessage)
{
	// Scan message text for heading player name
	if (SEqual2(szMessage, "* "))
	{
		std::string str(TextUntil(szMessage + 2, ' '));
		return C4Game::Active().Players.GetByName(str.c_str());
	}
	if (SCharCount(':',szMessage))
	{
		std::string str(TextUntil(szMessage + 2, ':'));
		return C4Game::Active().Players.GetByName(str.c_str());

	}
	return nullptr;
}

bool C4MessageBoard::ControlScrollUp()
{
	Delay=DelayNotSet; Fader=0;
	iBackScroll++;
	return true;
}

bool C4MessageBoard::ControlScrollDown()
{
	Delay=DelayNotSet; Fader=0;
	if (iBackScroll > EndOfLog) iBackScroll--;
	return true;
}
