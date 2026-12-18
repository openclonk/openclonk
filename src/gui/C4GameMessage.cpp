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

/* Text messages drawn inside the viewport */

#include "C4Include.h"
#include "game/C4ViewProjection.h"
#include "landscape/C4Landscape.h"
#include "game/C4Game.h"
#include "gui/C4GameMessage.h"

#include "game/C4Application.h"

#include "graphics/C4Draw.h"
#include "graphics/C4GraphicsResource.h"
#include "object/C4Def.h"
#include "object/C4Object.h"
#include "player/C4Player.h"
#include "player/C4PlayerList.h"

const int32_t ObjectMsgDelayFactor = 2, GlobalMsgDelayFactor = 3; // frames per char message display time

C4GameMessage::C4GameMessage() = default;

C4GameMessage::~C4GameMessage()
{
	delete pFrameDeco;
}

void C4GameMessage::Init(int32_t iType, std::string_view sText, C4Object *pTarget, int32_t iPlayer, int32_t iX, int32_t iY, uint32_t dwClr, C4ID idDecoID, C4PropList *pSrc, uint32_t dwFlags, int width)
{
	// safety!
	if (pTarget && !pTarget->Status) pTarget = nullptr;
	// Set data
	Text = sText;
	if (pTarget) target = pTarget->GetHandle();
	X=iX; Y=iY; Wdt=width; Hgt=0;
	Player=iPlayer;
	ColorDw=dwClr;
	Type=iType;
	Delay=std::max<int32_t>(C4GM_MinDelay, Text.size() * (pTarget ? ObjectMsgDelayFactor : GlobalMsgDelayFactor));
	DecoID=idDecoID;
	this->dwFlags=dwFlags;
	pictureSource = nullptr;
	PictureDefVal.Set0();
	if (pSrc)
	{
		// retain special width/height properties when using a message box on an object-local message
		if (pTarget)
		{
			C4Value val;
			if (pSrc->GetProperty(P_Wdt, &val))
				Wdt = val.getInt();
			if (pSrc->GetProperty(P_Hgt, &val))
				Hgt = val.getInt();
		}

		// retain object or definition from the proplist
		if (auto *object = pSrc->GetObject())
			pictureObject = object->GetHandle();
		else if (auto *def = pSrc->GetDef())
			pictureSource = def;
		else if (pSrc->GetPropertyPropList(P_Source))
		{
			pictureSource = pSrc;
			PictureDefVal.SetPropList(pSrc);
		}
	}
	// Permanent message
	if (!Text.empty() && '@' == Text[0])
	{
		Delay=-1;
		Text.erase(0, 1);
	}
	// frame decoration
	delete pFrameDeco; pFrameDeco = nullptr;
	if (DecoID)
	{
		pFrameDeco = new C4GUI::FrameDecoration();
		if (!pFrameDeco->SetByDef(DecoID))
		{
			delete pFrameDeco;
			pFrameDeco = nullptr;
		}
	}
}

void C4GameMessage::Append(const char *szText, bool fNoDuplicates)
{
	// Check for duplicates
	if (fNoDuplicates)
		for (const char *pPos = Text.c_str(); *pPos; pPos = SAdvancePast(pPos, '|'))
			if (SEqual2(pPos, szText))
				return;
	// Append new line
	Text += FormatString("|%s", szText);
	Delay += SLen(szText) * (target.Get() ? ObjectMsgDelayFactor : GlobalMsgDelayFactor);
}

bool C4GameMessage::Execute()
{
	if ((Type == C4GM_Target || Type == C4GM_TargetPlayer) && !target.Get()) return false;
	// Delay / removal
	if (Delay>0) Delay--;
	if (Delay==0) return false;
	// Done
	return true;
}

int32_t DrawMessageOffset = -35; // For finding the optimum place to draw startup info & player messages...
int32_t PictureWidth = 64;
// Size of dialogue boxes (messages with a portrait) relative to the HUD; matches Scale of the tutorial guide box
constexpr float C4GM_DialogueScale = 0.8f;
int32_t PictureIndent = 10;

