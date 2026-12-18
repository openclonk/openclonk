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

/* Main class to execute the game fullscreen mode */

#include "C4Include.h"
#include "game/C4Game.h"
#include "c4group/C4Language.h"
#include "game/C4FullScreen.h"

#include "C4Version.h"
#include "control/C4Control.h"
#include "control/C4PlayerControl.h"
#include "game/C4Application.h"
#include "game/C4GraphicsSystem.h"
#include "game/C4Viewport.h"
#include "gui/C4GameDialogs.h"
#include "gui/C4GameOverDlg.h"
#include "gui/C4Gui.h"
#include "gui/C4MouseControl.h"
#include "gui/C4ScriptGuiWindow.h"
#include "object/C4Object.h"
#include "object/C4ObjectMenu.h"
#include "player/C4Player.h"
#include "player/C4PlayerList.h"

void C4FullScreen::CharIn(const char * c) { C4Application::Instance().pGUI->CharIn(c); }

C4FullScreen::C4FullScreen() = default;

C4FullScreen::~C4FullScreen()
{
	MainMenu.reset();
	pSurface.reset();
}


C4Window * C4FullScreen::Init(C4AbstractApp * application)
{
	C4Rect r(0, 0, C4Application::Instance().GetConfigWidth(), C4Application::Instance().GetConfigHeight());
	return Init(C4Window::W_Fullscreen, application, C4ENGINECAPTION, &r);
}

void C4FullScreen::Close()
{
	if (C4Game::Active().IsRunning)
	{
		ShowAbortDlg();
	}
	else
	{
		C4Application::Instance().Quit();
	}
}

void C4FullScreen::Clear()
{
	pSurface.reset();
	C4Window::Clear();
}

void C4FullScreen::Execute()
{
	// Draw (MainMenu->Execute() runs in C4Application::GameTick() at the fixed simulation tick rate)
	RequestUpdate();
}

bool C4FullScreen::ViewportCheck()
{
	// Not active
	if (!Active)
	{
		return false;
	}


	// Determine film mode
	bool is_film_mode = (C4Game::Active().C4S.Head.Replay && C4Game::Active().C4S.Head.Film);

	// Check viewports
	C4Player *player;
	switch (C4Application::Instance().Viewports.GetViewportCount())
	{
		// No viewports: create no-owner viewport
	case 0:
		{
			int player_count = NO_OWNER;
			// Film mode: create viewport for first player (instead of no-owner)
			if (is_film_mode)
			{
				if ((player = C4Game::Active().Players.First))
				{
					player_count = player->Number;
				}
			}
			// Create viewport
			C4Application::Instance().Viewports.CreateViewport(player_count, player_count == NO_OWNER);
			// Non-film (observer mode)
			if (!is_film_mode)
			{
				// Activate mouse control
				C4Game::Active().MouseControl.Init(player_count);
				// Display message for how to open observer menu (this message will be cleared if any owned viewport opens)
				std::string key = FormatString("<c ffff00><%s></c>", GetKeyboardInputName("FullscreenMenuOpen", false).c_str());
				C4Application::Instance().GraphicsSystem.FlashMessage(FormatString(LoadResStr("IDS_MSG_PRESSORPUSHANYGAMEPADBUTT"), key.c_str()).c_str());
			}
		}
		break;
		// One viewport: do nothing
	case 1:
		break;
		// More than one viewport: remove all no-owner viewports
	default:
		C4Application::Instance().Viewports.CloseViewport(NO_OWNER, true);
		break;
	}
	// Look for no-owner viewport
	C4Viewport *no_owner_viewport = C4Application::Instance().Viewports.GetViewport(NO_OWNER);
	// No no-owner viewport found
	if (!no_owner_viewport)
	{
		// Close any open fullscreen menu
		CloseMenu();
	}
	// No-owner viewport present
	else
	{
		// movie mode: player present, and no valid viewport assigned?
		if (C4Game::Active().C4S.Head.Replay && C4Game::Active().C4S.Head.Film && (player = C4Game::Active().Players.First))
		{
			// assign viewport to joined player
			no_owner_viewport->Init(player->Number, true);
		}
	}
	// Done
	return true;
}

bool C4FullScreen::KeyEscape()
{
	// Close any open local player menu before falling back to the abort dialog.
	bool closedMenu = false;
	const int32_t cancelCtrl = C4Game::Active().PlayerControlDefs.GetControlIndexByIdentifier("CancelMenu");
	for (C4Player *pPlr = C4Game::Active().Players.First; pPlr; pPlr = pPlr->Next)
	{
		if (!pPlr->LocalControl) continue;
		if (pPlr->HasActiveMenu())
		{
			pPlr->Menu->Control(COM_MenuClose, 0);
			closedMenu = true;
		}
		else if (pPlr->Cursor && pPlr->Cursor->Menu && pPlr->Cursor->Menu->IsActive())
		{
			pPlr->Cursor->Menu->Control(COM_MenuClose, 0);
			closedMenu = true;
		}
		else if (C4Game::Active().ScriptGuiRoot && C4Game::Active().ScriptGuiRoot->GetActiveMainWindow(pPlr->Number))
		{
			if (cancelCtrl != CON_None)
			{
				auto pControlPacket = std::make_unique<C4ControlPlayerControl>(pPlr->Number, C4PlayerControl::CONS_Down, C4KeyEventData());
				pControlPacket->AddControl(cancelCtrl, C4PlayerControlAssignment::CTM_Default);
				C4Game::Active().Input.Add(CID_PlrControl, std::move(pControlPacket));
				closedMenu = true;
			}
		}
	}
	if (closedMenu)
		return true;
	return ShowAbortDlg();
}

bool C4FullScreen::ShowAbortDlg()
{
	// abort dialog already shown
	if (C4AbortGameDialog::IsShown())
	{
		return false;
	}
	// not while game over dialog is open
	if (C4GameOverDlg::IsShown())
	{
		return false;
	}
	// show abort dialog
	return C4Application::Instance().pGUI->ShowRemoveDlg(new C4AbortGameDialog());
}

bool C4FullScreen::ActivateMenuMain()
{
	// Not during game over dialog
	if (C4GameOverDlg::IsShown())
	{
		return false;
	}
	// Close previous
	CloseMenu();
	// Open menu
	MainMenu = std::make_unique<C4MainMenu>();
	return MainMenu->ActivateMain(NO_OWNER);
}

void C4FullScreen::CloseMenu()
{
	if (MainMenu)
	{
		if (MainMenu->IsActive())
		{
			MainMenu->Close(false);
		}
		MainMenu.reset();
	}
}

void C4FullScreen::PerformUpdate()
{
	C4Application::Instance().GraphicsSystem.Execute();
}

bool C4FullScreen::MenuKeyControl(uint8_t command)
{
	if (MainMenu)
	{
		return MainMenu->KeyControl(command);
	}
	return false;
}
