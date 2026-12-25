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

/* Operates viewports, message board and draws the game */

#include "C4Include.h"
#include "config/C4Config.h"
#include "game/C4Game.h"
#include "c4group/C4Language.h"
#include "C4ForbidLibraryCompilation.h"
#include "game/C4GraphicsSystem.h"

#include "control/C4PlayerInfo.h"
#include "editor/C4Console.h"
#include "game/C4Application.h"
#include "game/C4FullScreen.h"
#include "game/C4Viewport.h"
#include "graphics/C4Draw.h"
#include "graphics/C4Shader.h"
#include "graphics/C4GraphicsResource.h"
#include "graphics/StdPNG.h"
#include "gui/C4Gui.h"
#include "gui/C4LoaderScreen.h"
#include "landscape/C4Landscape.h"
#include "landscape/C4Sky.h"
#include "network/C4Network2.h"
#include "object/C4GameObjects.h"

static const int MAX_BACKGROUND_FPS = 5;

C4GraphicsSystem::C4GraphicsSystem()
{
	Default();
}

C4GraphicsSystem::~C4GraphicsSystem()
{
	Clear();
}

bool C4GraphicsSystem::Init()
{
	// Success
	return true;
}

void C4GraphicsSystem::Clear()
{
	// Clear message board
	MessageBoard.reset();
	// clear loader
	pLoaderScreen.reset();
	// Close viewports
	C4Application::Instance().Viewports.Clear();
	// No debug stuff
	DeactivateDebugOutput();
}

bool C4GraphicsSystem::StartDrawing()
{
	// only if ddraw is ready
	if (!C4Application::Instance().pDraw)
	{
		return false;
	}
	if (!C4Application::Instance().pDraw->Active)
	{
		return false;
	}

	// if nobody can see the window, draw no more than MAX_BACKGROUND_FPS frames per second
	if (C4Application::Instance().pWindow && C4Application::Instance().pWindow->IsConcealed() && (C4TimeMilliseconds::Now() - lastFrame) < 1000 / MAX_BACKGROUND_FPS)
	{
		return false;
	}
	
	// drawing OK
	return true;
}

void C4GraphicsSystem::FinishDrawing()
{
	if (!C4Application::Instance().isEditor)
	{
		C4Application::Instance().FullScreen.pSurface->PageFlip();
	}
	lastFrame = C4TimeMilliseconds::Now();
	bDidDrawLastFrame = true;
	cRenderFPS++;
}

void C4GraphicsSystem::OnSec1Timer()
{
	RenderFPS = cRenderFPS;
	cRenderFPS = 0;
}

void C4GraphicsSystem::Tick()
{
	if (MessageBoard)
	{
		MessageBoard->Tick();
	}
	if (FlashMessageTime > 0 && !C4Application::Instance().isEditor)
	{
		FlashMessageTime--;
		if (!FlashMessageTime)
		{
			InvalidateBg();
		}
	}
}