void C4GameMessage::Draw(C4TargetFacet &cgo, int32_t iPlayer)
{
	C4PropList *PictureDef = pictureObject.Get();
	if (!PictureDef) PictureDef = pictureSource;
	// Globals or player
	if (Type == C4GM_Global || ((Type == C4GM_GlobalPlayer) && (iPlayer == Player)))
	{
		// cgo is the GUI facet of the viewport: cgo.X/Y is its position in screen pixels, its size is
		// in GUI coordinates (screen pixels / cgo.Zoom). Messages are laid out in message units, which
		// are GUI coordinates, but smaller for dialogue boxes with a portrait (like the tutorial guide).
		// Everything is drawn in screen pixels (Application.pDraw is not zoomed here).
		const float zoom = cgo.Zoom * (PictureDef ? C4GM_DialogueScale : 1.0f);
		const float view_wdt = cgo.Wdt * cgo.Zoom / zoom, view_hgt = cgo.Hgt * cgo.Zoom / zoom; // viewport size in message units
		int32_t iTextWdt,iTextHgt;
		std::string sText;
		float x,y,wdt;
		if (dwFlags & C4GM_XRel) x = X * view_wdt / 100; else x = X;
		if (dwFlags & C4GM_YRel) y = Y * view_hgt / 100; else y = Y;
		if (dwFlags & C4GM_WidthRel) wdt = Wdt * view_wdt / 100; else wdt = Wdt;
		if (~dwFlags & C4GM_NoBreak)
		{
			// Word wrap to cgo width
			if (PictureDef)
			{
				if (!wdt) wdt = Clamp<float>(view_wdt/2, 50, std::min<float>(500, view_wdt-10));
				int32_t iUnbrokenTextWidth = C4Application::Instance().GraphicsResource.FontRegular.GetTextWidth(Text.c_str(), true);
				wdt = std::min<float>(wdt, iUnbrokenTextWidth+10);
			}
			else
			{
				if (!wdt)
					wdt = Clamp<float>(view_wdt-50, 50, 500);
				else
					wdt = Clamp<float>(wdt, 10, view_wdt-10);
			}
			iTextWdt = static_cast<int32_t>(wdt * zoom);
			std::tie(sText, iTextHgt) = C4Application::Instance().GraphicsResource.FontRegular.BreakMessage(Text.c_str(), iTextWdt, true, zoom);
		}
		else
		{
			C4Application::Instance().GraphicsResource.FontRegular.GetTextExtent(Text.c_str(), iTextWdt, iTextHgt, true);
			iTextWdt = static_cast<int32_t>(iTextWdt * zoom); iTextHgt = static_cast<int32_t>(iTextHgt * zoom);
			sText = Text;
		}
		float iDrawX = cgo.X + x * zoom;
		float iDrawY = cgo.Y + y * zoom;
		// draw message
		if (PictureDef)
		{
			const float picture_wdt = PictureWidth * zoom, picture_indent = PictureIndent * zoom;
			// inside a frame, leave some room above and below the text (like the tutorial guide box)
			const float text_padding = pFrameDeco ? 0.45f * C4Application::Instance().GraphicsResource.FontRegular.GetFontHeight() * zoom : 0.0f;
			// message with portrait
			// bottom-placed portrait message: Y-Positioning 0 refers to bottom of viewport
			if (dwFlags & C4GM_Bottom) iDrawY += view_hgt * zoom;
			else if (dwFlags & C4GM_VCenter) iDrawY += view_hgt * zoom / 2;
			if (dwFlags & C4GM_Right) iDrawX += view_wdt * zoom;
			else if (dwFlags & C4GM_HCenter) iDrawX += view_wdt * zoom / 2;
			// draw decoration
			if (pFrameDeco)
			{
				const float border_left = pFrameDeco->iBorderLeft * zoom, border_right = pFrameDeco->iBorderRight * zoom;
				const float border_top = pFrameDeco->iBorderTop * zoom, border_bottom = pFrameDeco->iBorderBottom * zoom;
				float rect_x = iDrawX, rect_y = iDrawY;
				const float rect_wdt = iTextWdt + picture_wdt + picture_indent + border_left + border_right;
				const float rect_hgt = std::max<float>(iTextHgt + 2 * text_padding, picture_wdt) + border_top + border_bottom;
				if (dwFlags & C4GM_Bottom) rect_y -= rect_hgt;
				else if (dwFlags & C4GM_VCenter) rect_y -= rect_hgt/2;
				if (dwFlags & C4GM_Right) rect_x -= rect_wdt;
				else if (dwFlags & C4GM_HCenter) rect_x -= rect_wdt/2;
				// the decoration graphics are drawn zoomed like the text
				{
					ZoomDataStackItem deco_zoom(0.0f, 0.0f, zoom);
					C4TargetFacet cgo_deco; cgo_deco.Set(cgo);
					cgo_deco.TargetX = cgo_deco.TargetY = 0;
					C4Rect rect(static_cast<int32_t>(std::lround(rect_x / zoom)), static_cast<int32_t>(std::lround(rect_y / zoom)),
					            static_cast<int32_t>(std::lround(rect_wdt / zoom)), static_cast<int32_t>(std::lround(rect_hgt / zoom)));
					pFrameDeco->Draw(cgo_deco, rect);
				}
				iDrawX = rect_x + border_left;
				iDrawY = rect_y + border_top;
			}
			else
				iDrawY -= iTextHgt;
			// draw picture
			// can only be def or object because has been checked on assignment

			C4Facet facet(cgo.Surface, iDrawX, iDrawY, picture_wdt, picture_wdt);
			if(PictureDef->GetObject())
				PictureDef->GetObject()->DrawPicture(facet);
			else if (PictureDef->GetDef())
				PictureDef->GetDef()->Draw(facet);
			else
				C4Game::Active().DrawPropListSpecImage(facet, PictureDef);

			// draw message
			C4Application::Instance().pDraw->TextOut(sText.c_str(),C4Application::Instance().GraphicsResource.FontRegular,zoom,cgo.Surface,iDrawX+picture_wdt+picture_indent,iDrawY+text_padding,ColorDw,ALeft);
		}
		else
		{
			// message without picture
			iDrawX += view_wdt * zoom / 2;
			iDrawY += (2 * view_hgt / 3 + 50) * zoom;
			if (!(dwFlags & C4GM_Bottom)) iDrawY += DrawMessageOffset * zoom;
			C4Application::Instance().pDraw->TextOut(sText.c_str(),C4Application::Instance().GraphicsResource.FontRegular,zoom,cgo.Surface,iDrawX,iDrawY,ColorDw,ACenter);
		}
	}
	// Positioned
	else if (Type == C4GM_Target || ((Type == C4GM_TargetPlayer) && (iPlayer == Player)))
	{
		C4Object *object = target.Get();
		if (!object) return;
		// adjust position by object; care about parallaxity
		float iMsgX, iMsgY, newzoom;
		object->GetDrawPosition(cgo, iMsgX, iMsgY, newzoom);
		if(~dwFlags & C4GM_YRel)
			iMsgY -= object->Def->Shape.Hgt/2+5;
		iMsgX+=X; iMsgY+=Y;
		// check output bounds
		if (Inside<float>((iMsgX - cgo.X) * newzoom, 0, cgo.Wdt * cgo.Zoom - 1) || (dwFlags & C4GM_XRel))
			if (Inside<float>((iMsgY - cgo.Y) * newzoom, 0, cgo.Hgt * cgo.Zoom - 1) || (dwFlags & C4GM_YRel))
			{
				// if the message is attached to an object and the object
				// is invisible for that player, the message won't be drawn
				if (Type == C4GM_Target)
					if (!object->IsVisible(iPlayer, false))
						return;
				// Word wrap to cgo width
				std::string sText;
				if (~dwFlags & C4GM_NoBreak)
				{
					// standard break width (in screen pixels; the text is scaled like the HUD or zoomed with the game)
					const float ui_zoom = (dwFlags & C4GM_Zoom) ? cgo.Zoom : C4Application::Instance().GetHUDScale();
					int breakWdt = Clamp<int32_t>(cgo.Wdt * cgo.Zoom, 50 * ui_zoom, 200 * ui_zoom);

					// user supplied width?
					if (Wdt)
						breakWdt = Wdt * ui_zoom;

					sText = std::get<0>(C4Application::Instance().GraphicsResource.FontRegular.BreakMessage(Text.c_str(), breakWdt, true, ui_zoom));
				}
				else
					sText = Text;

				// vertical placement
				if (dwFlags & C4GM_Bottom)
					iMsgY += Hgt; // iTHgt will be substracted below
				else if (dwFlags & C4GM_Top)
					;
				else if (dwFlags & C4GM_VCenter)
					iMsgY += Hgt / 2;

				// horizontal placement
				int alignment = ACenter;

				if (dwFlags & C4GM_Left)
					alignment = ALeft;
				else if (dwFlags & C4GM_Right)
				{
					alignment = ARight;
					iMsgX += Wdt;
				}
				else if (dwFlags & C4GM_HCenter)
					iMsgX += Wdt / 2;

				// calculate display position and adjust position by output boundaries
				float iTX, iTY;
				iTX = (iMsgX - cgo.X) * newzoom;
				iTY = (iMsgY - cgo.Y) * newzoom;
				int iTWdt, iTHgt;
				C4Application::Instance().GraphicsResource.FontRegular.GetTextExtent(sText.c_str(),iTWdt,iTHgt,true);

				// adjust zoom if needed; otherwise scaled like the UI
				float zoom = C4Application::Instance().GetHUDScale();
				if(dwFlags & C4GM_Zoom)
					zoom = cgo.Zoom;

				if (dwFlags & C4GM_Bottom)
					iTY -= zoom * float(iTHgt);
				else if (dwFlags & C4GM_VCenter)
					iTY -= zoom * float(iTHgt/2);
				else if (~dwFlags & C4GM_Top)
					iTY -= zoom * float(iTHgt); // above object is standard

				if ((dwFlags & C4GM_Right) && (dwFlags & C4GM_Zoom))
					iTX += 0.25f * float(iTWdt) * (1.0f - zoom);

				// adjustment for objects at border of screen?
				// +0.5f for proper rounding; avoids oscillations near pixel border:
				if (~dwFlags & C4GM_XRel) iTX = Clamp<float>(iTX, zoom * iTWdt/2, cgo.Wdt * cgo.Zoom - zoom * iTWdt / 2) + 0.5f;
				if (~dwFlags & C4GM_YRel) iTY = Clamp<float>(iTY, 0, cgo.Hgt * cgo.Zoom - zoom * iTHgt) + 0.5f;

				// Draw
				C4Application::Instance().pDraw->TextOut(sText.c_str(), C4Application::Instance().GraphicsResource.FontRegular, zoom,
				                           cgo.Surface,
				                           cgo.X + iTX,
				                           cgo.Y + iTY,
				                           ColorDw, alignment);
				return;
			}
	}
}

