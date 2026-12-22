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

/* A viewport to each player */

#include "C4Include.h"
#include "game/C4Application.h"
#include "config/C4Config.h"
#include "game/C4Game.h"
#include "c4group/C4Language.h"
#include "C4ForbidLibraryCompilation.h"
#include "game/C4Viewport.h"
#include "game/C4ViewProjection.h"

#include "editor/C4Console.h"
#include "editor/C4ViewportWindow.h"
#include "game/C4FullScreen.h"
#include "game/C4GraphicsSystem.h"
#include "graphics/C4Draw.h"
#include "graphics/C4GraphicsResource.h"
#include "gui/C4GameMessage.h"
#include "gui/C4MouseControl.h"
#include "gui/C4ScriptGuiWindow.h"
#include "landscape/C4Landscape.h"
#include "landscape/C4PXS.h"
#include "landscape/C4Particles.h"
#include "landscape/C4Sky.h"
#include "landscape/fow/C4FoWRegion.h"
#include "lib/C4Stat.h"
#include "network/C4Network2.h"
#include "object/C4Def.h"
#include "object/C4GameObjects.h"
#include "object/C4Object.h"
#include "object/C4ObjectMenu.h"
#include "player/C4Player.h"
#include "player/C4PlayerList.h"

void C4Viewport::WindowToGame(float x, float y, float &gameX, float &gameY) const
{
	if (GetProjection()) return projection->WindowToGame(x, y, gameX, gameY);
	gameX = viewX + (Zoom ? x / Zoom : 0);
	gameY = viewY + (Zoom ? y / Zoom : 0);
}

const C4ViewProjection *C4Viewport::GetProjection() const
{
	return projection && projection->Active() ? projection.get() : nullptr;
}

void C4Viewport::GameToWindow(float x, float y, float &windowX, float &windowY) const
{
	if (GetProjection()) return projection->GameToWindow(x, y, windowX, windowY);
	windowX = (x - viewX) * Zoom;
	windowY = (y - viewY) * Zoom;
}

// Display angles belong to a specific camera, never to synchronized game state.
float C4Viewport::VisualAngle(float x, float y, float targetX, float targetY) const
{
	float dx, dy;
	if (const auto *mapping = GetProjection())
	{
		float sx, sy, tx, ty;
		mapping->GameToWindow(x, y, sx, sy);
		mapping->GameToWindow(targetX, targetY, tx, ty);
		dx = tx - sx;
		dy = ty - sy;
	}
	else
	{
		const auto &land = C4Landscape::Active();
		dx = land.XAxis.DeltaF(x, targetX);
		dy = land.YAxis.DeltaF(y, targetY);
	}
	if (dx == 0 && dy == 0) return 0;
	const float angle = std::atan2(dx, -dy) * (180.f / float(M_PI));
	return angle < 0 ? angle + 360.f : angle;
}

void C4Viewport::DropFile(const char* filename, float x, float y)
{
	float gx, gy;
	WindowToGame(x, y, gx, gy);
	C4Game::Active().DropFile(filename, gx, gy);
}

bool C4Viewport::UpdateOutputSize(int32_t new_width, int32_t new_height)
{
	if (!pWindow)
	{
		return false;
	}
	// Output size
	C4Rect rect;
	if (new_width)
	{
		rect.x = rect.y = 0;
		rect.Wdt = new_width;
		rect.Hgt = new_height;
	}
	else
	{
#if defined(WITH_QT_EDITOR)
		// Never query the window - size is always passed from Qt.
		return false;
#else
		if (!pWindow->GetSize(&rect))
		{
			return false;
		}
#endif
	}
	OutX = rect.x;
	OutY = rect.y;
	ViewWdt = rect.Wdt;
	ViewHgt = rect.Hgt;
	ScrollView(0,0);
	// Scroll bars
	ScrollBarsByViewPosition();
	// Reset menus
	ResetMenuPositions = true;
	// update internal GL size
	if (pWindow && pWindow->pSurface)
	{
		pWindow->pSurface->UpdateSize(ViewWdt, ViewHgt);
	}
	// Update zoom limits based on new size
	C4Player *player = C4Game::Active().Players.Get(Player);
	if (player)
	{
		player->ZoomLimitsToViewport(this);
	}
	// Done
	return true;
}

C4Viewport::C4Viewport()
{
	Player = 0;
	viewX = viewY = 0;
	targetViewX = targetViewY = 0;
	ViewWdt = ViewHgt = 0;
	BorderLeft = BorderTop = BorderRight = BorderBottom = 0;
	OutX = OutY = ViewWdt = ViewHgt = 0;
	DrawX = DrawY = 0;
	Zoom = 1.0;
	ZoomTarget = 0.0;
	ViewportOpenFrame = 0;
	ZoomLimitMin = ZoomLimitMax = 0; // no limit
	Next = nullptr;
	PlayerLock = true;
	ResetMenuPositions = false;
	viewOffsX = viewOffsY = 0;
	fIsNoOwnerViewport = false;
}

C4Viewport::~C4Viewport()
{
	projection.reset();
	DisableFoW();
	if (pWindow)
	{
		pWindow->pSurface.reset();
		pWindow->Clear();
	}
}

float C4Viewport::GetGUIZoom() const
{
	// Editor viewports: only shrink the HUD in small viewports
	if (C4Application::Instance().isEditor) return Clamp<float>(float(ViewWdt)/1280, 0.5f, 1.0f);
	// Fullscreen: scaled with the screen size
	float zoom = C4Application::Instance().GetHUDScale();
	// Split screen: smaller viewports get a smaller HUD
	const C4Facet &area = C4Application::Instance().Viewports.GetViewportArea();
	if (area.Wdt > 0 && area.Hgt > 0)
		zoom *= Clamp<float>(std::min(float(ViewWdt) / area.Wdt, float(ViewHgt) / area.Hgt), 0.5f, 1.0f);
	return zoom;
}

void C4Viewport::DrawOverlay(C4TargetFacet &cgo, const ZoomData &GameZoom)
{
	// cgo is in GUI coordinates of this viewport
	C4Application::Instance().pDraw->SetZoom(cgo.X, cgo.Y, cgo.Zoom);
	if (!C4Game::Active().C4S.Head.Film || !C4Game::Active().C4S.Head.Replay)
	{
		// Player info
		C4ST_STARTNEW(PInfoStat, "C4Viewport::DrawOverlay: Player Info")
		DrawPlayerInfo(cgo);
		C4ST_STOP(PInfoStat)
		C4ST_STARTNEW(MenuStat, "C4Viewport::DrawOverlay: Menu")
		DrawMenu(cgo);
		C4ST_STOP(MenuStat)
	}

	// Control overlays (if not film/replay)
	if (!C4Game::Active().C4S.Head.Film || !C4Game::Active().C4S.Head.Replay)
	{
		// Mouse control
		auto &game = C4Game::Active();
		auto *mouse = game.GetPlayerMouseControl(Player);
		if (mouse && mouse->IsViewport(this) && !game.MultiMouse.IsSelecting()
		    && (!game.MultiMouse.OwnsGameplay() || game.MultiMouse.UsesRawInput()))
		{
			C4ST_STARTNEW(MouseStat, "C4Viewport::DrawOverlay: Mouse")
			mouse->Draw(cgo, GameZoom);
			// Draw GUI-mouse in EM if active
			if (pWindow)
			{
				C4Application::Instance().pGUI->RenderMouse(cgo);
			}
			C4ST_STOP(MouseStat)
		}
	}
}

