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

/* Mouse input */

#include "C4Include.h"
#include "platform/C4KeyCodes.h"
#include "config/C4Config.h"
#include "game/C4Game.h"
#include "gui/C4MouseControl.h"

#include "control/C4GameControl.h"
#include "game/C4Application.h"
#include "game/C4FullScreen.h"
#include "game/C4Viewport.h"
#include "graphics/C4Draw.h"
#include "graphics/C4GraphicsResource.h"
#include "gui/C4ChatDlg.h"
#include "gui/C4Gui.h"
#include "gui/C4ScriptGuiWindow.h"
#include "landscape/C4Landscape.h"
#include "lib/StdMesh.h"
#include "object/C4Def.h"
#include "object/C4Object.h"
#include "player/C4Player.h"
#include "player/C4PlayerList.h"

const int32_t C4MC_Drag_None            = 0,
              C4MC_Drag_Script          = 6,
              C4MC_Drag_Unhandled       = 7;

const int32_t C4MC_Tooltip_Delay = 20;

C4MouseControl::C4MouseControl()
{
	Default();
}

C4MouseControl::~C4MouseControl()
{
	Clear();
}

void C4MouseControl::Default()
{
	Active=false;
	Player=NO_OWNER;
	pPlayer=nullptr;
	Viewport=nullptr;
	Cursor=0;
	Caption.clear();
	CaptionBottomY=0;
	VpX=VpY=0;
	DownX=DownY=0;
	ViewX=ViewY=0;
	GuiX=GuiY=GameX=GameY=0;
	LeftButtonDown=RightButtonDown=false;
	LeftDoubleIgnoreUp=false;
	ButtonDownOnSelection=false;
	Visible=true;
	InitCentered=false;
	Independent=false;
	FogOfWar=false;
	DragID=C4ID::None;
	DragObject=nullptr;
	KeepCaption=0;
	TimeInTooltipRectangle=0;
	ToolTipRectangle=C4Rect();
	TooltipText.clear();
	Drag=C4MC_Drag_None;
	Selection.Default();
	TargetObject=nullptr;
	downTarget = {};
	ControlDown=false;
	ShiftDown=false;
	AltDown=false;
	Scrolling=false;
	ScrollSpeed=10;
	DragImageDef=nullptr;
	dragImage = {};
	fMouseOwned = true; // default mouse owned
	fctViewport.Default();
}

void C4MouseControl::Clear()
{
	Active = false;
	Selection.Clear();
	UpdateClip(); // reset mouse clipping!
}

void C4MouseControl::Execute()
{

	if (!Active || !fMouseOwned) return;

	// Scrolling/continuous update
	if (Scrolling || !C4Game::Active().Clock.iTick5)
	{
		uint16_t wKeyState=0;
		if (ControlDown) wKeyState|=MK_CONTROL;
		if (ShiftDown) wKeyState|=MK_SHIFT;
		if (AltDown) wKeyState|=MK_ALT;
		Move(C4MC_Button_None, VpX, VpY, wKeyState);
	}
}

bool C4MouseControl::Init(int32_t iPlayer, bool independent)
{
	Clear();
	Default();
	Active = true;
	Player = iPlayer;
	Independent = independent;
	InitCentered = false;
	UpdateClip();
	return true;
}

void C4MouseControl::CancelButtons(const std::array<int32_t, 5> &buttons, const std::array<std::optional<uint32_t>, 5> &held_buttons)
{
	if (auto *player = C4Game::Active().Players.Get(Player))
		for (size_t i = 0; i < buttons.size(); ++i)
			if (held_buttons[i])
				player->Control.DoMouseInput(0, buttons[i], GameX, GameY, GuiX, GuiY, *held_buttons[i]);
	LeftButtonDown = RightButtonDown = LeftDoubleIgnoreUp = ButtonDownOnSelection = false;
	Scrolling = false;
	Drag = C4MC_Drag_None;
	downTarget = {};
	DragObject = nullptr;
	dragImage = {};
	DragImageDef = nullptr;
}

void C4MouseControl::ClearPointers(C4Object *pObj)
{
	if (TargetObject==pObj) TargetObject=nullptr;
	if (DragObject==pObj)
	{
		DragObject=nullptr;
		Drag=C4MC_Drag_None;
		DragImageDef=nullptr;
		dragImage = {};
	}
	Selection.ClearPointers(pObj);
}