void C4GameMessage::UpdateDef(C4ID idUpdDef)
{
	// frame deco might be using updated/deleted def
	if (pFrameDeco)
	{
		if (!pFrameDeco->UpdateGfx())
		{
			delete pFrameDeco;
			pFrameDeco = nullptr;
		}
	}
}

C4GameMessageList::C4GameMessageList()
{
	Default();
}

C4GameMessageList::~C4GameMessageList()
{
	Clear();
}

void C4GameMessageList::Default()
{
	First=nullptr;
}

void C4GameMessageList::ClearPointers(C4Object *pObj)
{
	C4GameMessage *cmsg,*next,*prev=nullptr;
	for (cmsg=First; cmsg; cmsg=next)
	{
		next=cmsg->Next;
		if (cmsg->target.Get()==pObj)
			{ delete cmsg; if (prev) prev->Next=next; else First=next; }
		else
			prev=cmsg;
	}
}

void C4GameMessageList::Clear()
{
	C4GameMessage *cmsg,*next;
	for (cmsg=First; cmsg; cmsg=next)
	{
		next=cmsg->Next;
		delete cmsg;
	}
	First=nullptr;
}

void C4GameMessageList::Execute()
{
	C4GameMessage *cmsg,*next,*prev=nullptr;
	for (cmsg=First; cmsg; cmsg=next)
	{
		next=cmsg->Next;
		if (!cmsg->Execute())
			{ delete cmsg; if (prev) prev->Next=next; else First=next; }
		else
			prev=cmsg;
	}
}