void C4Viewport::DrawMenu(C4TargetFacet &cgo0)
{
	// Get player
	C4Player *player = C4Game::Active().Players.Get(Player);

	// for menus, cgo is using GUI-syntax: TargetX/Y marks the drawing offset; x/y/Wdt/Hgt marks the offset rect
	// Menus are GUI dialogs, so they use GUI coordinates (screen pixels divided by the GUI zoom)
	const float gui_zoom = C4GUI::GetZoom();
	C4TargetFacet cgo; cgo.Set(cgo0);
	cgo.X = 0;
	cgo.Y = 0;
	cgo.Wdt = cgo0.Wdt * cgo0.Zoom / gui_zoom;
	cgo.Hgt = cgo0.Hgt * cgo0.Zoom / gui_zoom;
	cgo.TargetX = float(cgo0.X) / gui_zoom;
	cgo.TargetY = float(cgo0.Y) / gui_zoom;
	cgo.Zoom = 1;
	C4Application::Instance().pDraw->SetZoom(0, 0, gui_zoom);

	// Player eliminated
	if (player && player->Eliminated)
	{
		C4Application::Instance().pDraw->TextOut(FormatString(LoadResStr(player->Surrendered ? "IDS_PLR_SURRENDERED" :  "IDS_PLR_ELIMINATED"),player->GetName()).c_str(),
		                           C4Application::Instance().GraphicsResource.FontRegular, 1.0, cgo.Surface,cgo.TargetX+cgo.Wdt/2,cgo.TargetY+2*cgo.Hgt/3,0xfaFF0000,ACenter);
		C4Application::Instance().pDraw->SetZoom(cgo0.X, cgo0.Y, cgo0.Zoom);
		return;
	}

	// Player cursor object menu
	if (player && player->Cursor && player->Cursor->Menu)
	{
		if (ResetMenuPositions)
		{
			player->Cursor->Menu->ResetLocation();
		}
		// if mouse is dragging, make it transparent to easy construction site drag+drop
		bool mouse_dragging = false;
		auto *mouse = C4Game::Active().GetPlayerMouseControl(Player);
		if (mouse && mouse->IsDragging() && mouse->IsViewport(this))
		{
			mouse_dragging = true;
			C4Application::Instance().pDraw->ActivateBlitModulation(0x4fffffff);
		}
		// draw menu
		player->Cursor->Menu->Draw(cgo);
		// reset modulation for dragging
		if (mouse_dragging)
		{
			C4Application::Instance().pDraw->DeactivateBlitModulation();
		}
	}
	// Player menu
	if (player && player->Menu.IsActive())
	{
		if (ResetMenuPositions)
		{
			player->Menu.ResetLocation();
		}
		player->Menu.Draw(cgo);
	}
	// Fullscreen menu
	if (C4Application::Instance().FullScreen.MainMenu && C4Application::Instance().FullScreen.MainMenu->IsActive())
	{
		if (ResetMenuPositions)
		{
			C4Application::Instance().FullScreen.MainMenu->ResetLocation();
		}
		C4Application::Instance().FullScreen.MainMenu->Draw(cgo);
	}

	// Flag done
	ResetMenuPositions = false;

	// restore Zoom
	C4Application::Instance().pDraw->SetZoom(cgo0.X, cgo0.Y, cgo0.Zoom);
}

void C4Viewport::Draw(C4TargetFacet &cgo0, bool draw_game, bool draw_overlay)
{
#ifdef USE_CONSOLE
	// No drawing in console mode
	return;
#endif
	C4TargetFacet cgo; cgo.Set(cgo0);
	ZoomData GameZoom;
	GameZoom.X = cgo.X;
	GameZoom.Y = cgo.Y;
	GameZoom.Zoom = cgo.Zoom;

	// Draw landscape borders
	if (BorderLeft > 0.0f)   C4Application::Instance().pDraw->BlitSurfaceTile(C4Application::Instance().GraphicsResource.fctBackground.Surface, cgo.Surface, DrawX, DrawY, BorderLeft, ViewHgt, -DrawX, -DrawY, nullptr);
	if (BorderTop > 0.0f)    C4Application::Instance().pDraw->BlitSurfaceTile(C4Application::Instance().GraphicsResource.fctBackground.Surface, cgo.Surface, DrawX + BorderLeft, DrawY, ViewWdt - BorderLeft - BorderRight, BorderTop, -DrawX - BorderLeft, -DrawY, nullptr);
	if (BorderRight > 0.0f)  C4Application::Instance().pDraw->BlitSurfaceTile(C4Application::Instance().GraphicsResource.fctBackground.Surface, cgo.Surface, DrawX + ViewWdt - BorderRight, DrawY, BorderRight, ViewHgt, -DrawX - ViewWdt + BorderRight, -DrawY, nullptr);
	if (BorderBottom > 0.0f) C4Application::Instance().pDraw->BlitSurfaceTile(C4Application::Instance().GraphicsResource.fctBackground.Surface, cgo.Surface, DrawX + BorderLeft, DrawY + ViewHgt - BorderBottom, ViewWdt - BorderLeft - BorderRight, BorderBottom, -DrawX - BorderLeft, -DrawY - ViewHgt + BorderBottom, nullptr);

	// Compute non-bordered viewport area
	cgo.X += BorderLeft;
	cgo.Y += BorderTop;
	cgo.Wdt -= (BorderLeft + BorderRight) / cgo.Zoom;
	cgo.Hgt -= (BorderTop + BorderBottom) / cgo.Zoom;
	cgo.TargetX += BorderLeft / Zoom;
	cgo.TargetY += BorderTop / Zoom;

	// Apply Zoom
	GameZoom.X = cgo.X;
	GameZoom.Y = cgo.Y;
	C4Application::Instance().pDraw->SetZoom(GameZoom);

	// Set clipper to integer bounds around floating point viewport region
	const FLOAT_RECT clipRect = { DrawX + BorderLeft, DrawX + ViewWdt - BorderRight, DrawY + BorderTop, DrawY + ViewHgt - BorderBottom };
	const C4Rect& clipRectInt(clipRect);
	C4Application::Instance().pDraw->SetPrimaryClipper(clipRectInt.x, clipRectInt.y, clipRectInt.x + clipRectInt.Wdt - 1, clipRectInt.y + clipRectInt.Hgt - 1);

	last_game_draw_cgo = cgo;

	// Full-map exports stay rectangular. Project the scene before drawing
	// screen-space overlays, including labels anchored to world objects.
	const bool projected = draw_game && draw_overlay && projection && projection->Draw(*this, cgo);
	if (!projected)
		DrawWorld(cgo, draw_game);
	else if (!C4Game::Active().C4S.Head.Film || !C4Game::Active().C4S.Head.Replay)
		C4Game::Active().DrawCrewOverheadText(cgo, Player, projection.get());

	if (draw_overlay)
	{
		// Determine zoom of overlay
		float gui_zoom = GetGUIZoom();
		// now restore complete cgo range for overlay drawing
		C4Application::Instance().pDraw->SetZoom(DrawX, DrawY, gui_zoom);
		C4Application::Instance().pDraw->SetPrimaryClipper(DrawX, DrawY, DrawX+(ViewWdt-1), DrawY+(ViewHgt-1));
		C4TargetFacet gui_cgo;
		gui_cgo.Set(cgo0);

		gui_cgo.X = DrawX;
		gui_cgo.Y = DrawY;
		gui_cgo.Zoom = gui_zoom;
		gui_cgo.Wdt = int(float(ViewWdt)/gui_zoom);
		gui_cgo.Hgt = int(float(ViewHgt)/gui_zoom);
		gui_cgo.TargetX = GetViewX();
		gui_cgo.TargetY = GetViewY();

		last_gui_draw_cgo = gui_cgo;

		// draw custom GUI objects
		C4Game::Active().Objects.ForeObjects.DrawIfCategory(gui_cgo, Player, C4D_Foreground, false);

		// Draw overlay
		C4ST_STARTNEW(OvrStat, "C4Viewport::Draw: Overlay")

		if (!projected && C4Application::Instance().isEditor)
		{
			C4Application::Instance().Console.EditCursor.Draw(cgo);
		}

		// Game messages
		C4ST_STARTNEW(MsgStat, "C4Viewport::DrawOverlay: Messages")
		C4Application::Instance().pDraw->SetZoom(0, 0, 1.0);
		C4Game::Active().Messages.Draw(gui_cgo, cgo, Player, projected ? projection.get() : nullptr);
		C4ST_STOP(MsgStat)

		// ingame menus
		C4ST_STARTNEW(GuiWindowStat, "C4Viewport::DrawOverlay: Menus")
		C4Application::Instance().pDraw->SetZoom(0, 0, 1.0);
		C4Game::Active().ScriptGuiRoot->DrawAll(gui_cgo, Player);
		C4ST_STOP(GuiWindowStat)

		DrawOverlay(gui_cgo, GameZoom);

		// Netstats
		if (C4Application::Instance().GraphicsSystem.ShowNetstatus)
		{
			C4Application::Instance().Network.DrawStatus(gui_cgo);
		}

		C4ST_STOP(OvrStat)

	}

	// Remove zoom n clippers
	C4Application::Instance().pDraw->SetZoom(0, 0, 1.0);
	C4Application::Instance().pDraw->NoPrimaryClipper();

}