void C4GraphicsSystem::Execute()
{
	bDidDrawLastFrame = false;
	// Shutting down: keep the last frame on screen. Startup dialogs may already be closed, so
	// drawing now would briefly show the loader screen behind them.
	if (C4Application::Instance().fQuitMsgReceived)
	{
		return;
	}
	// activity check
	if (!StartDrawing())
	{
		return;
	}
	C4Shader::UpdateFrameTime();

	bool did_draw_background = false;

	// If lobby running, message board only (page flip done by startup message board)
	if (!C4Application::Instance().pGUI->HasFullscreenDialog(true)) // allow for message board behind GUI
	{
		if (C4Application::Instance().Network.isLobbyActive() || !C4Game::Active().IsRunning)
		{
			if (!C4Application::Instance().isEditor)
			{
				// Message board
				if (iRedrawBackground)
				{
					ClearFullscreenBackground();
				}
				MessageBoard->Execute();
				if (!C4GUI::IsActive())
				{
					FinishDrawing();
					return;
				}
				did_draw_background = true;
			}
		}
	}

	// fullscreen GUI?
	if (!C4Application::Instance().isEditor && C4GUI::IsActive() && (C4Application::Instance().pGUI->HasFullscreenDialog(false) || !C4Game::Active().IsRunning))
	{
		if (!did_draw_background && iRedrawBackground)
		{
			ClearFullscreenBackground();
		}
		C4Application::Instance().pGUI->Render(!did_draw_background);
		FinishDrawing();
		return;
	}


	// While initial local user players are still queued to join on the first tick,
	// keep the screen black instead of flashing the temporary NO_OWNER viewport.
	if (!C4Application::Instance().isEditor && C4Game::Active().IsRunning && C4Game::Active().FrameCounter <= 1
	    && C4Application::Instance().Viewports.GetViewportCount() == 1 && C4Application::Instance().Viewports.GetViewport(NO_OWNER))
	{
		if (C4ClientPlayerInfos *local_infos = C4Game::Active().PlayerInfos.GetInfoByClientID(C4Application::Instance().Control.ClientID()))
		{
			for (int32_t i = 0; i < local_infos->GetPlayerCount(); ++i)
			{
				C4PlayerInfo *info = local_infos->GetPlayerInfo(i);
				if (info && info->GetType() == C4PT_User && info->HasJoinPending())
				{
					C4Application::Instance().pDraw->FillBG(0);
					FinishDrawing();
					return;
				}
			}
		}
	}

	// Reset object audibility
	C4Game::Active().Objects.ResetAudibility();

	// some hack to ensure the mouse is drawn after a dialog close and before any
	// movement messages
	if (!C4GUI::IsActive() || C4Game::Active().MultiMouse.UsesRawInput())
	{
		C4Application::Instance().pGUI->SetMouseInGUI(false, false);
	}

	// Viewports
	C4Application::Instance().Viewports.Execute(!C4Application::Instance().isEditor && iRedrawBackground);
	if (iRedrawBackground)
	{
		--iRedrawBackground;
	}

	if (!C4Application::Instance().isEditor)
	{
		// Boards and messages are drawn in GUI coordinates
		ZoomDataStackItem zoom(0.0f, 0.0f, C4GUI::GetZoom());

		// Upper board
		UpperBoard.Execute();

		// Message board
		MessageBoard->Execute();

		// Help & Messages
		DrawHelp();
		DrawHoldMessages();
		DrawFlashMessage();
	}

	// InGame-GUI
	if (C4GUI::IsActive())
	{
		C4Application::Instance().pGUI->Render(false);
	}
	C4Game::Active().MultiMouse.Draw(C4Application::Instance().FullScreen.pSurface.get());

	// done
	FinishDrawing();
}

void C4GraphicsSystem::Default()
{
	MessageBoard = std::make_unique<C4MessageBoard>();
	InvalidateBg();
	ShowVertices = false;
	ShowAction = false;
	ShowCommand = false;
	ShowEntrance = false;
	ShowPathfinder = false;
	ShowNetstatus = false;
	Show8BitSurface = 0;
	ShowLights = false;
	ShowMenuInfo = false;
	ShowHelp = false;
	FlashMessageText.clear();
	FlashMessageTime = 0;
	FlashMessageX = 0;
	FlashMessageY = 0;
	RenderAlpha = 1.0f;
	RenderFPS = 0;
	cRenderFPS = 0;
	bDidDrawLastFrame = false;
	pLoaderScreen.reset();
}

void C4GraphicsSystem::ClearFullscreenBackground()
{
	C4Application::Instance().pDraw->FillBG(0);
	--iRedrawBackground;
}

bool C4GraphicsSystem::InitLoaderScreen(const char *image_name)
{
	// create new loader; overwrite current only if successful
	auto loader = std::make_unique<C4LoaderScreen>();
	loader->SetBlackScreen(false);
	if (!loader->Init(image_name))
	{
		return false;
	}
	pLoaderScreen = std::move(loader);
	// done, success
	return true;
}

void C4GraphicsSystem::EnableLoaderDrawing()
{
	// reset black screen loader flag
	if (pLoaderScreen)
	{
		pLoaderScreen->SetBlackScreen(false);
	}
}

bool C4GraphicsSystem::SaveScreenshot(bool save_all, float zoom_factor_all)
{
	// Find a unique screenshot filename by iterating over all possible names
	// Keep static counter so multiple screenshots in succession do not use same filename even if the background thread hasn't started writing the file yet
	std::string filename;
	static int32_t screenshot_index = 1;
	const char *filepath = nullptr;
	do
	{
		filename = FormatString("Screenshot%03i.png", screenshot_index++);
	}
	while (FileExists(filepath = C4Config::Active().AtScreenshotPath(filename.c_str())));

	// log if successful/where it has been stored
	bool can_save = DoSaveScreenshot(save_all, filepath, zoom_factor_all);
	if (!can_save)
	{
		LogF(LoadResStr("IDS_PRC_SCREENSHOTERROR"), C4Config::Active().AtUserDataRelativePath(C4Config::Active().AtScreenshotPath(filename.c_str())));
	}
	else
	{
		LogF(LoadResStr("IDS_PRC_SCREENSHOT"), C4Config::Active().AtUserDataRelativePath(C4Config::Active().AtScreenshotPath(filename.c_str())));
	}

	// return success
	return !!can_save;
}