bool C4GameMessageList::New(int32_t iType, const char *szText, C4Object *pTarget, int32_t iPlayer, int32_t iX, int32_t iY, uint32_t dwClr, C4ID idDecoID, C4PropList *pSrc, uint32_t dwFlags, int32_t width)
{
	return New(iType, szText ? std::string_view(szText) : std::string_view(), pTarget, iPlayer, iX, iY, dwClr, idDecoID, pSrc, dwFlags, width);
}

bool C4GameMessageList::New(int32_t iType, std::string_view sText, C4Object *pTarget, int32_t iPlayer, int32_t iX, int32_t iY, uint32_t dwClr, C4ID idDecoID, C4PropList *pSrc, uint32_t dwFlags, int32_t width)
{
	if (!(dwFlags & C4GM_Multiple))
	{
		// Clear messages with same target
		if (pTarget) ClearPointers(pTarget);

		// Clear other global messages for the given player
		if (iType == C4GM_Global || iType == C4GM_GlobalPlayer) ClearPlayers(iPlayer, dwFlags & C4GM_PositioningFlags);
	}

	// Object deleted?
	if (pTarget && !pTarget->Status) return false;

	// Empty message? (only deleting old message)
	if (sText.empty()) return true;


	// Add new message
	C4GameMessage *msgNew = new C4GameMessage;
	msgNew->Init(iType, sText,pTarget,iPlayer,iX,iY,dwClr, idDecoID, pSrc, dwFlags, width);
	msgNew->Next=First;
	First=msgNew;

	return true;
}