void C4Viewport::DrawWorld(C4TargetFacet &cgo, bool draw_game, C4ViewProjection *mapping)
{
	// Preserve plane order across images. Sky, light map, terrain and the
	// screen-space overlay each have a single pass for the whole viewport.
	const auto &land = C4Landscape::Active();
	auto drawImages = [&](auto draw)
	{
		if (!land.Wraps()) { draw(cgo); return; }
		// Include particle extents and text anchored just outside the view.
		constexpr int margin = 128;
		land.ForEachImage(cgo.TargetX, cgo.TargetY, cgo.Wdt, cgo.Hgt,
		                  -margin, -margin, land.GetWidth() + margin, land.GetHeight() + margin,
		                  [&](int dx, int dy)
		{
			C4TargetFacet image;
			image.Set(cgo);
			image.TargetX -= dx;
			image.TargetY -= dy;
			draw(image);
		});
	};

	if (draw_game)
	{
		// --- activate FoW here ---

		// Render FoW only if active for player
		C4Player *player = C4Game::Active().Players.Get(Player);
		C4FoWRegion* FoW = nullptr;
		if (player && player->fFogOfWar)
		{
			FoW = this->pFoW.get();
		}

		// Update FoW
		if (FoW)
		{
			// Viewport region in landscape coordinates
			const FLOAT_RECT vpRect = { cgo.TargetX, cgo.TargetX + cgo.Wdt, cgo.TargetY, cgo.TargetY + cgo.Hgt };
			// Region in which the light is calculated
			// At the moment, just choose integer coordinates to surround the viewport
			const C4Rect lightRect(vpRect);
			if (!lightRect.Wdt || !lightRect.Hgt)
			{
				// Do not bother initializing FoW on empty region; would cause errors in drawing proc
				FoW = nullptr;
			}
			else
			{
				FoW->Update(lightRect, vpRect);

				if (!FoW->Render())
				{
					// If FoW init fails, do not set it for further drawing
					FoW = nullptr;
				}
			}
		}

		C4Application::Instance().pDraw->SetFoW(FoW);

		C4ST_STARTNEW(SkyStat, "C4Viewport::Draw: Sky")
			C4Game::Active().Landscape.GetSky().Draw(cgo);
		C4ST_STOP(SkyStat)

			C4Game::Active().Objects.Draw(cgo, Player, -2147483647 - 1 /* INT32_MIN */, 0, mapping);

		// Draw Landscape
		C4ST_STARTNEW(LandStat, "C4Viewport::Draw: Landscape")
			C4Game::Active().Landscape.Draw(cgo, FoW);
		C4ST_STOP(LandStat)

		// draw PXS (unclipped!)
		C4ST_STARTNEW(PXSStat, "C4Viewport::Draw: PXS")
			drawImages([&](C4TargetFacet &image) { C4Game::Active().PXS.Draw(image); });
		C4ST_STOP(PXSStat)

		// Draw objects which are behind the particle plane.
		const int particlePlane = 900;
		C4ST_STARTNEW(ObjStat, "C4Viewport::Draw: Objects (1)")
			C4Game::Active().Objects.Draw(cgo, Player, 1, particlePlane, mapping);
		C4ST_STOP(ObjStat)

		// Draw global dynamic particles on a specific Plane
		// to enable scripters to put objects both behind and in front of particles.
		C4ST_STARTNEW(PartStat, "C4Viewport::Draw: Dynamic Particles")
			drawImages([&](C4TargetFacet &image) { C4Game::Active().Particles.DrawGlobalParticles(image); });
		C4ST_STOP(PartStat)

		// Now the remaining objects in front of the particles (e.g. GUI elements)
		C4ST_STARTNEW(Obj2Stat, "C4Viewport::Draw: Objects (2)")
			C4Game::Active().Objects.Draw(cgo, Player, particlePlane + 1, 2147483647 /* INT32_MAX */, mapping);
		C4ST_STOP(Obj2Stat)

		// Draw everything else without FoW
		C4Application::Instance().pDraw->SetFoW(nullptr);
	}
	else
	{
		C4Application::Instance().pDraw->DrawBoxDw(cgo.Surface, cgo.X, cgo.Y, cgo.X + cgo.Wdt, cgo.Y + cgo.Hgt, 0xff000000);
	}

	// Draw PathFinder
	if (C4Application::Instance().GraphicsSystem.ShowPathfinder)
	{
		drawImages([&](C4TargetFacet &image) { C4Game::Active().PathFinder.Draw(image); });
	}

	// Projected views draw these labels after compositing.
	if (!mapping && (!C4Game::Active().C4S.Head.Film || !C4Game::Active().C4S.Head.Replay))
	{
		drawImages([&](C4TargetFacet &image) { C4Game::Active().DrawCrewOverheadText(image, Player); });
	}

	// Lights overlay
	if (C4Application::Instance().GraphicsSystem.ShowLights && pFoW)
	{
		pFoW->Render(&cgo);
	}

	// Project editor handles with the world, including copies across the seam.
	if (mapping && C4Application::Instance().isEditor)
		drawImages([&](C4TargetFacet &image) { C4Application::Instance().Console.EditCursor.Draw(image); });
}

void C4Viewport::BlitOutput()
{
	if (pWindow)
	{
		C4Rect src, dst;
		src.x = DrawX; src.y = DrawY;  src.Wdt = ViewWdt; src.Hgt = ViewHgt;
		dst.x = OutX;  dst.y = OutY;   dst.Wdt = ViewWdt; dst.Hgt = ViewHgt;
		pWindow->pSurface->PageFlip(&src, &dst);
	}
}