bool C4GraphicsSystem::DoSaveScreenshot(bool save_all, const char *filename, float zoom_factor_all)
{
	// Fullscreen only
	if (C4Application::Instance().isEditor)
	{
		Log(LoadResStr("IDS_PRC_SCREENSHOTERROREDITOR"));
		return false;
	}

	// back surface must be present
	if (!C4Application::Instance().FullScreen.pSurface)
	{
		return false;
	}

	// save landscape
	if (save_all)
	{
		// Always capture exact simulation tick state (no sub-tick interpolation)
		struct ScopedRenderAlpha
		{
			C4GraphicsSystem &sys;
			float prev;
			ScopedRenderAlpha(C4GraphicsSystem &s, float val) : sys(s), prev(s.RenderAlpha) { sys.RenderAlpha = val; }
			~ScopedRenderAlpha() { sys.RenderAlpha = prev; }
		} force_exact_tick(*this, 1.0f);

		// Create full map screenshots at zoom 2x. Fractional zooms (like 1.7x) should work but might cause some trouble at screen borders.
		float zoom = zoom_factor_all;

		// get viewport to draw in
		C4Viewport *viewport = C4Application::Instance().Viewports.GetFirstViewport();
		if (!viewport)
		{
			return false;
		}

		// create image large enough to hold the landscape
		auto png = std::make_unique<CPNGFile>();
		int32_t lWdt = C4Game::Active().Landscape.GetWidth() * zoom;
		int32_t lHgt = C4Game::Active().Landscape.GetHeight() * zoom;
		if (!png->Create(lWdt, lHgt, false))
		{
			return false;
		}

		// get backbuffer size
		int32_t bkWdt = C4GUI::GetScreenPixelWdt();
		int32_t bkHgt = C4GUI::GetScreenPixelHgt();
		if (!bkWdt || !bkHgt)
		{
			return false;
		}

		// facet for blitting
		C4TargetFacet bkFct;
		// mark background to be redrawn
		InvalidateBg();
		// draw on one big viewport
		viewport->SetOutputSize(0, 0, 0, 0, bkWdt, bkHgt);
		// backup and clear sky parallaxity
		int32_t SkyParX = C4Game::Active().Landscape.GetSky().ParX;
		C4Game::Active().Landscape.GetSky().ParX = 10;
		int32_t SkyParY = C4Game::Active().Landscape.GetSky().ParY;
		C4Game::Active().Landscape.GetSky().ParY = 10;

		// backup and clear viewport borders
		FLOAT_RECT vp_borders = { viewport->BorderLeft, viewport->BorderRight, viewport->BorderTop, viewport->BorderBottom };
		viewport->BorderLeft = viewport->BorderRight = viewport->BorderTop = viewport->BorderBottom = 0.0f;

		// temporarily change viewport player
		int32_t viewport_player = viewport->Player;
		viewport->Player = NO_OWNER;

#ifdef OC_PLATFORM_WEB
		std::vector<uint8_t> rgba_row(static_cast<size_t>(bkWdt) * 4);
#endif
		// blit all tiles needed
		for (int32_t iY = 0; iY < lHgt; iY += bkHgt)
		{
			for (int32_t iX = 0; iX < lWdt; iX += bkWdt)
			{
				// get max width/height
				int32_t bkWdt2 = bkWdt;
				int32_t bkHgt2 = bkHgt;
				if (iX + bkWdt2 > lWdt)
				{
					bkWdt2 -= iX + bkWdt2 - lWdt;
				}
				if (iY + bkHgt2 > lHgt)
				{
					bkHgt2 -= iY + bkHgt2 - lHgt;
				}
				// update facet
				bkFct.Set(C4Application::Instance().FullScreen.pSurface.get(), 0, 0, ceil(float(bkWdt2)/zoom), ceil(float(bkHgt2)/zoom), iX/zoom, iY/zoom, zoom, 0, 0);
				// draw there
				viewport->Draw(bkFct, true, false);
#ifndef OC_PLATFORM_WEB
				// The browser reads the framebuffer before yielding the frame.
				C4Application::Instance().FullScreen.pSurface->PageFlip();
				C4Application::Instance().FullScreen.pSurface->PageFlip();
#endif

				// get output (locking primary!)
				if (C4Application::Instance().FullScreen.pSurface->Lock())
				{
					// transfer each pixel - slooow...
					for (int32_t iY2 = 0; iY2 < bkHgt2; ++iY2)
					{
#if defined(OC_PLATFORM_WEB)
						glReadPixels(0, C4Application::Instance().FullScreen.pSurface->Hgt - iY2 - 1, bkWdt2, 1,
						             GL_RGBA, GL_UNSIGNED_BYTE, rgba_row.data());
						auto *bgr = reinterpret_cast<uint8_t *>(png->GetRow(iY + iY2)) + iX * 3;
						for (int32_t x = 0; x < bkWdt2; ++x)
						{
							bgr[x * 3] = rgba_row[x * 4 + 2];
							bgr[x * 3 + 1] = rgba_row[x * 4 + 1];
							bgr[x * 3 + 2] = rgba_row[x * 4];
						}
#elif !defined(USE_CONSOLE)
						glReadPixels(0, C4Application::Instance().FullScreen.pSurface->Hgt - iY2 - 1, bkWdt2, 1, GL_BGR, GL_UNSIGNED_BYTE, reinterpret_cast<uint8_t *>(png->GetRow(iY + iY2)) + iX * 3);
#else
						for (int32_t iX2 = 0; iX2 < bkWdt2; ++iX2)
						{
							png->SetPix(iX + iX2, iY + iY2, C4Application::Instance().FullScreen.pSurface->GetPixDw(iX2, iY2, false));
						}
#endif
					}
					// done; unlock
					C4Application::Instance().FullScreen.pSurface->Unlock();
					// This can take a long time and we would like to pump messages
					// However, we're currently hogging the primary surface and horrible things might happen if we do that, including initiation of another screenshot
					// The only thing that can be safely run is music (sound could play but that would just make them out of sync of the game)
					C4Application::Instance().MusicSystem.Execute(true);
				}
			}
		}

		// restore viewport player
		viewport->Player = viewport_player;
		// restore viewport borders
		viewport->BorderLeft = vp_borders.left;
		viewport->BorderTop = vp_borders.top;
		viewport->BorderRight = vp_borders.right;
		viewport->BorderBottom = vp_borders.bottom;

		// restore parallaxity
		C4Game::Active().Landscape.GetSky().ParX = SkyParX;
		C4Game::Active().Landscape.GetSky().ParY = SkyParY;

		// restore viewport size
		C4Application::Instance().Viewports.RecalculateViewports();

		// save!
		CPNGFile::ScheduleSaving(std::move(png), filename);
		return true;
	}
	// Save primary surface in background thread
	return C4Application::Instance().FullScreen.pSurface->SavePNG(filename, false, false, true);
}