bool C4MouseControl::IsViewport(C4Viewport *pViewport)
{
	return (Viewport==pViewport);
}

void C4MouseControl::UpdateClip()
{
#ifdef _DEBUG
	// never in debug
	return;
#endif
	//StdWindow manages this.
}

void C4MouseControl::Move(int32_t iButton, int32_t iX, int32_t iY, uint32_t dwKeyFlags, bool fCenter)
{
	// Control state
	ControlDown=false; if (dwKeyFlags & MK_CONTROL) ControlDown=true;
	ShiftDown=false; if (dwKeyFlags & MK_SHIFT) ShiftDown=true;
	AltDown=false; if(dwKeyFlags & MK_ALT) AltDown=true;
	// Active
	if (!Active || !fMouseOwned) return;
	// Execute caption
	if (KeepCaption) KeepCaption--; else { Caption.clear(); CaptionBottomY=0; }
	// Check player
	if (Player>NO_OWNER)
	{
		pPlayer=C4Game::Active().Players.Get(Player);
		if (!pPlayer) { Active=false; return; }
	}
	else
		pPlayer = nullptr;
	// Check viewport
	if (!(Viewport=C4Application::Instance().Viewports.GetViewport(Player))) return;
	// get view position
	C4Rect rcViewport = Viewport->GetOutputRect();
	fctViewport.Set(nullptr, rcViewport.x, rcViewport.y, rcViewport.Wdt, rcViewport.Hgt);
	ViewX=Viewport->GetViewX(); ViewY=Viewport->GetViewY();
	fctViewportGame = Viewport->last_game_draw_cgo;
	fctViewportGUI = Viewport->last_gui_draw_cgo;
	// First time viewport attachment: center mouse
	if ((!InitCentered && !Independent) || fCenter)
	{
		iX = Viewport->ViewWdt/2;
		iY = Viewport->ViewHgt/2;
	}
	InitCentered = true;
	// passive mode: scrolling and player buttons only
	if (IsPassive())
	{
		if (iButton != C4MC_Button_Wheel)
		{
			VpX=iX; VpY=iY;
			// Zoom is 0 for empty viewports (e.g. on servers)
			Viewport->WindowToGame(VpX, VpY, GameX, GameY);
			GuiX=float(VpX)/Viewport->GetGUIZoom(); GuiY=float(VpY)/Viewport->GetGUIZoom();
		}
		UpdateScrolling();
		if (iButton == C4MC_Button_LeftDown) LeftDown();
		else if (iButton == C4MC_Button_LeftUp) LeftUp();
		else UpdateCursorTarget();
		return;
	}

	if (iButton != C4MC_Button_Wheel)
	{
		// Position
		VpX=iX; VpY=iY;
		Viewport->WindowToGame(VpX, VpY, GameX, GameY);
		GuiX=float(VpX)/Viewport->GetGUIZoom(); GuiY=float(VpY)/Viewport->GetGUIZoom();
		// Scrolling
		UpdateScrolling();
		// Fog of war
		UpdateFogOfWar();

		// Blocked by fog of war: evaluate button up, dragging and region controls only
		if (FogOfWar && Drag == C4MC_Drag_None)
		{
			// Left button up
			if (iButton==C4MC_Button_LeftUp)
			{
				LeftButtonDown=false;
				// End any drag
				Drag=C4MC_Drag_None;
			}
			// Right button up
			if (iButton==C4MC_Button_RightUp)
			{
				RightButtonDown=false;
			}
		}
	}

	// Move execution by button/drag status
	switch (iButton)
	{
		//------------------------------------------------------------------------------------------
	case C4MC_Button_None:
		switch (Drag)
		{
		case C4MC_Drag_Unhandled: break; // nothing to do
		case C4MC_Drag_None: DragNone(); break;
		case C4MC_Drag_Script: DragScript(); break;
		}
		break;
		//------------------------------------------------------------------------------------------
	case C4MC_Button_LeftDown: LeftDown(); break;
		//------------------------------------------------------------------------------------------
	case C4MC_Button_LeftUp: LeftUp(); break;
		//------------------------------------------------------------------------------------------
	case C4MC_Button_LeftDouble: LeftDouble(); break;
		//------------------------------------------------------------------------------------------
	case C4MC_Button_RightDown: RightDown(); break;
		//------------------------------------------------------------------------------------------
	case C4MC_Button_RightUp: RightUp(); break;
		//------------------------------------------------------------------------------------------
	case C4MC_Button_Wheel: Wheel(dwKeyFlags); break;
	}

	// are custom menus active?
	bool menuProcessed = false;
	if (pPlayer)
		// adjust by viewport X/Y because the GUI windows calculate their positions (and thus check input) based on that
		menuProcessed = C4Game::Active().ScriptGuiRoot->MouseInput(Player, iButton, iX, iY, dwKeyFlags);

	if (menuProcessed)
		Cursor = C4MC_Cursor_Select;

	// if not caught by a menu
	if (!menuProcessed)
		// script handling of mouse control for everything but regular movement (which is sent at control frame intervals only)
		if (iButton != C4MC_Button_None)
			// Selectable objects handle clicks but leave the wheel to player controls.
			if (!TargetObject || iButton == C4MC_Button_Wheel)
				// safety (can't really happen in !IsPassive, but w/e
				if (pPlayer && pPlayer->ControlSet)
					if (!menuProcessed && pPlayer->ControlSet->IsMouseControlAssigned(iButton))
						// The assigned physical mouse is mouse 0 in this player's keyset.
						pPlayer->Control.DoMouseInput(0, iButton, GameX, GameY, GuiX, GuiY, dwKeyFlags);
}