void C4Viewport::Execute()
{
	// Adjust position
	AdjustZoomAndPosition();
	// Current graphics output
	C4TargetFacet cgo;
	C4Surface *target = pWindow ? pWindow->pSurface.get() : C4Application::Instance().FullScreen.pSurface.get();
	cgo.Set(target,DrawX,DrawY,float(ViewWdt)/Zoom,float(ViewHgt)/Zoom,GetViewX(),GetViewY(),Zoom);
	C4Application::Instance().pDraw->PrepareRendering(target);
	// Load script uniforms from Global.Uniforms
	auto uniform_pop = C4Application::Instance().pDraw->scriptUniform.Push(C4AulScriptEngine::Active().GameScript.ScenPropList.getPropList());
	// Do not spoil game contents on owner-less viewport
	bool draw_game = true;
	if (Player == NO_OWNER)
	{
		if (!C4Application::Instance().isEditor && !C4Game::Active().DebugMode)
		{
			if (!C4Application::Instance().Network.isEnabled() || !C4Application::Instance().Network.Clients.GetLocal() || !C4Application::Instance().Network.Clients.GetLocal()->isObserver())
			{
				if (C4Game::Active().PlayerInfos.GetJoinIssuedPlayerCount() > 0) // free scrolling allowed if the scenario was started explicitely without players to inspect the landscape
				{
					if (C4Game::Active().C4S.Landscape.Secret)
					{
						draw_game = false;
					}
				}
			}
		}
	}
	// Draw
	Draw(cgo, draw_game, true);
	// Blit output
	BlitOutput();
}

/* This method is called whenever the viewport size is changed. Thus, its job 
   is to recalculate the zoom and zoom limits with the new values for ViewWdt
   and ViewHgt. */
void C4Viewport::CalculateZoom()
{
	// Zoom is only initialized by player or global setting during viewport creation time, because after that
	// the player may have changed to another preferred zoom.
	// However, viewports may change multiple times during startup (because of NO_OWNER viewport being deleted
	// and possible other player joins). So check by frame counter. Zoom changes done in paused mode on the
	// player init frame will be lost, but that should not be a problem.
	if(ViewportOpenFrame >= C4Game::Active().FrameCounter)
	{
		InitZoom();
	}

	C4Player *player = C4Game::Active().Players.Get(Player);
	if (player)
	{
		player->ZoomLimitsToViewport(this);
	}
	else
	{
		SetZoomLimits(0.8*std::min<float>(float(ViewWdt)/C4Game::Active().Landscape.GetWidth(),float(ViewHgt)/C4Game::Active().Landscape.GetHeight()), 8);
	}

}

void C4Viewport::InitZoom()
{
	C4Player *player = C4Game::Active().Players.Get(Player);
	if (player)
	{
		player->ZoomToViewport(this, true);
	}
	else
	{
		ZoomTarget = std::max<float>(float(ViewWdt)/C4Game::Active().Landscape.GetWidth(), 1.0f);
		Zoom = ZoomTarget;
	}
}

void C4Viewport::ChangeZoom(float by_factor)
{
	ZoomTarget *= by_factor;
	if (ZoomLimitMin && ZoomTarget < ZoomLimitMin) ZoomTarget = ZoomLimitMin;
	if (ZoomLimitMax && ZoomTarget > ZoomLimitMax) ZoomTarget = ZoomLimitMax;
}

void C4Viewport::SetZoom(float to_value, bool direct)
{
	ZoomTarget = to_value;
	if (Player != NO_OWNER || !C4Application::Instance().isEditor)
	{
		if (ZoomLimitMin && ZoomTarget < ZoomLimitMin)
		{
			ZoomTarget = ZoomLimitMin;
		}
		if (ZoomLimitMax && ZoomTarget > ZoomLimitMax)
		{
			ZoomTarget = ZoomLimitMax;
		}
	}
	// direct: Set zoom without scrolling to it
	if (direct)
	{
		Zoom = ZoomTarget;
	}
}

void C4Viewport::SetZoomLimits(float to_min_zoom, float to_max_zoom, bool default_min)
{
	if (projection && default_min)
		to_min_zoom = projection->DefaultMinZoom(to_min_zoom, ViewWdt, ViewHgt);
	ZoomLimitMin = to_min_zoom;
	ZoomLimitMax = to_max_zoom;
	if (ZoomLimitMax && ZoomLimitMax < ZoomLimitMin)
	{
		ZoomLimitMax = ZoomLimitMin;
	}
	ChangeZoom(1); // Constrains zoom to limit.
}

float C4Viewport::GetZoomByViewRange(int32_t size_x, int32_t size_y) const
{
	// set zoom such that both size_x and size_y are guarantueed to fit into the viewport range
	// determine whether zoom is to be calculated by x or by y
	bool zoom_by_y = false;
	if (size_x && size_y)
	{
		zoom_by_y = (size_y * ViewWdt > size_x * ViewHgt);
	}
	else if (size_y)
	{
		// no x size passed - zoom by y
		zoom_by_y = true;
	}
	else
	{
		// 0/0 size passed - zoom to default
		if (!size_x)
		{
			size_x = C4VP_DefViewRangeX * 2;
		}
		zoom_by_y = false;
	}
	// zoom calculation
	if (zoom_by_y)
	{
		return float(ViewHgt) / size_y;
	}
	else
	{
		return float(ViewWdt) / size_x;
	}
}

void C4Viewport::SetZoom(float zoom_value)
{
	Zoom = zoom_value;
	// also set target to prevent zoom from changing back
	ZoomTarget = zoom_value;
}

void C4Viewport::AdjustZoomAndPosition()
{
	// Compute frame-rate-independent delta in 38 Hz simulation tick units
	// so camera zoom and smooth scrolling move at the same speed at 38, 60, 120, 144+ FPS.
	const auto now = std::chrono::steady_clock::now();
	float dt_ticks = 1.0f;
	if (hasLastAdjustTime)
	{
		const float dt_sec = std::chrono::duration<float>(now - lastAdjustTime).count();
		constexpr float kRefTickSec = 0.026f; // 26 ms nominal simulation tick
		dt_ticks = Clamp(dt_sec, 0.0f, 0.1f) / kRefTickSec;
	}
	lastAdjustTime = now;
	hasLastAdjustTime = true;

	// Move zoom towards target zoom
	if (ZoomTarget < 0.000001f)
	{
		CalculateZoom();
	}
	// Change Zoom

	if (Zoom != ZoomTarget && dt_ticks > 0.0f)
	{
		float DeltaZoom = Zoom / ZoomTarget;
		if (DeltaZoom < 1)
		{
			DeltaZoom = 1 / DeltaZoom;
		}

		// Minimal Zoom change factor (frame-rate independent; identical at dt_ticks == 1.0)
		const float Z0 = std::pow(static_cast<float>(C4GFX_ZoomStep), dt_ticks / 8.0f);

		// We change zoom based on (logarithmic) distance of current zoom
		// to target zoom. The greater the distance the more we adjust the
		// zoom in one frame. There is a minimal zoom change Z0 to make sure
		// we reach ZoomTarget in finite time.
		const float exp_step = 1.0f - std::pow(7.0f / 8.0f, dt_ticks);
		float ZoomAdjustFactor = Z0 * std::pow(DeltaZoom, exp_step);

		if (Zoom == 0)
		{
			Zoom = ZoomTarget;
		}
		else
		{
			// Remember old viewport center
			float view_mid_x = this->viewX + float(this->ViewWdt) / Zoom / 2.0f;
			float view_mid_y = this->viewY + float(this->ViewHgt) / Zoom / 2.0f;

			if (Zoom < ZoomTarget)
			{
				Zoom = std::min(Zoom * ZoomAdjustFactor, ZoomTarget);
			}
			if (Zoom > ZoomTarget)
			{
				Zoom = std::max(Zoom / ZoomAdjustFactor, ZoomTarget);
			}

			// Restore new viewport center
			this->viewX = view_mid_x - float(this->ViewWdt) / Zoom / 2.0f;
			this->viewY = view_mid_y - float(this->ViewHgt) / Zoom / 2.0f;
		}
	}
	// Adjust position
	AdjustPosition(false, dt_ticks);
}