void C4GraphicsSystem::DeactivateDebugOutput()
{
	ShowVertices = false;
	ShowAction = false;
	ShowCommand = false;
	ShowEntrance = false;
	ShowPathfinder = false; // allow pathfinder! - why this??
	ShowLights = false;
	Show8BitSurface = 0;
	ShowNetstatus = false;
	ShowMenuInfo = false;
}

void C4GraphicsSystem::DrawHoldMessages()
{
	// Not while a dialog is shown: it usually explains the pause, and the text would shine through it
	if (!C4Application::Instance().isEditor && C4Game::Active().HaltCount && !C4GUI::IsActive())
	{
		C4Application::Instance().pDraw->TextOut("Pause", C4Application::Instance().GraphicsResource.FontRegular, 1.0,
		                           C4Application::Instance().FullScreen.pSurface.get(), C4GUI::GetScreenWdt()/2,
		                           C4GUI::GetScreenHgt()/2 - C4Application::Instance().GraphicsResource.FontRegular.GetLineHeight()*2,
		                           C4Draw::DEFAULT_MESSAGE_COLOR, ACenter);
		OverwriteBg();
	}
}

void C4GraphicsSystem::FlashMessage(const char *message)
{
	// Store message
	FlashMessageText = std::string_view(message).substr(0, C4MaxTitle);
	// Calculate message time
	FlashMessageTime = FlashMessageText.size() * 2;
	// Initial position
	FlashMessageX = -1;
	FlashMessageY = 10;
	// Upper board active: stay below upper board
	if (C4Config::Active().Graphics.UpperBoard)
	{
		FlashMessageY += C4UpperBoard::GetHeight();
	}
	// More than one viewport: try to stay below portraits etc.
	if (C4Application::Instance().Viewports.GetViewportCount() > 1)
	{
		FlashMessageY += 64;
	}
	// New flash message: redraw background (might be drawing one message on top of another)
	InvalidateBg();
}