void C4MouseControl::DoMoveInput()
{
	// current mouse move to input queue
	// do sanity checks
	if (!Active || !fMouseOwned) return;
	if (!(pPlayer=C4Game::Active().Players.Get(Player))) return;
	if (!pPlayer->ControlSet) return;
	if (!pPlayer->ControlSet->IsMouseControlAssigned(C4MC_Button_None)) return;
	pPlayer->Control.DoMouseInput(0, C4MC_Button_None, GameX, GameY, GuiX, GuiY,
	                             (ControlDown ? MK_CONTROL : 0) | (ShiftDown ? MK_SHIFT : 0) | (AltDown ? MK_ALT : 0));
}

void C4MouseControl::Draw(C4TargetFacet &cgo, const ZoomData &GameZoom)
{
	int32_t iOffsetX,iOffsetY;
	float wdt = C4Application::Instance().GraphicsResource.fctMouseCursor.Wdt, hgt = C4Application::Instance().GraphicsResource.fctMouseCursor.Hgt;
	// Cursor size relative to height - does not matter with current square graphics.
	float zoom = C4Config::Active().Graphics.MouseCursorSize / hgt;
	hgt *= zoom;
	wdt *= zoom;

	ZoomData GuiZoom;
	C4Application::Instance().pDraw->GetZoom(&GuiZoom);

	// Hidden
	if (!Visible || !fMouseOwned) return;

	// Draw selection
	if (!IsPassive())
	{
		Selection.DrawSelectMark(cgo);
	}

	C4Object *imageObject = dragImage.Get();
	// Draw control
	switch (Drag)
	{
		//------------------------------------------------------------------------------------------
	case C4MC_Drag_None: case C4MC_Drag_Script: case C4MC_Drag_Unhandled:
		// Hotspot offset: Usually, hotspot is in center
		iOffsetX = wdt/2;
		iOffsetY = hgt/2;
		// calculate the hotspot for the scrolling cursors
		switch (Cursor)
		{
		case C4MC_Cursor_Up: iOffsetY += -hgt/2; break;
		case C4MC_Cursor_Down:iOffsetY += +hgt/2; break;
		case C4MC_Cursor_Left: iOffsetX += -wdt/2; break;
		case C4MC_Cursor_Right: iOffsetX += +wdt/2; break;
		case C4MC_Cursor_UpLeft: iOffsetX += -wdt/2; iOffsetY += -hgt/2; break;
		case C4MC_Cursor_UpRight: iOffsetX += +wdt/2; iOffsetY += -hgt/2; break;
		case C4MC_Cursor_DownLeft: iOffsetX += -wdt/2; iOffsetY += +hgt/2; break;
		case C4MC_Cursor_DownRight: iOffsetX += +wdt/2; iOffsetY += +hgt/2; break;
		}
		// Drag image
		if (imageObject || DragImageDef)
		{
			C4DefGraphics* pGfx;
			if(imageObject)
				pGfx = imageObject->GetGraphics();
			else
				pGfx = &DragImageDef->Graphics;

			// Determine image boundaries
			float ImageWdt;
			float ImageHgt;
			if (pGfx->Type == C4DefGraphics::TYPE_Bitmap)
			{
				C4Def* Def = (imageObject ? imageObject->Def : DragImageDef);
				ImageWdt = Def->PictureRect.Wdt;
				ImageHgt = Def->PictureRect.Hgt;
			}
			else if (pGfx->Type == C4DefGraphics::TYPE_Mesh)
			{
				// Note bounding box is in OGRE coordinate system
				ImageWdt = pGfx->Mesh->GetBoundingBox().y2 - pGfx->Mesh->GetBoundingBox().y1;
				ImageHgt = pGfx->Mesh->GetBoundingBox().z2 - pGfx->Mesh->GetBoundingBox().z1;
			}
			else
			{
				ImageWdt = ImageHgt = 1.0f;
			}

			// zoom mode: Drag in GUI or Game depending on source object
			bool fIsGameZoom = true;
			if (Drag == C4MC_Drag_Script && DragObject && (DragObject->Category & C4D_Foreground))
				fIsGameZoom = false;
			// drag image in game zoom
			float XDraw, YDraw, ZoomDraw;
			if (fIsGameZoom)
			{
				C4Application::Instance().pDraw->SetZoom(GameZoom);
				XDraw = GameX; YDraw = GameY;
				if (Viewport->GetProjection())
				{
					XDraw = VpX / GameZoom.Zoom;
					YDraw = VpY / GameZoom.Zoom;
				}
				ZoomDraw = 1.0f;
			}
			else
			{
				ZoomDraw = std::min(64.0f / ImageWdt, 64.0f / ImageHgt);
				XDraw = GuiX; YDraw = GuiY;
			}

			iOffsetX=int(ZoomDraw*ImageWdt/2);
			iOffsetY=int(ZoomDraw*ImageHgt/2);

			C4TargetFacet ccgo;
			ccgo.Set(cgo.Surface, XDraw + cgo.X - iOffsetX, YDraw + cgo.Y - iOffsetY, float(ImageWdt)*ZoomDraw, float(ImageHgt)*ZoomDraw);

			if (imageObject)
			{
				uint32_t ColorMod = imageObject->ColorMod;
				uint32_t BlitMode = imageObject->BlitMode;
				imageObject->ColorMod = (Drag == C4MC_Drag_Script) ? 0x7fffffff : (/*DragImagePhase*/false ? 0x8f7f0000 : 0x1f007f00);
				imageObject->BlitMode = C4GFXBLIT_MOD2;

				imageObject->DrawPicture(ccgo, false, nullptr);

				imageObject->ColorMod = ColorMod;
				imageObject->BlitMode = BlitMode;
			}
			else
			{
				// draw in special modulation mode
				C4Application::Instance().pDraw->SetBlitMode(C4GFXBLIT_MOD2);
				// draw DragImage in red or green, according to the phase to be used
				C4Application::Instance().pDraw->ActivateBlitModulation((Drag == C4MC_Drag_Script) ? 0x7fffffff : (/*DragImagePhase*/false ? 0x8f7f0000 : 0x1f007f00));

				DragImageDef->Draw(ccgo, false, pPlayer ? pPlayer->ColorDw : 0xff0000ff, nullptr, 0, 0, nullptr);

				// reset color
				C4Application::Instance().pDraw->DeactivateBlitModulation();
				C4Application::Instance().pDraw->SetBlitMode(0);
			}

			if (fIsGameZoom) C4Application::Instance().pDraw->SetZoom(GuiZoom);
			// reset cursor hotspot offset for script drawing
			iOffsetX = wdt/2;
			iOffsetY = hgt/2;
		}
		// Cursor
		if ( (!DragImageDef && !imageObject) || (Drag == C4MC_Drag_Script))
		{
			auto &app = C4Application::Instance();
			const auto &cursor = Independent ? app.GraphicsResource.fctPlayerMouseCursor : app.GraphicsResource.fctMouseCursor;
			if (Independent && pPlayer) app.pDraw->ActivateBlitModulation(0xff000000u | pPlayer->ColorDw);
			cursor.DrawX(cgo.Surface, cgo.X+GuiX-iOffsetX, cgo.Y+GuiY-iOffsetY, wdt, hgt, Cursor);
			if (Independent && pPlayer) app.pDraw->DeactivateBlitModulation();
		}
		break;
		//------------------------------------------------------------------------------------------
	}

	// Draw caption
	if (!Caption.empty() && C4Application::Instance().pGUI)
	{
		C4TargetFacet cgoTip;
		cgoTip = static_cast<const C4Facet &>(cgo);
		C4GUI::Screen::DrawToolTip(Caption.c_str(), cgoTip, cgo.X+GuiX, cgo.Y+GuiY);
	}

}