void C4Viewport::AdjustPosition(bool immediate, float dt_ticks)
{
	if (ViewWdt == 0 || ViewHgt == 0)
	{
		// zero-sized viewport, possibly minimized editor window
		// don't do anything then
		return;
	}

	assert(Zoom > 0);
	assert(ZoomTarget > 0);

	float ViewportScrollBorder = fIsNoOwnerViewport ? 0 : float(C4ViewportScrollBorder);
	C4Player *player = C4Game::Active().Players.Get(Player);

	// View position
	if (PlayerLock && ValidPlr(Player))
	{
		float scrollRange = 0;
		float extraBoundsX = 0;
		float extraBoundsY = 0;

		// target view position (landscape coordinates; interpolated for smooth high-FPS camera tracking)
		float targetCenterViewX = immediate ? fixtof(player->ViewX) : player->GetRenderViewX();
		float targetCenterViewY = immediate ? fixtof(player->ViewY) : player->GetRenderViewY();

		if (player->ViewMode == C4PVM_Scrolling)
		{
			extraBoundsX = extraBoundsY = ViewportScrollBorder;
		}
		else
		{
			scrollRange = std::min(ViewWdt/(10*Zoom),ViewHgt/(10*Zoom));

			// if view is close to border, allow scrolling
			if (targetCenterViewX < ViewportScrollBorder)
			{
				extraBoundsX = std::min<float>(ViewportScrollBorder - targetCenterViewX, ViewportScrollBorder);
			}
			else if (targetCenterViewX >= C4Game::Active().Landscape.GetWidth() - ViewportScrollBorder)
			{
				extraBoundsX = std::min<float>(targetCenterViewX - C4Game::Active().Landscape.GetWidth(), 0) + ViewportScrollBorder;
			}
			if (targetCenterViewY < ViewportScrollBorder)
			{
				extraBoundsY = std::min<float>(ViewportScrollBorder - targetCenterViewY, ViewportScrollBorder);
			}
			else if (targetCenterViewY >= C4Game::Active().Landscape.GetHeight() - ViewportScrollBorder)
			{
				extraBoundsY = std::min<float>(targetCenterViewY - C4Game::Active().Landscape.GetHeight(), 0) + ViewportScrollBorder;
			}
		}

		extraBoundsX = std::max(extraBoundsX, (ViewWdt/Zoom - C4Game::Active().Landscape.GetWidth())/2 + 1);
		extraBoundsY = std::max(extraBoundsY, (ViewHgt/Zoom - C4Game::Active().Landscape.GetHeight())/2 + 1);

		// add mouse auto scroll
		auto *mouse = C4Game::Active().GetPlayerMouseControl(Player);
		if (mouse && mouse->InitCentered && C4Config::Active().Controls.MouseAutoScroll)
		{
			float strength = C4Config::Active().Controls.MouseAutoScroll/100.0f;
			targetCenterViewX += strength*(mouse->VpX - ViewWdt/2.0f)/Zoom;
			targetCenterViewY += strength*(mouse->VpY - ViewHgt/2.0f)/Zoom;
		}
		
		// scroll range
		if (!immediate)
		{
			targetCenterViewX = Clamp(targetCenterViewX, targetCenterViewX - scrollRange, targetCenterViewX + scrollRange);
			targetCenterViewY = Clamp(targetCenterViewY, targetCenterViewY - scrollRange, targetCenterViewY + scrollRange);
		}
		// bounds
		if (!C4Landscape::Active().XAxis.period)
			targetCenterViewX = Clamp(targetCenterViewX, ViewWdt/Zoom/2 - extraBoundsX, C4Game::Active().Landscape.GetWidth() - ViewWdt/Zoom/2 + extraBoundsX);
		if (!C4Landscape::Active().YAxis.period && !projection)
			targetCenterViewY = Clamp(targetCenterViewY, ViewHgt/Zoom/2 - extraBoundsY, C4Game::Active().Landscape.GetHeight() - ViewHgt/Zoom/2 + extraBoundsY);

		targetViewX = targetCenterViewX - ViewWdt/Zoom/2 + viewOffsX;
		if (C4Landscape::Active().XAxis.period)
			targetViewX = viewX + C4Landscape::Active().XAxis.DeltaF(viewX, targetViewX);
		targetViewY = targetCenterViewY - ViewHgt/Zoom/2 + viewOffsY;
		if (C4Landscape::Active().YAxis.period)
			targetViewY = viewY + C4Landscape::Active().YAxis.DeltaF(viewY, targetViewY);
		
		if (immediate)
		{
			// immediate scroll
			SetViewX(targetViewX);
			SetViewY(targetViewY);
		}
		else if (dt_ticks > 0.0f)
		{
			// smooth scroll (frame-rate independent exponential smoothing; matches 1/smooth at dt_ticks == 1.0)
			int32_t smooth = Clamp<int32_t>(C4Config::Active().General.ScrollSmooth, 1, 50);
			const float factor = (smooth <= 1) ? 1.0f : (1.0f - std::pow(1.0f - 1.0f / static_cast<float>(smooth), dt_ticks));
			ScrollView((targetViewX - viewX) * factor, (targetViewY - viewY) * factor);
		}
	}

	UpdateBordersX();
	UpdateBordersY();

	// NO_OWNER can't scroll
	if (fIsNoOwnerViewport)
	{
		viewOffsX = 0;
		viewOffsY = 0;
	}
}

void C4Viewport::CenterPosition()
{
	// center viewport position on map
	// set center position (Zoom is 0 for empty viewports, e.g. on servers)
	SetViewX(C4Game::Active().Landscape.GetWidth()/2 + (Zoom ? ViewWdt/Zoom/2 : 0));
	SetViewY(C4Game::Active().Landscape.GetHeight()/2 + (Zoom ? ViewHgt/Zoom/2 : 0));
}

void C4Viewport::UpdateBordersX()
{
	if (C4Landscape::Active().XAxis.period) { BorderLeft = BorderRight = 0; return; }
	BorderLeft = std::max(-GetViewX() * Zoom, 0.0f);
	BorderRight = std::max(ViewWdt - C4Game::Active().Landscape.GetWidth() * Zoom + GetViewX() * Zoom, 0.0f);
}

void C4Viewport::UpdateBordersY()
{
	if (C4Landscape::Active().YAxis.period || projection) { BorderTop = BorderBottom = 0; return; }
	BorderTop = std::max(-GetViewY() * Zoom, 0.0f);
	BorderBottom = std::max(ViewHgt - C4Game::Active().Landscape.GetHeight() * Zoom + GetViewY() * Zoom, 0.0f);
}