bool C4GameMessageList::Append(int32_t iType, const char *szText, C4Object *pTarget, int32_t iPlayer, int32_t iX, int32_t iY, uint32_t bCol, bool fNoDuplicates)
{
	C4GameMessage *cmsg = nullptr;
	if (iType == C4GM_Target)
	{
		for (cmsg=First; cmsg; cmsg=cmsg->Next)
			if (pTarget == cmsg->target.Get())
				break;
	}
	if (iType == C4GM_Global || iType == C4GM_GlobalPlayer)
	{
		for (cmsg=First; cmsg; cmsg=cmsg->Next)
			if (iPlayer == cmsg->Player)
				break;
	}
	if (!cmsg || pTarget!=cmsg->target.Get())
	{
		New(iType, szText, pTarget, iPlayer, iX, iY, bCol);
	}
	else
	{
		cmsg->Append(szText, fNoDuplicates);
	}
	return true;
}

void C4GameMessageList::ClearPlayers(int32_t iPlayer, int32_t dwPositioningFlags)
{
	C4GameMessage *cmsg,*next,*prev=nullptr;
	for (cmsg=First; cmsg; cmsg=next)
	{
		next=cmsg->Next;
		if ( (cmsg->Type == C4GM_Global || cmsg->Type == C4GM_GlobalPlayer) && cmsg->Player==iPlayer && cmsg->GetPositioningFlags() == dwPositioningFlags)
			{ delete cmsg; if (prev) prev->Next=next; else First=next; }
		else
			prev=cmsg;
	}
}

void C4GameMessageList::UpdateDef(C4ID idUpdDef)
{
	C4GameMessage *cmsg;
	for (cmsg=First; cmsg; cmsg=cmsg->Next) cmsg->UpdateDef(idUpdDef);
}

void C4GameMessageList::Draw(C4TargetFacet &gui_cgo, C4TargetFacet &cgo, int32_t iPlayer, const C4ViewProjection *projection)
{
	C4GameMessage *cmsg;
	for (cmsg=First; cmsg; cmsg=cmsg->Next)
	{
		C4Object *object = cmsg->target.Get();
		if ((object && (object->Category & C4D_Foreground)) || cmsg->Type == C4GM_Global || cmsg->Type == C4GM_GlobalPlayer)
			cmsg->Draw(gui_cgo,iPlayer);
		else if (projection && object)
		{
			// Project the anchor, keeping the text itself upright.
			const float x = object->GetRenderX(), y = object->GetRenderY();
			float wx, wy;
			projection->GameToWindow(x, y, wx, wy);
			C4TargetFacet image;
			image.Set(cgo);
			image.TargetX = x - wx / cgo.Zoom;
			image.TargetY = y - wy / cgo.Zoom;
			cmsg->Draw(image, iPlayer);
		}
		else
		{
			const auto &land = C4Landscape::Active();
			if (!land.Wraps() || !object) cmsg->Draw(cgo, iPlayer);
			else
			{
				const float x = object->GetRenderX(), y = object->GetRenderY();
				land.ForEachImage(cgo.TargetX, cgo.TargetY, cgo.Wdt, cgo.Hgt, x, y, x, y, [&](int dx, int dy)
				{
					C4TargetFacet image;
					image.Set(cgo);
					image.TargetX -= dx;
					image.TargetY -= dy;
					cmsg->Draw(image, iPlayer);
				});
			}
		}
	}
}

void GameMsgObject(const char *szText, C4Object *pTarget)
{
	C4Game::Active().Messages.New(C4GM_Target, szText, pTarget, NO_OWNER, 0, 0, C4RGB(0xff, 0xff, 0xff));
}

void GameMsgObjectPlayer(const char *szText, C4Object *pTarget, int32_t iPlayer)
{
	C4Game::Active().Messages.New(C4GM_TargetPlayer, szText, pTarget, iPlayer, 0, 0, C4RGB(0xff, 0xff, 0xff));
}

void GameMsgObjectError(const char *szText, C4Object *pTarget, bool Red)
{
	C4Game::Active().Messages.New(C4GM_TargetPlayer, szText, pTarget, pTarget->Controller, 0, 0, Red ? C4RGB(0xca, 0, 0) : C4RGB(0xff, 0xff, 0xff));
}

void GameMsgObjectDw(const char *szText, C4Object *pTarget, uint32_t dwClr)
{
	C4Game::Active().Messages.New(C4GM_Target, szText, pTarget, NO_OWNER, 0, 0, dwClr);
}