void C4MouseControl::UpdateCursorTarget()
{
	C4Object* OldTargetObject = TargetObject;

	if (Scrolling)
	{
		// Scrolling: no other target
		TargetObject=nullptr;
	}
	else
	{
		// Target object
		TargetObject=GetTargetObject();
		if (TargetObject && FogOfWar && !(TargetObject->Category & C4D_IgnoreFoW)) TargetObject = nullptr;

		// Movement
		if (!FogOfWar && !IsPassive()) Cursor=C4MC_Cursor_Crosshair;

		// Target action
		if (TargetObject && !IsPassive())
		{
			// default cursor for object; also set if not in FoW
			Cursor=C4MC_Cursor_Crosshair;

			// select custom region. Can select an object if it does not have the MD_NoClick
			// flag set. If we are currently dragging then selection depends on it being a drop target.
			bool CanSelect;
			if(Drag == C4MC_Drag_Script)
				CanSelect = (TargetObject->GetPropertyInt(P_MouseDrag) & C4MC_MD_DropTarget) != 0;
			else
				CanSelect = (TargetObject->GetPropertyInt(P_MouseDrag) & C4MC_MD_NoClick) == 0;

			if ( (TargetObject->Category & C4D_MouseSelect) && CanSelect)
				Cursor=C4MC_Cursor_Select;
			else
				TargetObject = nullptr;
		}

		// passive cursor
		if (IsPassive())
			Cursor=C4MC_Cursor_Passive;

		// update tooltip information
		if (OldTargetObject != TargetObject)
		{
			C4String *newTooltip = nullptr;
			if (TargetObject && (Cursor == C4MC_Cursor_Select) && (TargetObject->Category & C4D_MouseSelect) && (newTooltip = TargetObject->GetPropertyStr(P_Tooltip)))
			{
				float objX, objY;
				TargetObject->GetViewPos(objX, objY, -fctViewportGUI.X, -fctViewportGUI.Y, fctViewportGUI);
				objX += TargetObject->Shape.x;
				objY += TargetObject->Shape.y - TargetObject->addtop();
				SetTooltipRectangle(C4Rect(objX, objY, TargetObject->Shape.Wdt, TargetObject->Shape.Hgt + TargetObject->addtop()));
				SetTooltipText(newTooltip->GetCStr());
			}
			else
			{
				SetTooltipRectangle(C4Rect(0, 0, 0, 0));
			}
		}

		if (!KeepCaption
			&& ToolTipRectangle.Wdt != 0
			&& Inside(GuiX, ToolTipRectangle.x, ToolTipRectangle.x + ToolTipRectangle.Wdt)
			&& Inside(GuiY, ToolTipRectangle.y, ToolTipRectangle.y + ToolTipRectangle.Hgt))
		{
			++TimeInTooltipRectangle;

			if (TimeInTooltipRectangle >= C4MC_Tooltip_Delay)
			{
				Caption = TooltipText;
			}
		}
		else
		{
			// disable tooltip pop-up; whatever set it in the first place will set it again on the next mouse-enter
			TimeInTooltipRectangle = 0;
			ToolTipRectangle.Wdt = 0;
		}
	}

	// Make a script callback if the object being hovered changes
	if(!IsPassive() && OldTargetObject != TargetObject)
	{
		// TODO: This might put a heavy load on the network, depending on the number of
		// selectable objects around. If it turns out to be a problem we might want to
		// deduce these hover callbacks client-side instead.
		// Or, make sure to send this at most once per control frame.
		C4Game::Active().Input.Add(CID_PlrMouseMove, C4ControlPlayerMouse::Hover(C4Game::Active().Players.Get(Player), TargetObject, OldTargetObject, DragObject));
	}
}