void C4Viewport::DrawPlayerInfo(C4TargetFacet &cgo)
{
	C4Facet ccgo;
	if (!ValidPlr(Player))
	{
		return;
	}
	// Controls
	DrawPlayerStartup(cgo);
}

bool C4Viewport::Init(int32_t for_player, bool set_temporary_only)
{
	// Fullscreen viewport initialization
	// Set Player
	if (!ValidPlr(for_player))
	{
		for_player = NO_OWNER;
	}
	Player = for_player;
	projection = C4ViewProjection::Create();
	ViewportOpenFrame = C4Game::Active().FrameCounter;
	if (!set_temporary_only) fIsNoOwnerViewport = (for_player == NO_OWNER);
	if (C4Application::Instance().isEditor)
	{
		// Console viewport initialization
		// Create window
		pWindow = std::make_unique<C4ViewportWindow>(this);
		if (!pWindow->Init(Player))
		{
			return false;
		}
		UpdateOutputSize();
		// Disable player lock on unowned viewports
		if (!ValidPlr(Player))
		{
			TogglePlayerLock();
		}
		// Don't call Execute right away since it is not yet guaranteed that
		// the Player has set this as its Viewport, and the drawing routines rely
		// on that.
	}
	else
	{
		// Owned viewport: clear any flash message explaining observer menu
		if (ValidPlr(for_player))
		{
			C4Application::Instance().GraphicsSystem.FlashMessage("");
		}
	}

	EnableFoW();
	return true;
}

void C4Viewport::DisableFoW()
{
	pFoW.reset();
}

void C4Viewport::EnableFoW()
{
	if (C4Game::Active().Landscape.HasFoW() && Player != NO_OWNER)
	{
		pFoW = std::make_unique<C4FoWRegion>(C4Game::Active().Landscape.GetFoW(), C4Game::Active().Players.Get(Player));
	}
	else
	{
		DisableFoW();
	}
}

extern int32_t DrawMessageOffset;

void C4Viewport::DrawPlayerStartup(C4TargetFacet &cgo)
{
	C4Player *player;
	if (!(player = C4Game::Active().Players.Get(Player)))
	{
		return;
	}
	if (!C4Config::Active().Graphics.ShowStartupMessages || !player->LocalControl || !player->ShowStartup)
	{
		return;
	}
	int32_t name_height_offset = 0;

	// Control
	// unnecessary with the current control sets
	if (player && player->ControlSet)
	{
		C4Facet controlset_facet = player->ControlSet->GetPicture();
		if (controlset_facet.Wdt)
		{
			controlset_facet.Draw(cgo.Surface,
			    cgo.X + (cgo.Wdt - controlset_facet.Wdt)/2,
			    cgo.Y + cgo.Hgt * 2/3 + DrawMessageOffset,
			    0, 0);
		}
		name_height_offset = C4Application::Instance().GraphicsResource.fctKeyboard.Hgt;
	}

	// Name
	C4Application::Instance().pDraw->TextOut(player->GetName(), C4Application::Instance().GraphicsResource.FontRegular, 1.0, cgo.Surface,
	                           cgo.X+cgo.Wdt/2, cgo.Y+cgo.Hgt*2/3+name_height_offset + DrawMessageOffset,
	                           player->ColorDw | 0xff000000, ACenter);
}

void C4Viewport::ScrollView(float by_x, float by_y)
{
	SetViewX(viewX + by_x);
	SetViewY(viewY + by_y);
}

void C4Viewport::SetViewX(float x)
{
	viewX = x;

	if (fIsNoOwnerViewport && !C4Landscape::Active().XAxis.period)
	{
		if(C4Game::Active().Landscape.GetWidth() < ViewWdt / Zoom)
		{
			viewX = C4Game::Active().Landscape.GetWidth()/2 - ViewWdt / Zoom / 2;
		}
		else
		{
			viewX = Clamp(x, 0.0f, C4Game::Active().Landscape.GetWidth() - ViewWdt / Zoom);
		}
	}

	UpdateBordersX();
}

void C4Viewport::SetViewY(float y)
{
	viewY = y;

	if (fIsNoOwnerViewport && !C4Landscape::Active().YAxis.period)
	{
		if(C4Game::Active().Landscape.GetHeight() < ViewHgt / Zoom)
		{
			viewY = C4Game::Active().Landscape.GetHeight()/2 - ViewHgt / Zoom / 2;
		}
		else
		{
			viewY = Clamp(y, 0.0f, C4Game::Active().Landscape.GetHeight() - ViewHgt / Zoom);
		}
	}

	UpdateBordersY();
}

void C4Viewport::SetOutputSize(int32_t draw_x, int32_t draw_y, int32_t out_x, int32_t out_y, int32_t out_wdt, int32_t out_hgt)
{
	int32_t deltaWidth = ViewWdt - out_wdt;
	int32_t deltaHeight = ViewHgt - out_hgt;

	// update output parameters
	DrawX = draw_x;
	DrawY = draw_y;
	OutX = out_x;
	OutY = out_y;
	ViewWdt = out_wdt;
	ViewHgt = out_hgt;
	// update view position: Remain centered at previous position
	// scrolling the view must be done after setting the new view width and height
	ScrollView(deltaWidth / (Zoom > 0 ? 2.0f * Zoom : 2.0f), deltaHeight / (Zoom > 0 ? 2.0f * Zoom : 2.0f));
	CalculateZoom();
	// Viewports may be resized on their creation frame (e.g. when NO_OWNER viewport is closed
	// immediately after JoinPlayer, or when multiple local players join). Re-snap position
	// so the camera starts directly on the player instead of scrolling from the old offset.
	if (ViewportOpenFrame >= C4Game::Active().FrameCounter && ValidPlr(Player))
	{
		AdjustPosition(true);
	}
	// Reset menus
	ResetMenuPositions = true;
	// player uses mouse control? then clip the cursor
	C4Player *player;
	if ((player = C4Game::Active().Players.Get(Player)))
	{
		if (player->MouseControl)
		{
			C4Game::Active().MouseControl.UpdateClip();
			// and inform GUI
			C4Application::Instance().pGUI->SetPreferredDlgRect(C4Rect(out_x, out_y, out_wdt, out_hgt));
		}
	}
}

void C4Viewport::ClearPointers(C4Object *obj)
{

}

void C4Viewport::NextPlayer()
{
	C4Player *player;
	int32_t player_nr;
	if (!(player = C4Game::Active().Players.Get(Player)))
	{
		if (!(player = C4Game::Active().Players.First))
		{
			return;
		}
	}
	else if (!(player = player->Next))
	{
		if (C4Game::Active().C4S.Head.Film && C4Game::Active().C4S.Head.Replay)
		{
			player = C4Game::Active().Players.First; // cycle to first in film mode only; in network obs mode allow NO_OWNER-view
		}
	}
	if (player)
	{
		player_nr = player->Number;
	}
	else
	{
		player_nr = NO_OWNER;
	}
	if (player_nr != Player)
	{
		Init(player_nr, true);
	}
}