void C4GraphicsSystem::FlashMessageOnOff(const char *description, bool switch_on)
{
	std::string message = FormatString("%s: %s", description, LoadResStr(switch_on ? "IDS_CTL_ON" : "IDS_CTL_OFF"));
	FlashMessage(message.c_str());
}

void C4GraphicsSystem::DrawFlashMessage()
{
	if (!FlashMessageTime || C4Application::Instance().isEditor)
	{
		return;
	}
	C4Application::Instance().pDraw->TextOut(FlashMessageText.c_str(), C4Application::Instance().GraphicsResource.FontRegular, 1.0, C4Application::Instance().FullScreen.pSurface.get(),
	                           (FlashMessageX==-1) ? C4GUI::GetScreenWdt()/2 : FlashMessageX,
	                           (FlashMessageY==-1) ? C4GUI::GetScreenHgt()/2 : FlashMessageY,
	                           C4Draw::DEFAULT_MESSAGE_COLOR,
	                           (FlashMessageX==-1) ? ACenter : ALeft);
}

void C4GraphicsSystem::DrawHelp()
{
	if (!ShowHelp || C4Application::Instance().isEditor)
	{
		return;
	}
	// viewport area is in screen pixels, the help is drawn in GUI coordinates
	const float gui_zoom = C4GUI::GetZoom();
	int32_t x = static_cast<int32_t>(C4Application::Instance().Viewports.ViewportArea.X / gui_zoom);
	int32_t y = static_cast<int32_t>(C4Application::Instance().Viewports.ViewportArea.Y / gui_zoom);
	int32_t wdt = static_cast<int32_t>(C4Application::Instance().Viewports.ViewportArea.Wdt / gui_zoom);
	std::string text;
	// left coloumn
	text += FormatString("[%s]\n\n", LoadResStr("IDS_CTL_GAMEFUNCTIONS"));
	// main functions
	text += FormatString("<c ffff00>%s</c> - %s\n", GetKeyboardInputName("ToggleShowHelp").c_str(), LoadResStr("IDS_CON_HELP"));
	text += FormatString("<c ffff00>%s</c> - %s\n", GetKeyboardInputName("MusicToggle").c_str(), LoadResStr("IDS_CTL_MUSIC"));
	text += FormatString("<c ffff00>%s</c> - %s\n", GetKeyboardInputName("NetClientListDlgToggle").c_str(), LoadResStr("IDS_DLG_NETWORK"));
	// messages
	std::string strAltChatKey(GetKeyboardInputName("ChatOpen", false, 0));
	text += FormatString("\n<c ffff00>%s/%s</c> - %s\n", GetKeyboardInputName("ChatOpen", false, 1).c_str(), strAltChatKey.c_str(), LoadResStr("IDS_CTL_SENDMESSAGE"));
	text += FormatString("<c ffff00>%s</c> - %s\n", GetKeyboardInputName("MsgBoardScrollUp").c_str(), LoadResStr("IDS_CTL_MESSAGEBOARDBACK"));
	text += FormatString("<c ffff00>%s</c> - %s\n", GetKeyboardInputName("MsgBoardScrollDown").c_str(), LoadResStr("IDS_CTL_MESSAGEBOARDFORWARD"));
	// irc chat
	text += FormatString("\n<c ffff00>%s</c> - %s\n", GetKeyboardInputName("ToggleChat").c_str(), LoadResStr("IDS_CTL_IRCCHAT"));
	// scoreboard
	text += FormatString("\n<c ffff00>%s</c> - %s\n", GetKeyboardInputName("ScoreboardToggle").c_str(), LoadResStr("IDS_CTL_SCOREBOARD"));
	// screenshots
	text += FormatString("\n<c ffff00>%s</c> - %s\n", GetKeyboardInputName("Screenshot").c_str(), LoadResStr("IDS_CTL_SCREENSHOT"));
	text += FormatString("<c ffff00>%s</c> - %s\n", GetKeyboardInputName("ScreenshotEx").c_str(), LoadResStr("IDS_CTL_SCREENSHOTEX"));

	C4Application::Instance().pDraw->TextOut(text.c_str(), C4Application::Instance().GraphicsResource.FontRegular, 1.0, C4Application::Instance().FullScreen.pSurface.get(), x + 128, y + 64, C4Draw::DEFAULT_MESSAGE_COLOR, ALeft);

	// right coloumn
	text.clear();
	// game speed
	text += FormatString("\n\n<c ffff00>%s</c> - %s\n", GetKeyboardInputName("GameSpeedUp").c_str(), LoadResStr("IDS_CTL_GAMESPEEDUP"));
	text += FormatString("<c ffff00>%s</c> - %s\n", GetKeyboardInputName("GameSlowDown").c_str(), LoadResStr("IDS_CTL_GAMESPEEDDOWN"));
	// debug
	text += FormatString("\n\n[%s]\n\n", "Debug");
	text += FormatString("<c ffff00>%s</c> - %s\n", GetKeyboardInputName("DbgModeToggle").c_str(), LoadResStr("IDS_CTL_DEBUGMODE"));
	text += FormatString("<c ffff00>%s</c> - %s\n", GetKeyboardInputName("DbgShowVtxToggle").c_str(), "Entrance+Vertices");
	text += FormatString("<c ffff00>%s</c> - %s\n", GetKeyboardInputName("DbgShowActionToggle").c_str(), "Actions/Commands/Pathfinder/Lights/Menus");
	text += FormatString("<c ffff00>%s</c> - %s\n", GetKeyboardInputName("DbgShow8BitSurface").c_str(), "8-bit surfaces");
	C4Application::Instance().pDraw->TextOut(text.c_str(), C4Application::Instance().GraphicsResource.FontRegular, 1.0, C4Application::Instance().FullScreen.pSurface.get(), x + wdt/2 + 64, y + 64, C4Draw::DEFAULT_MESSAGE_COLOR, ALeft);
}