int32_t C4MouseControl::UpdateSingleSelection()
{
	// Set single selection if cursor on selection object (clear prior object selection)
	if (TargetObject && (Cursor==C4MC_Cursor_Select))
		{ Selection.Clear(); Selection.Add(TargetObject, C4ObjectList::stNone); }

	// Cursor has moved off single object (or target object) selection: clear selection
	else if (Selection.GetObject())
		if (C4Game::Active().Players.Get(Player)->ObjectInCrew(Selection.GetObject())
		    || (Selection.GetObject()->Category & C4D_MouseSelect))
			Selection.Clear();

	return Selection.ObjectCount();
}

void C4MouseControl::UpdateScrolling()
{
	// Assume no scrolling
	Scrolling=false;
	// No scrolling if disabled by player
	if (pPlayer) if (pPlayer->IsViewLocked()) return;
	// Scrolling on border
	if (VpX==0)
		{ Cursor=C4MC_Cursor_Left; ScrollView(-ScrollSpeed/Viewport->Zoom,0,Viewport->ViewWdt/Viewport->Zoom,Viewport->ViewHgt/Viewport->Zoom); Scrolling=true; }
	if (VpY==0)
		{ Cursor=C4MC_Cursor_Up; ScrollView(0,-ScrollSpeed/Viewport->Zoom,Viewport->ViewWdt/Viewport->Zoom,Viewport->ViewHgt/Viewport->Zoom); Scrolling=true; }
	if (VpX==Viewport->ViewWdt-1)
		{ Cursor=C4MC_Cursor_Right; ScrollView(+ScrollSpeed/Viewport->Zoom,0,Viewport->ViewWdt/Viewport->Zoom,Viewport->ViewHgt/Viewport->Zoom); Scrolling=true; }
	if (VpY==Viewport->ViewHgt-1)
		{ Cursor=C4MC_Cursor_Down; ScrollView(0,+ScrollSpeed/Viewport->Zoom,Viewport->ViewWdt/Viewport->Zoom,Viewport->ViewHgt/Viewport->Zoom); Scrolling=true; }
	// Set correct cursor
	if ((VpX==0) && (VpY==0)) Cursor=C4MC_Cursor_UpLeft;
	if ((VpX==Viewport->ViewWdt-1) && (VpY==0)) Cursor=C4MC_Cursor_UpRight;
	if ((VpX==0) && (VpY==Viewport->ViewHgt-1)) Cursor=C4MC_Cursor_DownLeft;
	if ((VpX==Viewport->ViewWdt-1) && (VpY==Viewport->ViewHgt-1)) Cursor=C4MC_Cursor_DownRight;
}