bool C4Viewport::IsViewportMenu(class C4Menu *menu)
{
	// check all associated menus
	// Get player
	C4Player *player = C4Game::Active().Players.Get(Player);
	// Player eliminated: No menu
	if (player && player->Eliminated)
	{
		return false;
	}
	// Player cursor object menu
	if (player && player->Cursor && player->Cursor->Menu.get() == menu)
	{
		return true;
	}
	// Player menu
	if (player && player->Menu.IsActive() && &(player->Menu) == menu)
	{
		return true;
	}
	// Fullscreen menu (if active, only one viewport can exist)
	if (C4Application::Instance().FullScreen.MainMenu && C4Application::Instance().FullScreen.MainMenu->IsActive() && C4Application::Instance().FullScreen.MainMenu.get() == menu)
	{
		return true;
	}
	// no match
	return false;
}

// C4ViewportList

C4ViewportList::C4ViewportList()
{
	ViewportArea.Default();
}
C4ViewportList::~C4ViewportList() = default;
void C4ViewportList::Clear()
{
	C4Viewport *next;
	while (FirstViewport)
	{
		next = FirstViewport->Next;
		delete FirstViewport;
		FirstViewport = next;
	}
	FirstViewport = nullptr;
}

void C4ViewportList::Execute(bool draw_background)
{
	// Background redraw
	if (draw_background)
	{
		DrawFullscreenBackground();
	}
	for (C4Viewport *viewport = FirstViewport; viewport; viewport = viewport->Next)
	{
		if (viewport->GetWindow())
		{
			viewport->GetWindow()->RequestUpdate();
		}
		else
		{
			viewport->Execute();
		}
	}
}

void C4ViewportList::DrawFullscreenBackground()
{
	for (int i = 0, num = BackgroundAreas.GetCount(); i < num; ++i)
	{
		const C4Rect &rc = BackgroundAreas.Get(i);
		C4Application::Instance().pDraw->BlitSurfaceTile(C4Application::Instance().GraphicsResource.fctBackground.Surface, C4Application::Instance().FullScreen.pSurface.get(), rc.x, rc.y, rc.Wdt, rc.Hgt, -rc.x, -rc.y, nullptr);
	}
}

bool C4ViewportList::CloseViewport(C4Viewport * viewport)
{
	if (!viewport)
	{
		return false;
	}
	// Chop the start of the chain off
	if (FirstViewport == viewport)
	{
		FirstViewport = viewport->Next;
		delete viewport;
		StartSoundEffect("UI::CloseViewport");
	}
	// Take out of the chain
	else for (C4Viewport * prev = FirstViewport; prev; prev = prev->Next)
	{
		if (prev->Next == viewport)
		{
			prev->Next = viewport->Next;
			delete viewport;
			StartSoundEffect("UI::CloseViewport");
		}
	}
	// Deleting a viewport may leave us with no context selected
	if (C4Application::Instance().pDraw)
	{
		C4Application::Instance().pDraw->EnsureMainContextSelected();
	}
	// Recalculate viewports
	RecalculateViewports();
	// Done
	return true;
}
bool C4ViewportList::CreateViewport(int32_t player_nr, bool silent)
{
	// Create and init new viewport, add to viewport list
	int32_t last_count = GetViewportCount();
	auto new_viewport = std::make_unique<C4Viewport>();
	bool is_okay = new_viewport->Init(player_nr, false);
	if (!is_okay)
	{
		return false;
	}
	C4Viewport *viewport = new_viewport.release();
	C4Viewport *last;
	for (last = FirstViewport; last && last->Next; last = last->Next)
	{

	}
	if (last)
	{
		last->Next = viewport;
	}
	else
	{
		FirstViewport = viewport;
	}
	// Recalculate viewports
	RecalculateViewports();
	// Viewports start off at centered position
	viewport->CenterPosition();
	// Initial player zoom and position to viewport (in case they were set early in InitializePlayer, loaded from savegame, etc.)
	C4Player *player = C4Game::Active().Players.Get(player_nr);
	if (player)
	{
		player->ZoomToViewport(viewport, true, false, false);
		player->ZoomLimitsToViewport(viewport);
		viewport->AdjustPosition(true);
	}
	// Action sound
	if (!silent && GetViewportCount() != last_count)
	{
			StartSoundEffect("UI::CloseViewport");
	}
	return true;
}

void C4ViewportList::DisableFoW()
{
	for (C4Viewport *viewport = FirstViewport; viewport; viewport = viewport->Next)
	{
		viewport->DisableFoW();
	}
}

void C4ViewportList::EnableFoW()
{
	for (C4Viewport *viewport = FirstViewport; viewport; viewport = viewport->Next)
	{
		viewport->EnableFoW();
	}
}

void C4ViewportList::ClearPointers(C4Object *obj)
{
	for (C4Viewport *viewport = FirstViewport; viewport; viewport = viewport->Next)
	{
		viewport->ClearPointers(obj);
	}
}

bool C4ViewportList::CloseViewport(int32_t player_nr, bool silent)
{
	// Close all matching viewports
	int32_t last_count = GetViewportCount();
	C4Viewport *next;
	C4Viewport *prev = nullptr;
	for (C4Viewport *viewport = FirstViewport; viewport; viewport = next)
	{
		next = viewport->Next;
		if (viewport->Player == player_nr || (player_nr == NO_OWNER && viewport->fIsNoOwnerViewport))
		{
			delete viewport;
			if (prev)
			{
				prev->Next = next;
			}
			else
			{
				FirstViewport = next;
			}
		}
		else
		{
			prev = viewport;
		}
	}
	// Anything was done?
	if (GetViewportCount() != last_count)
	{
		// Recalculate viewports
		RecalculateViewports();
		// Action sound
		if (!silent)
		{
			StartSoundEffect("UI::CloseViewport");
		}
	}
	return true;
}