bool C4GraphicsSystem::ToggleShowNetStatus()
{
	ShowNetstatus = !ShowNetstatus;
	return true;
}

bool C4GraphicsSystem::ToggleShowVertices()
{
	if (!C4Game::Active().DebugMode && !C4Application::Instance().Console.Active)
	{
		FlashMessage(LoadResStr("IDS_MSG_NODEBUGMODE"));
		return false;
	}
	ShowVertices = !ShowVertices;
	ShowEntrance = !ShowEntrance; // vertices and entrance now toggled together
	FlashMessageOnOff("Entrance+Vertices", ShowVertices || ShowEntrance);
	return true;
}

bool C4GraphicsSystem::ToggleShowAction()
{
	if (!C4Game::Active().DebugMode && !C4Application::Instance().Console.Active)
	{
		FlashMessage(LoadResStr("IDS_MSG_NODEBUGMODE"));
		return false;
	}
	if (!(ShowAction || ShowCommand || ShowPathfinder || ShowLights || ShowMenuInfo))
	{
		ShowAction = true;
		FlashMessage("Actions");
	}
	else if (ShowAction)
	{
		ShowAction = false;
		ShowCommand = true;
		FlashMessage("Commands");
	}
	else if (ShowCommand)
	{
		ShowCommand = false;
		ShowPathfinder = true;
		FlashMessage("Pathfinder");
	}
	else if (ShowPathfinder)
	{
		ShowPathfinder = false;
		ShowLights = true;
		FlashMessage("Lights");
	}
	else if (ShowLights)
	{
		ShowLights = false;
		ShowMenuInfo = true;
		FlashMessage("Menu Info");
	}
	else if (ShowMenuInfo)
	{
		ShowMenuInfo = false;
		FlashMessageOnOff("Actions/Commands/Pathfinder/Lights/Menus", false);
	}
	return true;
}

bool C4GraphicsSystem::ToggleShow8BitSurface()
{
	if (!C4Game::Active().DebugMode && !C4Application::Instance().Console.Active)
	{
		FlashMessage(LoadResStr("IDS_MSG_NODEBUGMODE"));
		return false;
	}
	Show8BitSurface = (Show8BitSurface + 1) % 3;
	if (Show8BitSurface == 0)
	{
		FlashMessage("Default view");
	}
	else if (Show8BitSurface == 1)
	{
		FlashMessage("Foreground 8-bit landscape");
	}
	else if (Show8BitSurface == 2)
	{
		FlashMessage("Background 8-bit landscape");
	}
	return true;
}

bool C4GraphicsSystem::ToggleShowHelp()
{
	ShowHelp = !ShowHelp;
	// Turned off? Invalidate background.
	if (!ShowHelp)
	{
		InvalidateBg();
	}
	return true;
}