void C4MouseControl::LeftDown()
{
	// Set flag
	LeftButtonDown=true;
	// Store down values (same MoveRightDown -> use StoreDown)
	DownX = Viewport->GetProjection() ? VpX : GameX;
	DownY = Viewport->GetProjection() ? VpY : GameY;
	downTarget = TargetObject ? TargetObject->GetHandle() : C4ObjectHandle{};
}

void C4MouseControl::LeftUp()
{
	// Ignore left up after double click
	if (LeftDoubleIgnoreUp)
	{
		LeftDoubleIgnoreUp=false;
	}
	else
	{
		// Evaluate by drag status
		switch (Drag)
		{
		// - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - -
		case C4MC_Drag_Unhandled: // nobreak
		case C4MC_Drag_None: LeftUpDragNone(); break;
			// - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - -
		case C4MC_Drag_Script: ButtonUpDragScript(); break;
			// - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - -
		}
	}
	// Update status flag
	LeftButtonDown=false;
	if(!RightButtonDown) downTarget = {};
}

void C4MouseControl::DragNone()
{
	// Cursor movement
	UpdateCursorTarget();
	// Update selection
	UpdateSingleSelection();

	// Button down: begin drag
	// Projected views can have wildly different local scales. Use display
	// pixels for their drag threshold, including across the longitude seam.
	const bool projected = Viewport->GetProjection() != nullptr;
	if ((LeftButtonDown || RightButtonDown)
	    && (Abs((projected ? VpX : GameX) - DownX) > C4MC_DragSensitivity
	        || Abs((projected ? VpY : GameY) - DownY) > C4MC_DragSensitivity))
	{
		C4Object *pressed = downTarget.Get();
		// check if target object allows scripted dragging
		if (pressed && (!FogOfWar || (pressed->Category & C4D_IgnoreFoW)))
		{
			C4Object *drag_image_obj; C4Def * drag_image_def;

			// Drag only if MD_SOURCE is set and drag image is present
			if ( (pressed->GetPropertyInt(P_MouseDrag) & C4MC_MD_DragSource) &&
			      pressed->GetDragImage(&drag_image_obj, &drag_image_def))
			{
				Drag=C4MC_Drag_Script;

				if (drag_image_obj) dragImage = drag_image_obj->GetHandle();
				else DragImageDef = drag_image_def;

				DragObject = pressed;
			}
		}

		// dragging somewhere unhandled - mark drag process so moving over a draggable object won't start a drag
		if (Drag == C4MC_Drag_None)
		{
			Drag=C4MC_Drag_Unhandled;
		}
	}
}