void C4ViewportList::RecalculateViewports()
{

	// Fullscreen only
	if (C4Application::Instance().isEditor) return;

	// Sort viewports
	SortViewportsByPlayerControl();

	// Viewport area (in screen pixels; the upper board is drawn zoomed like the GUI)
	const float gui_zoom = C4GUI::GetZoom();
	int32_t border_top = 0;
	if (C4Config::Active().Graphics.UpperBoard)
	{
		border_top = static_cast<int32_t>(std::floor(C4UpperBoard::GetSolidHeight() * gui_zoom));
	}
	ViewportArea.Set(C4Application::Instance().FullScreen.pSurface.get(), 0, border_top, C4GUI::GetScreenPixelWdt(), C4GUI::GetScreenPixelHgt() - border_top);

	// Redraw flag
	C4Application::Instance().GraphicsSystem.InvalidateBg();
#ifdef _WIN32
	// reset mouse clipping
	ClipCursor(nullptr);
#else
	// StdWindow handles this.
#endif
	// reset GUI dlg pos
	C4Application::Instance().pGUI->SetPreferredDlgRect(C4Rect(int32_t(ViewportArea.X / gui_zoom), int32_t(ViewportArea.Y / gui_zoom), int32_t(ViewportArea.Wdt / gui_zoom), int32_t(ViewportArea.Hgt / gui_zoom)));

	// fullscreen background: First, cover all of screen
	BackgroundAreas.Clear();
	BackgroundAreas.AddRect(C4Rect(ViewportArea.X, ViewportArea.Y, ViewportArea.Wdt, ViewportArea.Hgt));

	// Viewports
	C4Viewport *viewport;
	int32_t view_count = 0;
	for (viewport = FirstViewport; viewport; viewport = viewport->Next)
	{
		view_count++;
	}
	if (!view_count)
	{
		return;
	}
	int32_t iViewsH = (int32_t) sqrt(float(view_count));
	int32_t iViewsX = view_count / iViewsH;
	int32_t iViewsL = view_count % iViewsH;
	int32_t cViewH, cViewX, ciViewsX;
	int32_t cViewWdt, cViewHgt, cOffWdt, cOffHgt, cOffX, cOffY;
	viewport=FirstViewport;
	for (cViewH = 0; cViewH < iViewsH; cViewH++)
	{
		ciViewsX = iViewsX;
		if (cViewH < iViewsL)
		{
			ciViewsX++;
		}
		for (cViewX=0; cViewX < ciViewsX; cViewX++)
		{
			cViewWdt = ViewportArea.Wdt/ciViewsX;
			cViewHgt = ViewportArea.Hgt/iViewsH;
			cOffX = ViewportArea.X;
			cOffY = ViewportArea.Y;
			cOffWdt = cOffHgt = 0;
			if (ciViewsX * cViewWdt < ViewportArea.Wdt)
			{
				cOffX = (ViewportArea.Wdt - ciViewsX * cViewWdt) / 2;
			}
			if (iViewsH * cViewHgt < ViewportArea.Hgt)
			{
				cOffY = (ViewportArea.Hgt - iViewsH * cViewHgt) / 2 + ViewportArea.Y;
			}
			if (C4Config::Active().Graphics.SplitscreenDividers)
			{
				if (cViewX < ciViewsX - 1) cOffWdt=4;
				if (cViewH < iViewsH - 1) cOffHgt=4;
			}
			int32_t coViewWdt = cViewWdt-cOffWdt;
			int32_t coViewHgt = cViewHgt-cOffHgt;
			C4Rect rcOut(cOffX+cViewX*cViewWdt, cOffY+cViewH*cViewHgt, coViewWdt, coViewHgt);
			viewport->SetOutputSize(rcOut.x,rcOut.y,rcOut.x,rcOut.y,rcOut.Wdt,rcOut.Hgt);
			viewport = viewport->Next;
			// clip down area avaiable for background drawing
			BackgroundAreas.ClipByRect(rcOut);
		}
	}
	// and finally recalculate script menus
	if (C4Game::Active().ScriptGuiRoot)
	{
		C4Game::Active().ScriptGuiRoot->RequestLayoutUpdate();
	}
}

int32_t C4ViewportList::GetViewportCount()
{
	int32_t amount = 0;
	for (C4Viewport *viewport = FirstViewport; viewport; viewport = viewport->Next)
	{
		amount++;
	}
	return amount;
}

C4Viewport* C4ViewportList::GetViewport(int32_t player, C4Viewport* prev)
{
	for (C4Viewport *viewport = prev ? prev->Next : FirstViewport; viewport ; viewport = viewport ->Next)
	{
		if (viewport->Player == player || (player == NO_OWNER && viewport ->fIsNoOwnerViewport))
		{
			return viewport;
		}
	}
	return nullptr;
}

int32_t C4ViewportList::GetAudibility(int32_t x, int32_t y, int32_t *pan, int32_t audibility_radius, int32_t *out_player)
{
	// default audibility radius
	if (!audibility_radius)
	{
		audibility_radius = C4AudibilityRadius;
	}
	// Accumulate audibility by viewports
	int32_t audible = 0;
	*pan = 0;
	for (C4Viewport *viewport = FirstViewport; viewport; viewport = viewport->Next)
	{
		float distanceToCenterOfViewport = C4Landscape::Active().WorldDistance(viewport->GetViewCenterX(), viewport->GetViewCenterY(), x, y);
		int32_t audibility = Clamp<int32_t>(100 - 100 * distanceToCenterOfViewport / C4AudibilityRadius, 0, 100);
		if (audibility > audible)
		{
			audible = audibility;
			if (out_player)
			{
				*out_player = viewport->Player;
			}
		}
		*pan += C4Landscape::Active().XAxis.DeltaF(viewport->GetViewCenterX(), x) / 5;
	}
	*pan = Clamp<int32_t>(*pan, -100, 100);
	return audible;
}

void C4ViewportList::SortViewportsByPlayerControl()
{

	// Sort
	bool is_sorted;
	C4Player *player_a, *player_b;
	C4Viewport *viewport, *next, *prev;
	do
	{
		is_sorted = true;
		for (prev = nullptr, viewport = FirstViewport; viewport && (next = viewport->Next); viewport=next)
		{
			// Get players
			player_a = C4Game::Active().Players.Get(viewport->Player);
			player_b = C4Game::Active().Players.Get(next->Player);
			// Swap order
			if (player_a && player_b && player_a->ControlSet && player_b->ControlSet && ( player_a->ControlSet->GetLayoutOrder() > player_b->ControlSet->GetLayoutOrder() ))
			{
				if (prev) prev->Next = next; else FirstViewport = next;
				viewport->Next = next->Next;
				next->Next = viewport;
				prev = next;
				next = viewport;
				is_sorted = false;
			}
			// Don't swap
			else
			{
				prev = viewport;
			}
		}
	}
	while (!is_sorted);

}

bool C4ViewportList::ViewportNextPlayer()
{
	// safety: switch valid?
	if ((!C4Game::Active().C4S.Head.Film || !C4Game::Active().C4S.Head.Replay) && !GetViewport(NO_OWNER))
	{
		return false;
	}
	// do switch then
	C4Viewport *viewport = GetFirstViewport();
	if (!viewport)
	{
		return false;
	}
	viewport->NextPlayer();
	return true;
}

bool C4ViewportList::FreeScroll(C4Vec2D scroll_by)
{
	// safety: move valid?
	if ((!C4Game::Active().C4S.Head.Replay || !C4Game::Active().C4S.Head.Film) && !GetViewport(NO_OWNER))
	{
		return false;
	}
	C4Viewport *viewport = GetFirstViewport();
	if (!viewport)
	{
		return false;
	}
	// move then (old static code crap...)
	static int32_t vp_vx = 0;
	static int32_t vp_vy = 0;
	static int32_t vp_vf = 0;
	int32_t dx = scroll_by.x;
	int32_t dy = scroll_by.y;
	if (C4Game::Active().FrameCounter-vp_vf < 5)
	{
		dx += vp_vx;
		dy += vp_vy;
	}
	vp_vx = dx;
	vp_vy = dy;
	vp_vf = C4Game::Active().FrameCounter;
	viewport->ScrollView(dx, dy);
	return true;
}

bool C4ViewportList::ViewportZoomOut()
{
	for (C4Viewport *viewport = FirstViewport; viewport; viewport = viewport->Next) viewport->ChangeZoom(1.0f/C4GFX_ZoomStep);
	return true;
}

bool C4ViewportList::ViewportZoomIn()
{
	for (C4Viewport *viewport = FirstViewport; viewport; viewport = viewport->Next) viewport->ChangeZoom(C4GFX_ZoomStep);
	return true;
}

void C4ViewportList::MouseMoveToViewport(int32_t button, int32_t x, int32_t y, uint32_t key_param)
{
	if (C4Game::Active().MultiMouse.OwnsGameplay()) return;
	// Pass on to mouse controlled viewport
	for (C4Viewport *viewport = FirstViewport; viewport; viewport = viewport->Next)
	{
		if (C4Game::Active().MouseControl.IsViewport(viewport))
		{
			C4Game::Active().MouseControl.Move( button,
			                     Clamp<int32_t>(x-viewport->OutX,0,viewport->ViewWdt-1),
			                     Clamp<int32_t>(y-viewport->OutY,0,viewport->ViewHgt-1),
			                     key_param );
		}
	}
}