void C4MouseControl::LeftDouble()
{
	// Update status flag
	LeftButtonDown=false;
	// Set ignore flag for next left up
	LeftDoubleIgnoreUp=true;
	// Evaluate left double by drag status (can only be C4MC_Drag_None really)
	switch (Drag)
	{
		// - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - -
	case C4MC_Drag_None:
		// Double left click (might be on a target)
		break;
		// - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - -
	}
}

void C4MouseControl::RightDown()
{
	// Update status flag
	RightButtonDown=true;
	// Store down values (same MoveLeftDown -> use StoreDown)
	DownX = Viewport->GetProjection() ? VpX : GameX;
	DownY = Viewport->GetProjection() ? VpY : GameY;
	downTarget = TargetObject ? TargetObject->GetHandle() : C4ObjectHandle{};
}

void C4MouseControl::RightUp()
{
	// Evaluate by drag status
	switch (Drag)
	{
		// - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - -
	case C4MC_Drag_Unhandled: // nobreak
	case C4MC_Drag_None: RightUpDragNone(); break;
		// - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - -
	case C4MC_Drag_Script: ButtonUpDragScript(); break;
		// - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - -
	}
	// Update status flag
	RightButtonDown=false;
	if(!LeftButtonDown) downTarget = {};
}

void C4MouseControl::Wheel(uint32_t dwFlags)
{
}

void C4MouseControl::DragScript()
{
	// script drag should update target and selection so selection highlight on drop target is visible
	// Cursor movement
	UpdateCursorTarget();
	// Update selection
	UpdateSingleSelection();
	Cursor=C4MC_Cursor_DragDrop;
}

void C4MouseControl::LeftUpDragNone()
{
	// might be in Drag_Unknown
	Drag = C4MC_Drag_None;
	// Single left click (might be on a target)
	switch (Cursor)
	{
	case C4MC_Cursor_Select:
		// Object selection to control queue
		if (!IsPassive() && Selection.GetObject() == downTarget.Get())
			C4Game::Active().Input.Add(CID_PlrSelect, std::make_unique<C4ControlPlayerSelect>(Player,Selection,false));
		break;
	default:
		// done in script
		break;
	}
	// Clear selection
	Selection.Clear();
}

void C4MouseControl::ButtonUpDragScript()
{
	// Determine drag+drop targets
	UpdateCursorTarget();
	// Finish drag
	Drag=C4MC_Drag_None;
	DragID=C4ID::None;
	dragImage = {};
	DragImageDef = nullptr;
	C4Object *DragObject = this->DragObject;
	this->DragObject = nullptr;
	C4Object *DropObject = TargetObject;
	// drag object must exist; drop object is optional
	if (!DragObject) return;
	if (DropObject && (~DropObject->GetPropertyInt(P_MouseDrag) & C4MC_MD_DropTarget))
		DropObject = nullptr;
	// no commands if player is eliminated or doesn't exist any more
	C4Player *pPlr = C4Game::Active().Players.Get(Player);
	if (!pPlr || pPlr->Eliminated) return;
	// todo: Perform drag/drop validity check
	// now drag/drop is handled by script
	C4Game::Active().Input.Add(CID_PlrMouseMove, C4ControlPlayerMouse::DragDrop(C4Game::Active().Players.Get(Player), DropObject, DragObject));
}

void C4MouseControl::RightUpDragNone()
{

	// might be in Drag_Unknown
	Drag = C4MC_Drag_None;

	// Alternative object selection
	if (Cursor==C4MC_Cursor_Select && !IsPassive() && Selection.GetObject() == downTarget.Get())
		{ C4Game::Active().Input.Add(CID_PlrSelect, std::make_unique<C4ControlPlayerSelect>(Player,Selection,true)); }

	// TODO: Evaluate right click

}

void C4MouseControl::UpdateFogOfWar()
{
	// Assume no fog of war
	FogOfWar=false;
	// Check for fog of war
	// TODO: Check C4FoWRegion... should maybe be passed as a parameter?
	// Application.pDraw->GetFoW() might not be current at this time.
	if (/*(pPlayer->fFogOfWar && !pPlayer->FoWIsVisible(int32_t(GameX),int32_t(GameY))) || */(!C4Landscape::Active().XAxis.period && (GameX < 0 || GameX >= C4Landscape::Active().GetWidth())) ||
	    (!C4Landscape::Active().YAxis.period && (GameY < 0 || GameY >= C4Landscape::Active().GetHeight())))
	{
		FogOfWar=true;
		// allow dragging, scrolling, region selection and manipulations of objects not affected by FoW
		if (!Scrolling && (!TargetObject || !(TargetObject->Category & C4D_IgnoreFoW)))
		{
			Cursor=C4MC_Cursor_Passive;
		}
	}
}

void C4MouseControl::ShowCursor()
{
	Visible=true;
}

void C4MouseControl::HideCursor()
{
	Visible=false;
}

const char *C4MouseControl::GetCaption()
{
	return Caption.empty() ? nullptr : Caption.c_str();
}

void C4MouseControl::SetTooltipRectangle(const C4Rect &rectangle)
{
	// Set the tooltip rectangle slightly larger than originally requested.
	// The tooltip will be removed when the cursor leaves the rectangle, so make sure that the tooltip is not already disabled when the cursor moves to the border-pixel of the GUI item
	// in case the GUI item uses a different check for bounds (< vs <=) than the tooltip rectangle.
	ToolTipRectangle = C4Rect(rectangle.x - 2, rectangle.y - 2, rectangle.Wdt + 4, rectangle.Hgt + 4);
	TimeInTooltipRectangle = 0;
}

void C4MouseControl::SetTooltipText(std::string_view text)

{
	TooltipText = text;
}

C4Object *C4MouseControl::GetTargetObject()
{
	// find object
	// gui object position currently wrong...will fall apart once GUIZoom is activated
	C4Object *pObj = C4Game::Active().FindVisObject(ViewX, ViewY, Player, fctViewportGame, fctViewportGUI, GameX,GameY, C4D_MouseSelect, GuiX-fctViewportGUI.X, GuiY-fctViewportGUI.Y);
	if (!pObj) return nullptr;
	return pObj;
}

bool C4MouseControl::IsPassive()
{
	return C4Application::Instance().Control.isReplay() || Player<=NO_OWNER;
}

void C4MouseControl::ScrollView(float iX, float iY, float ViewWdt, float ViewHgt)
{
	// player assigned: scroll player view
	if (pPlayer)
		pPlayer->ScrollView(iX, iY, ViewWdt, ViewHgt);
	else if (Viewport)
	{
		// no player: Scroll fullscreen viewport
		Viewport->ScrollView(iX, iY);
	}

}

bool C4MouseControl::IsDragging()
{
	return Active && Drag == C4MC_Drag_Script;
}

bool C4MouseControl::GetLastCursorPos(int32_t *x_out_gui, int32_t *y_out_gui, int32_t *x_out_game, int32_t *y_out_game) const
{
	// safety
	if (!Active || !fMouseOwned) return false;
	// OK; assign last known pos
	*x_out_gui = GuiX; *y_out_gui = GuiY;
	*x_out_game = GameX; *y_out_game = GameY;
	return true;
}
