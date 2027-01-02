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

/* Logic for C4Object: Graphics and drawing */

#include "C4Include.h"
#include "landscape/C4Landscape.h"
#include "game/C4GameScript.h"
#include "game/C4Application.h"
#include "game/C4Game.h"
#include "C4ForbidLibraryCompilation.h"
#include "object/C4Object.h"

#include "game/C4GraphicsSystem.h"
#include "graphics/C4Draw.h"
#include "graphics/C4GraphicsResource.h"
#include "landscape/C4Particles.h"
#include "lib/StdColors.h"
#include "object/C4Command.h"
#include "object/C4Def.h"
#include "object/C4DefList.h"
#include "object/C4GameObjects.h"
#include "object/C4MeshDenumerator.h"


#ifndef USE_CONSOLE
static void DrawVertex(C4Facet &cgo, float tx, float ty, int32_t col, int32_t contact)
{
	if (Inside<int32_t>(tx,cgo.X,cgo.X+cgo.Wdt) && Inside<int32_t>(ty,cgo.Y,cgo.Y+cgo.Hgt))
	{
		C4Application::Instance().pDraw->DrawLineDw(cgo.Surface, tx - 1, ty, tx + 1, ty, col, 0.5f);
		C4Application::Instance().pDraw->DrawLineDw(cgo.Surface, tx, ty - 1, tx, ty + 1, col, 0.5f);
		if (contact) C4Application::Instance().pDraw->DrawFrameDw(cgo.Surface,tx-1.5,ty-1.5,tx+1.5,ty+1.5,C4RGB(0xff, 0xff, 0xff));
	}
}
#endif

void C4Object::UpdateGraphics(bool fGraphicsChanged, bool fTemp)
{
	// check color
	if (!fTemp) if (!pGraphics->IsColorByOwner()) Color=0;
	// new grafics: update face
	if (fGraphicsChanged)
	{
		// Keep mesh instance if it uses the same underlying mesh
		if(!pMeshInstance || pGraphics->Type != C4DefGraphics::TYPE_Mesh ||
		   &pMeshInstance->GetMesh() != pGraphics->Mesh.get())
		{
			// If this mesh is attached somewhere, detach it before deletion
			if(pMeshInstance && pMeshInstance->GetAttachParent() != nullptr)
			{
				// TODO: If the new mesh has a bone with the same name, we could try updating...
				StdMeshInstance::AttachedMesh* attach_parent = pMeshInstance->GetAttachParent();
				attach_parent->Parent->DetachMesh(attach_parent->Number);
			}

			pMeshInstance.reset();

			if (pGraphics->Type == C4DefGraphics::TYPE_Mesh)
			{
				pMeshInstance = std::make_unique<StdMeshInstance>(*pGraphics->Mesh, Def->GrowthType ? 1.0f : static_cast<float>(Con)/static_cast<float>(FullCon));
				pMeshInstance->SetFaceOrderingForClrModulation(ColorMod);
			}
		}

		// update face - this also puts any SolidMask
		UpdateFace(false);
	}
}

void C4Object::DrawFaceImpl(C4TargetFacet &cgo, bool action, float fx, float fy, float fwdt, float fhgt, float tx, float ty, float twdt, float thgt, C4DrawTransform* transform) const
{
	C4Surface* sfc;
	switch (GetGraphics()->Type)
	{
	case C4DefGraphics::TYPE_None:
		// no graphics.
		break;
	case C4DefGraphics::TYPE_Bitmap:
		sfc = action ? Action.Facet.Surface : GetGraphics()->GetBitmap(Color);

		C4Application::Instance().pDraw->Blit(sfc,
		              fx, fy, fwdt, fhgt,
		              cgo.Surface, tx, ty, twdt, thgt,
		              true, transform);
		break;
	case C4DefGraphics::TYPE_Mesh:
		C4Value value;
		GetProperty(P_MeshTransformation, &value);
		StdMeshMatrix matrix;
		if (!C4ValueToMatrix(value, &matrix))
			matrix = StdMeshMatrix::Identity();

		const float render_r = GetRenderR();
		if (render_r != 0.0f)
		{
			// Rotation should happen around the mesh center after application of any mesh transformation
			// So translate back by the transformed mesh center before rotation
			auto mesh_center = pMeshInstance->GetMesh().GetBoundingBox().GetCenter();
			mesh_center = matrix * mesh_center;
			matrix = StdMeshMatrix::Translate(-mesh_center.x, -mesh_center.y, -mesh_center.z) * matrix;
			matrix = StdMeshMatrix::Rotate(render_r * (M_PI / 180.0f), 0.0f, 0.0f, 1.0f) * matrix;
			matrix = StdMeshMatrix::Translate(mesh_center.x, mesh_center.y, mesh_center.z) * matrix;
		}

		if(twdt != fwdt || thgt != fhgt)
		{
			// Also scale Z so that the mesh is not totally distorted and
			// so that normals halfway keep pointing into sensible directions.
			// We don't have a better guess so use the geometric mean for Z scale.
			matrix = StdMeshMatrix::Scale(twdt/fwdt,thgt/fhgt,std::sqrt(twdt*thgt/(fwdt*fhgt))) * matrix;
		}

		C4Application::Instance().pDraw->SetMeshTransform(&matrix);

		C4Application::Instance().pDraw->RenderMesh(*pMeshInstance, cgo.Surface, tx, ty, twdt, thgt, Color, transform);
		C4Application::Instance().pDraw->SetMeshTransform(nullptr);
		break;
	}
}

void C4Object::DrawFace(C4TargetFacet &cgo, float offX, float offY, int32_t iPhaseX, int32_t iPhaseY) const
{
	const auto swdt = float(Def->Shape.Wdt);
	const auto shgt = float(Def->Shape.Hgt);
	// Grow Type Display
	auto fx = float(swdt * iPhaseX);
	auto fy = float(shgt * iPhaseY);
	auto fwdt = float(swdt);
	auto fhgt = float(shgt);

	float stretch_factor = static_cast<float>(Con) / FullCon;
	float tx = offX + Def->Shape.GetX() * stretch_factor;
	float ty = offY + Def->Shape.GetY() * stretch_factor;
	float twdt = swdt * stretch_factor;
	float thgt = shgt * stretch_factor;

	// Construction Type Display
	if (!Def->GrowthType)
	{
		tx = offX + Def->Shape.GetX();
		twdt = swdt;

		fy += fhgt - thgt;
		fhgt = thgt;
	}

	C4DrawTransform transform;
	bool transform_active = false;
	if (pDrawTransform)
	{
		transform.SetTransformAt(*pDrawTransform, offX, offY);
		transform_active = true;
	}

	// Meshes aren't rotated via DrawTransform to ensure lighting is applied correctly.
	const float render_r = GetRenderR();
	if (GetGraphics()->Type != C4DefGraphics::TYPE_Mesh && Def->Rotateable && render_r != 0.0f)
	{
		if (pDrawTransform)
			transform.Rotate(render_r, offX, offY);
		else
			transform.SetRotate(render_r, offX, offY);
		transform_active = true;
	}

	DrawFaceImpl(cgo, false, fx, fy, fwdt, fhgt, tx, ty, twdt, thgt, transform_active ? &transform : nullptr);
}

void C4Object::DrawActionFace(C4TargetFacet &cgo, float offX, float offY, float render_r) const
{
	// This should not be called for meshes since Facet has no meaning
	// for them. Only use DrawFace() with meshes!
	assert(GetGraphics()->Type == C4DefGraphics::TYPE_Bitmap);
	C4PropList* pActionDef = GetAction();

	// Regular action facet
	const auto swdt = float(Action.Facet.Wdt);
	const auto shgt = float(Action.Facet.Hgt);
	int32_t iPhase = Action.Phase;
	if (pActionDef->GetPropertyInt(P_Reverse)) iPhase = pActionDef->GetPropertyInt(P_Length) - 1 - Action.Phase;

	// Grow Type Display
	auto fx = float(Action.Facet.X + swdt * iPhase);
	auto fy = float(Action.Facet.Y + shgt * Action.DrawDir);
	auto fwdt = float(swdt);
	auto fhgt = float(shgt);

	// draw stretched towards shape center with transform
	float stretch_factor = static_cast<float>(Con) / FullCon;
	float tx = (Def->Shape.GetX() + Action.FacetX) * stretch_factor + offX;
	float ty = (Def->Shape.GetY() + Action.FacetY) * stretch_factor + offY;
	float twdt = swdt * stretch_factor;
	float thgt = shgt * stretch_factor;

	// Construction Type Display
	if (!Def->GrowthType)
	{
		// FIXME
		if (Con != FullCon)
		{
			// incomplete constructions do not show actions
			DrawFace(cgo, offX, offY);
			return;
		}
		tx = Def->Shape.GetX() + Action.FacetX + offX;
		twdt = swdt;
		float offset_from_top = shgt * std::max(FullCon - Con, 0) / FullCon;
		fy += offset_from_top;
		fhgt -= offset_from_top;
	}
	
	C4DrawTransform transform;
	bool transform_active = false;
	if (pDrawTransform)
	{
		transform.SetTransformAt(*pDrawTransform, offX, offY);
		transform_active = true;
	}

	// Meshes aren't rotated via DrawTransform to ensure lighting is applied correctly.
	if (GetGraphics()->Type != C4DefGraphics::TYPE_Mesh && Def->Rotateable && render_r != 0.0f)
	{
		if (pDrawTransform)
			transform.Rotate(render_r, offX, offY);
		else
			transform.SetRotate(render_r, offX, offY);
		transform_active = true;
	}

	DrawFaceImpl(cgo, true, fx, fy, fwdt, fhgt, tx, ty, twdt, thgt, transform_active ? &transform : nullptr);
}

bool C4Object::IsOutsideView(const C4TargetFacet &cgo, float offX, float offY) const
{
#ifndef USE_CONSOLE
	// Meshes, transformations, overlays and particles are not limited to the shape
	if (GetGraphics()->Type != C4DefGraphics::TYPE_Bitmap || pDrawTransform || pGfxOverlay || FrontParticles) return false;
	// Area of the object and action graphics. Depending on the definition,
	// they are drawn at full size or scaled in one or both directions.
	const auto &shape = Def->Shape;
	float x1 = shape.GetX(), y1 = shape.GetY();
	float x2 = x1 + shape.Wdt, y2 = y1 + shape.Hgt;
	if (Action.Facet.Surface)
	{
		const float ax = shape.GetX() + Action.FacetX, ay = shape.GetY() + Action.FacetY;
		x1 = std::min(x1, ax); y1 = std::min(y1, ay);
		x2 = std::max(x2, ax + Action.Facet.Wdt); y2 = std::max(y2, ay + Action.Facet.Hgt);
	}
	const float scale = static_cast<float>(Con) / FullCon;
	x1 = std::min(x1, x1 * scale); y1 = std::min(y1, y1 * scale);
	x2 = std::max(x2, x2 * scale); y2 = std::max(y2, y2 * scale);
	if (Def->Rotateable && GetRenderR() != 0.0f)
	{
		const float radius = std::hypot(std::max(-x1, x2), std::max(-y1, y2));
		x1 = y1 = -radius;
		x2 = y2 = radius;
	}
	return C4Application::Instance().pDraw->IsRectOutsideView(cgo.Surface, offX + x1, offY + y1, offX + x2, offY + y2);
#else
	return false;
#endif
}

void C4Object::Draw(C4TargetFacet &cgo, int32_t iByPlayer, DrawMode eDrawMode, float offX, float offY)
{
#ifndef USE_CONSOLE
	C4Facet ccgo;

	// Status
	if (!Status || !Def) return;

	// visible?
	if (!IsVisible(iByPlayer, !!eDrawMode)) return;

	// Set up custom uniforms.
	auto uniform_popper = C4Application::Instance().pDraw->scriptUniform.Push(this);

	// Line
	if (Def->Line) { DrawLine(cgo, iByPlayer); return; }

	// background particles (bounds not checked)
	if (BackParticles) BackParticles->Draw(cgo, this);

	// Object output position
	float newzoom = cgo.Zoom;
	if (eDrawMode!=ODM_Overlay)
	{
		if (!GetDrawPosition(cgo, offX, offY, newzoom)) return;
	}
	ZoomDataStackItem zdsi(newzoom);

	bool fYStretchObject=false;
	C4PropList* pActionDef = GetAction();
	if (pActionDef)
		if (pActionDef->GetPropertyInt(P_FacetTargetStretch))
			fYStretchObject=true;

	// Set audibility
	if (!eDrawMode) SetAudibilityAt(cgo, GetX(), GetY(), iByPlayer);

	// Output boundary
	if (!fYStretchObject && !eDrawMode && !(Category & C4D_Parallax))
	{
		// For actions with a custom facet set, check against that action facet. Otherwise (or with oversize objects), just check against shape.
		if (pActionDef && fix_r == Fix0 && !pActionDef->GetPropertyInt(P_FacetBase) && Con <= FullCon && Action.Facet.Wdt)
		{
			// active
			if ( !Inside<float>(offX+Shape.GetX()+Action.FacetX,cgo.X-Action.Facet.Wdt,cgo.X+cgo.Wdt)
			     || (!Inside<float>(offY+Shape.GetY()+Action.FacetY,cgo.Y-Action.Facet.Hgt,cgo.Y+cgo.Hgt)) )
				{
					if (FrontParticles && !Contained) FrontParticles->Draw(cgo, this);
					return;
				}
		}
		else
			// idle
			if ( !Inside<float>(offX+Shape.GetX(),cgo.X-Shape.Wdt,cgo.X+cgo.Wdt)
			     || (!Inside<float>(offY+Shape.GetY(),cgo.Y-Shape.Hgt,cgo.Y+cgo.Hgt)) )
				{
					if (FrontParticles && !Contained) FrontParticles->Draw(cgo, this);
					return; 
				}
	}
	// Parallax objects have their own zoom, so cgo does not tell which part of them is visible.
	else if (!fYStretchObject && !eDrawMode && IsOutsideView(cgo, offX, offY))
		return;

	// ensure correct color is set (and lazy bitmap is uploaded before blitting)
	if (GetGraphics()->Type == C4DefGraphics::TYPE_Bitmap)
		GetGraphics()->GetBitmap(Color);

	// Debug Display //////////////////////////////////////////////////////////////////////
	if (C4Application::Instance().GraphicsSystem.ShowCommand && !eDrawMode)
	{
		C4Command *pCom;
		int32_t ccx=GetX(),ccy=GetY();
		float offX1, offY1, offX2, offY2, newzoom;
		std::string szCommand;
		std::string Cmds;
		int32_t iMoveTos=0;
		for (pCom=Command; pCom; pCom=pCom->Next)
		{
			int goalX = 0, goalY = 0;
			if (pCom->Command == C4CMD_MoveTo || pCom->Command == C4CMD_Transfer)
			{
				goalX = pCom->Tx._getInt();
				goalY = pCom->Ty;
				C4Landscape::Active().Nearest(ccx, ccy, goalX, goalY);
			}
			switch (pCom->Command)
			{
			case C4CMD_MoveTo:
				// Angle
				int32_t iAngle; iAngle=Angle(ccx,ccy,goalX,goalY); while (iAngle>180) iAngle-=360;
				// Path
				if(GetDrawPosition(cgo, ccx, ccy, cgo.Zoom, offX1, offY1, newzoom) &&
				   GetDrawPosition(cgo, goalX, goalY, cgo.Zoom, offX2, offY2, newzoom))
				{
					ZoomDataStackItem zdsi(newzoom);
					C4Application::Instance().pDraw->DrawLineDw(cgo.Surface,offX1,offY1,offX2,offY2,C4RGB(0xca,0,0));
					C4Application::Instance().pDraw->DrawFrameDw(cgo.Surface,offX2-1,offY2-1,offX2+1,offY2+1,C4RGB(0xca,0,0));
				}

				ccx=goalX; ccy=goalY;
				// Message
				iMoveTos++; szCommand.clear();
				break;
			case C4CMD_Put:
				szCommand = FormatString("%s %s to %s",CommandName(pCom->Command),pCom->Target2 ? pCom->Target2->GetName() : pCom->Data ? pCom->Data.GetDataString().c_str() : "Content",pCom->Target ? pCom->Target->GetName() : "");
				break;
			case C4CMD_Buy: case C4CMD_Sell:
				szCommand = FormatString("%s %s at %s",CommandName(pCom->Command),pCom->Data.GetDataString().c_str(),pCom->Target ? pCom->Target->GetName() : "closest base");
				break;
			case C4CMD_Acquire:
				szCommand = FormatString("%s %s",CommandName(pCom->Command),pCom->Data.GetDataString().c_str());
				break;
			case C4CMD_Call:
				szCommand = FormatString("%s %s in %s",CommandName(pCom->Command),pCom->Text->GetCStr(),pCom->Target ? pCom->Target->GetName() : "(null)");
				break;
			case C4CMD_None:
				szCommand.clear();
				break;
			case C4CMD_Transfer:
				// Path
				if(GetDrawPosition(cgo, ccx, ccy, cgo.Zoom, offX1, offY1, newzoom) &&
				   GetDrawPosition(cgo, goalX, goalY, cgo.Zoom, offX2, offY2, newzoom))
				{
					ZoomDataStackItem zdsi(newzoom);
					C4Application::Instance().pDraw->DrawLineDw(cgo.Surface,offX1,offY1,offX2,offY2,C4RGB(0,0xca,0));
					C4Application::Instance().pDraw->DrawFrameDw(cgo.Surface,offX2-1,offY2-1,offX2+1,offY2+1,C4RGB(0,0xca,0));
				}

				ccx=goalX; ccy=goalY;
				// Message
				szCommand = FormatString("%s %s",CommandName(pCom->Command),pCom->Target ? pCom->Target->GetName() : "");
				break;
			default:
				szCommand = FormatString("%s %s",CommandName(pCom->Command),pCom->Target ? pCom->Target->GetName() : "");
				break;
			}
			// Compose command stack message
			if (!szCommand.empty())
			{
				// End MoveTo stack first
				if (iMoveTos) { Cmds += '|'; Cmds += FormatString("%dx MoveTo",iMoveTos); iMoveTos=0; }
				// Current message
				Cmds += '|';
				if (pCom->Finished) Cmds += "<i>";
				Cmds += szCommand;
				if (pCom->Finished) Cmds += "</i>";
			}
		}
		// Open MoveTo stack
		if (iMoveTos) { Cmds += '|'; Cmds += FormatString("%dx MoveTo",iMoveTos); iMoveTos=0; }
		// Draw message
		int32_t cmwdt,cmhgt;  C4Application::Instance().GraphicsResource.FontRegular.GetTextExtent(Cmds.c_str(),cmwdt,cmhgt,true);
		C4Application::Instance().pDraw->TextOut(Cmds.c_str(), C4Application::Instance().GraphicsResource.FontRegular, 1.0, cgo.Surface,offX,offY+Shape.GetY()-10-cmhgt,C4Draw::DEFAULT_MESSAGE_COLOR,ACenter);
	}
	// Debug Display ///////////////////////////////////////////////////////////////////////////////

	// Don't draw (show solidmask)
	if (C4Application::Instance().GraphicsSystem.Show8BitSurface != 0)
		if (SolidMask.Wdt)
		{
			// DrawSolidMask(cgo); - no need to draw it, because the 8bit-surface will be shown
			return;
		}

	// Contained check
	if (Contained && !eDrawMode) return;

	// Visibility inside FoW
	const C4FoWRegion* pOldFoW = C4Application::Instance().pDraw->GetFoW();
	if(pOldFoW && (Category & C4D_IgnoreFoW))
		C4Application::Instance().pDraw->SetFoW(nullptr);

	// color modulation (including construction sign...)
	if (ColorMod != 0xffffffff || BlitMode) if (!eDrawMode) PrepareDrawing();

	// Not active or rotated: BaseFace only
	if (!pActionDef)
	{
		DrawFace(cgo, offX, offY);
	}

	// Active
	else
	{
		// FacetBase
		if (pActionDef->GetPropertyInt(P_FacetBase) || GetGraphics()->Type != C4DefGraphics::TYPE_Bitmap)
			DrawFace(cgo, offX, offY, 0, Action.DrawDir);

		// Special: stretched action facet
		if (Action.Facet.Surface && pActionDef->GetPropertyInt(P_FacetTargetStretch))
		{
			if (Action.Target)
				C4Application::Instance().pDraw->Blit(Action.Facet.Surface,
				              float(Action.Facet.X),float(Action.Facet.Y),float(Action.Facet.Wdt),float(Action.Facet.Hgt),
				              cgo.Surface,
				              offX + Shape.GetX() + Action.FacetX, offY + Shape.GetY() + Action.FacetY,Action.Facet.Wdt,
				              C4Landscape::Active().YAxis.DeltaF(GetRenderY(), Action.Target->GetRenderY()) + Action.Target->Shape.GetY() - Shape.GetY() - Action.FacetY,
				              true);
		}
		else if (Action.Facet.Surface)
			DrawActionFace(cgo, offX, offY, GetRenderR());
	}

	// end of color modulation
	if (ColorMod != 0xffffffff || BlitMode) if (!eDrawMode) FinishedDrawing();

	// draw overlays - after blit mode changes, because overlay gfx set their own
	if (pGfxOverlay) if (eDrawMode!=ODM_BaseOnly)
			for (C4GraphicsOverlay *pGfxOvrl = pGfxOverlay; pGfxOvrl; pGfxOvrl = pGfxOvrl->GetNext())
				if (!pGfxOvrl->IsPicture())
					pGfxOvrl->Draw(cgo, this, iByPlayer);

	// local particles in front of the object
	if (eDrawMode!=ODM_BaseOnly) 
	{
		if (FrontParticles)
			FrontParticles->Draw(cgo, this);
	}

	// Debug Display ////////////////////////////////////////////////////////////////////////
	if (C4Application::Instance().GraphicsSystem.ShowVertices) if (eDrawMode!=ODM_BaseOnly)
		{
			int32_t cnt;
			if (Shape.VtxNum>1)
				for (cnt=0; cnt<Shape.VtxNum; cnt++)
				{
					DrawVertex(cgo,
					           offX+Shape.VtxX(cnt),
					           offY+Shape.VtxY(cnt),
					           (Shape.VtxCNAT(cnt) & CNAT_NoCollision) ? C4RGB(0, 0, 0xff) : (Mobile ? C4RGB(0xff, 0, 0) : C4RGB(0xef, 0xef, 0)),
					           Shape.VtxContactCNAT(cnt));
				}
		}

	if (C4Application::Instance().GraphicsSystem.ShowEntrance) if (eDrawMode!=ODM_BaseOnly)
		{
			if (OCF & OCF_Entrance)
				C4Application::Instance().pDraw->DrawFrameDw(cgo.Surface,offX+Def->Entrance.x,
				                             offY+Def->Entrance.y,
				                             offX+Def->Entrance.x+Def->Entrance.Wdt-1,
				                             offY+Def->Entrance.y+Def->Entrance.Hgt-1,
				                             C4RGB(0, 0, 0xff));
			if (OCF & OCF_Collection)
				C4Application::Instance().pDraw->DrawFrameDw(cgo.Surface,offX+Def->Collection.x,
				                             offY+Def->Collection.y,
				                             offX+Def->Collection.x+Def->Collection.Wdt-1,
				                             offY+Def->Collection.y+Def->Collection.Hgt-1,
				                             C4RGB(0xca, 0, 0));
		}

	if (C4Application::Instance().GraphicsSystem.ShowAction) if (eDrawMode!=ODM_BaseOnly)
		{
			if (pActionDef)
			{
				std::string str = FormatString("%s (%d)",pActionDef->GetName(),Action.Phase);
				int32_t cmwdt,cmhgt; C4Application::Instance().GraphicsResource.FontRegular.GetTextExtent(str.c_str(),cmwdt,cmhgt,true);
				C4Application::Instance().pDraw->TextOut(str.c_str(), C4Application::Instance().GraphicsResource.FontRegular,
				                           1.0, cgo.Surface, offX, offY + Shape.GetY() - cmhgt,
				                           InLiquid ? 0xfa0000FF : C4Draw::DEFAULT_MESSAGE_COLOR, ACenter);
			}
		}
	// Debug Display ///////////////////////////////////////////////////////////////////////

	// Restore visibility inside FoW
	if (pOldFoW) C4Application::Instance().pDraw->SetFoW(pOldFoW);
#endif
}

void C4Object::DrawTopFace(C4TargetFacet &cgo, int32_t iByPlayer, DrawMode eDrawMode, float offX, float offY)
{
#ifndef USE_CONSOLE
	// Status
	if (!Status || !Def) return;
	// visible?
	if (!IsVisible(iByPlayer, eDrawMode==ODM_Overlay)) return;
	// target pos (parallax)
	float newzoom = cgo.Zoom;
	if (eDrawMode!=ODM_Overlay) GetDrawPosition(cgo, offX, offY, newzoom);
	ZoomDataStackItem zdsi(newzoom);
	// TopFace
	if (!(TopFace.Surface || (OCF & OCF_Construct))) return;
	// Output bounds check
	if (!Inside<float>(offX, cgo.X - Shape.Wdt, cgo.X + cgo.Wdt)
	    || !Inside<float>(offY, cgo.Y - Shape.Hgt, cgo.Y + cgo.Hgt))
		return;
	// Don't draw (show solidmask)
	if (C4Application::Instance().GraphicsSystem.Show8BitSurface != 0 && SolidMask.Wdt) return;
	// Contained
	if (Contained) if (eDrawMode!=ODM_Overlay) return;
	// Construction sign
	if (OCF & OCF_Construct && fix_r == Fix0)
		if (eDrawMode!=ODM_BaseOnly)
		{
			C4Facet &fctConSign = C4Application::Instance().GraphicsResource.fctConstruction;
			C4Application::Instance().pDraw->Blit(fctConSign.Surface,
			              fctConSign.X, fctConSign.Y,
			              fctConSign.Wdt, fctConSign.Hgt,
			              cgo.Surface,
			              offX + Shape.GetX(), offY + Shape.GetY() + Shape.Hgt - fctConSign.Hgt,
			              fctConSign.Wdt, fctConSign.Hgt, true);
		}
	if(TopFace.Surface)
	{
		// FacetTopFace: Override TopFace.GetX()/GetY()
		C4PropList* pActionDef = GetAction();
		if (pActionDef && pActionDef->GetPropertyInt(P_FacetTopFace))
		{
			int32_t iPhase = Action.Phase;
			if (pActionDef->GetPropertyInt(P_Reverse)) iPhase = pActionDef->GetPropertyInt(P_Length) - 1 - Action.Phase;
			TopFace.X = pActionDef->GetPropertyInt(P_X) + Def->TopFace.x + pActionDef->GetPropertyInt(P_Wdt) * iPhase;
			TopFace.Y = pActionDef->GetPropertyInt(P_Y) + Def->TopFace.y + pActionDef->GetPropertyInt(P_Hgt) * Action.DrawDir;
		}
		// ensure correct color is set
		if (GetGraphics()->Type == C4DefGraphics::TYPE_Bitmap)
			GetGraphics()->GetBitmap(Color);
		// color modulation
		if (!eDrawMode) PrepareDrawing();
		// Draw top face bitmap
		if (Con!=FullCon && Def->GrowthType)
			// stretched
			C4Application::Instance().pDraw->Blit(TopFace.Surface,
				            TopFace.X, TopFace.Y, TopFace.Wdt, TopFace.Hgt,
				            cgo.Surface,
				            offX + Shape.GetX() + float(Def->TopFace.tx * Con) / FullCon, offY + Shape.GetY() + float(Def->TopFace.ty * Con) / FullCon,
				            float(TopFace.Wdt * Con) / FullCon, float(TopFace.Hgt * Con) / FullCon,
				            true, pDrawTransform ? &C4DrawTransform(*pDrawTransform, offX, offY) : nullptr);
		else
			// normal
			C4Application::Instance().pDraw->Blit(TopFace.Surface,
				            TopFace.X,TopFace.Y,
				            TopFace.Wdt,TopFace.Hgt,
				            cgo.Surface,
				            offX + Shape.GetX() + Def->TopFace.tx, offY + Shape.GetY() + Def->TopFace.ty,
				            TopFace.Wdt, TopFace.Hgt,
				            true, pDrawTransform ? &C4DrawTransform(*pDrawTransform, offX, offY) : nullptr);
	}
	// end of color modulation
	if (!eDrawMode) FinishedDrawing();
#endif
}

#ifndef USE_CONSOLE
namespace
{
struct LinePoint
{
	float x, y;
	float distance = 0;
	float offset_x = 0, offset_y = 0;
};

struct LineSegment
{
	float normal_x, normal_y, length;
};

void SetLineJoins(std::vector<LinePoint> &points, const std::vector<LineSegment> &segments, float half_width)
{
	points.front().offset_x = segments.front().normal_x * half_width;
	points.front().offset_y = segments.front().normal_y * half_width;
	points.back().offset_x = segments.back().normal_x * half_width;
	points.back().offset_y = segments.back().normal_y * half_width;
	for (size_t i = 1; i < segments.size(); ++i)
	{
		const auto &before = segments[i - 1], &after = segments[i];
		const float x = before.normal_x + after.normal_x;
		const float y = before.normal_y + after.normal_y;
		const float length = std::hypot(x, y);
		// Share a capped miter across both legs. Short legs need a tighter cap
		// so consecutive joins do not fold over each other.
		if (length < 0.001f) continue;
		const float tangent = std::abs(x * before.normal_y - y * before.normal_x) / length;
		const float cap = std::min(half_width * 1.5f,
			std::min(before.length, after.length) * 0.45f / std::max(tangent, 0.001f));
		const float scale = std::min(half_width * 2.0f / length, cap) / length;
		points[i].offset_x = x * scale;
		points[i].offset_y = y * scale;
	}
}

C4BltVertex LineVertex(const LinePoint &a, const LinePoint &b, float distance, float width_scale, float u, float v, uint32_t color)
{
	const float t = (distance - a.distance) / (b.distance - a.distance);
	const float side = (1.0f - 2.0f * v) * width_scale;
	C4BltVertex vertex{};
	vertex.ftx = a.x + t * (b.x - a.x) + side * (a.offset_x + t * (b.offset_x - a.offset_x));
	vertex.fty = a.y + t * (b.y - a.y) + side * (a.offset_y + t * (b.offset_y - a.offset_y));
	vertex.tx = u;
	vertex.ty = v;
	DwTo4UB(color, vertex.color);
	return vertex;
}

struct LineBatch
{
	C4Surface *surface;
	std::vector<C4BltVertex> vertices;
};

struct TexturedLineSection
{
	float start, end;
	double texture_origin;
	C4Surface *surface;
	uint32_t color;
};

void DrawTexturedLine(C4Object &line, C4TargetFacet &cgo, C4Surface &base, uint32_t base_color)
{
	const auto &shape = line.Shape;
	const bool reverse = line.GetPropertyBool(P_LineReverse);
	C4Value width_value;
	line.GetProperty(P_LineWidth, &width_value);
	const auto *widths = width_value.getArray();
	const float width = std::clamp(widths ? widths->GetItem(1).getInt() : width_value.getInt(), 1, 64);
	const float base_width = widths ? std::clamp<float>(widths->GetItem(0).getInt(), 1, width) : width;
	const float base_scale = base_width / width;
	const float origin_x = cgo.X - cgo.TargetX, origin_y = cgo.Y - cgo.TargetY;
	std::vector<LinePoint> points;
	std::vector<LineSegment> segments;
	points.reserve(shape.VtxNum);
	segments.reserve(shape.VtxNum - 1);
	for (int i = 0; i < shape.VtxNum; ++i)
	{
		const int v = reverse ? shape.VtxNum - 1 - i : i;
		LinePoint point{origin_x + shape.VtxX(v), origin_y + shape.VtxY(v)};
		if (!points.empty())
		{
			const int previous = v + (reverse ? 1 : -1);
			const float dx = shape.VtxX(v) - shape.VtxX(previous);
			const float dy = shape.VtxY(v) - shape.VtxY(previous);
			if (dx == 0 && dy == 0) continue;
			const float length = std::hypot(dx, dy);
			segments.push_back({-dy / length, dx / length, length});
			point.distance = points.back().distance +
				Distance(shape.VtxX(previous), shape.VtxY(previous), shape.VtxX(v), shape.VtxY(v));
		}
		points.push_back(point);
	}
	if (segments.empty()) return;
	SetLineJoins(points, segments, width / 2.0f);

	std::vector<LineBatch> batches;
	size_t seg = 0;
	float cursor = 0;
	const float total = points.back().distance;
	const auto draw_until = [&](float end, double texture_origin, C4Surface &surface, uint32_t color,
	                            float texture_width, float start_scale, float end_scale)
	{
		if (cursor >= end) return;
		auto batch = std::find_if(batches.begin(), batches.end(), [&](const LineBatch &b) { return b.surface == &surface; });
		if (batch == batches.end())
			batch = batches.insert(batches.end(), LineBatch{&surface, {}});
		auto &vertices = batch->vertices;
		const float repeat = std::max(1.0f, texture_width * surface.Wdt / surface.Hgt);
		const float start = cursor;
		const float scale_per_pixel = (end_scale - start_scale) / (end - start);
		const double offset = std::fmod(cursor - texture_origin, repeat);
		float tile = cursor - (offset < 0 ? offset + repeat : offset);
		while (cursor < end)
		{
			const auto &a = points[seg], &b = points[seg + 1];
			const float next = std::min({b.distance, tile + repeat, end});
			const float u0 = (cursor - tile) / repeat;
			const float u1 = (next - tile) / repeat;
			const float scale0 = start_scale + (cursor - start) * scale_per_pixel;
			const float scale1 = next == end ? end_scale : start_scale + (next - start) * scale_per_pixel;
			const auto tl = LineVertex(a, b, cursor, scale0, u0, 0, color);
			const auto tr = LineVertex(a, b, next, scale1, u1, 0, color);
			const auto br = LineVertex(a, b, next, scale1, u1, 1, color);
			const auto bl = LineVertex(a, b, cursor, scale0, u0, 1, color);
			vertices.insert(vertices.end(), {tl, tr, br, bl, tl, br});
			cursor = next;
			if (cursor >= b.distance) ++seg;
			if (cursor >= tile + repeat) tile += repeat;
		}
	};

	C4Value sections_value;
	line.GetProperty(P_LineSections, &sections_value);
	const double offset = line.GetPropertyInt(P_LineSectionOffset);
	std::vector<TexturedLineSection> filled;
	if (const auto *sections = sections_value.getArray())
		for (int i = 0; i < sections->GetSize(); ++i)
		{
			const auto *section = sections->GetItem(i).getArray();
			if (!section || section->GetSize() < 3) continue;
			const float requested_start = offset + section->GetItem(0).getInt();
			const float start = std::max(requested_start, filled.empty() ? 0.0f : filled.back().end);
			if (start >= total) break;
			const float end = std::min<float>(offset + section->GetItem(1).getInt(), total);
			const auto *name = section->GetItem(2).getStr();
			if (!name || end <= start) continue;
			auto *graphics = line.Def->Graphics.Get(name->GetCStr());
			auto *surface = graphics ? graphics->GetBitmap() : nullptr;
			if (!surface || !surface->texture) continue;
			const auto &modulation = section->GetItem(3);
			const uint32_t color = modulation.GetType() == C4V_Nil ? 0xffffffff : modulation.getInt();
			const auto &phase = section->GetItem(4);
			const double texture_origin = phase.GetType() == C4V_Nil ? static_cast<double>(requested_start) : offset + phase.getInt();
			filled.push_back({start, end, texture_origin, surface, color});
		}
	const auto draw_empty_until = [&](float end)
	{
		draw_until(end, 0, base, base_color, base_width, base_scale, base_scale);
	};
	for (size_t i = 0; i < filled.size(); ++i)
	{
		const auto &section = filled[i];
		const bool taper_in = base_width < width && section.start > cursor;
		const bool taper_out = base_width < width &&
			section.end < (i + 1 < filled.size() ? filled[i + 1].start : total);
		const float taper = std::min(width / 2.0f, (section.end - section.start) / (taper_in && taper_out ? 2 : 1));
		const auto draw_filled_until = [&](float end, float from, float to)
		{
			draw_until(end, section.texture_origin, *section.surface, section.color, width, from, to);
		};
		draw_empty_until(section.start);
		if (taper_in) draw_filled_until(section.start + taper, base_scale, 1.0f);
		draw_filled_until(section.end - (taper_out ? taper : 0), 1.0f, 1.0f);
		if (taper_out) draw_filled_until(section.end, 1.0f, base_scale);
	}
	draw_empty_until(total);
	auto *draw = C4Application::Instance().pDraw;
	for (const auto &batch : batches)
		draw->PerformMultiTris(cgo.Surface, batch.vertices.data(), batch.vertices.size(), nullptr,
			batch.surface->texture.get(), nullptr, nullptr, 0, nullptr);
}
}
#endif

void C4Object::DrawLine(C4TargetFacet &cgo, int32_t at_player)
{
	// Nothing to draw if the object has less than two vertices
	if (Shape.VtxNum < 2)
		return;
#ifndef USE_CONSOLE
	// Audibility
	SetAudibilityAt(cgo, Shape.VtxX(0), Shape.VtxY(0), at_player);
	SetAudibilityAt(cgo, Shape.VtxX(Shape.VtxNum - 1), Shape.VtxY(Shape.VtxNum - 1), at_player);
	// additive mode?
	PrepareDrawing();
	// Draw line segments
	C4Value colorsV; GetProperty(P_LineColors, &colorsV);
	C4ValueArray *colors = colorsV.getArray();
	// TODO: Edge color (color1) is currently ignored.
	int32_t color0 = 0xFFFF00FF;// , color1 = 0xFFFF00FF; // use bright colors so author notices
	if (colors)
	{
		color0 = colors->GetItem(0).getInt();
	}

	if (const auto *texture = GetPropertyStr(P_LineTexture))
		if (auto *graphics = Def->Graphics.Get(texture->GetCStr()))
			if (auto *surface = graphics->GetBitmap(); surface && surface->texture)
			{
				DrawTexturedLine(*this, cgo, *surface, colors ? color0 : 0xffffffff);
				FinishedDrawing();
				return;
			}

	std::vector<C4BltVertex> vertices;
	vertices.resize( (Shape.VtxNum - 1) * 2);
	for (int32_t vtx=0; vtx+1<Shape.VtxNum; vtx++)
	{
		DwTo4UB(color0, vertices[2*vtx].color);
		DwTo4UB(color0, vertices[2*vtx+1].color);

		vertices[2*vtx].ftx = Shape.VtxX(vtx) + cgo.X - cgo.TargetX;
		vertices[2*vtx].fty = Shape.VtxY(vtx) + cgo.Y - cgo.TargetY;
		vertices[2*vtx+1].ftx = Shape.VtxX(vtx+1) + cgo.X - cgo.TargetX;
		vertices[2*vtx+1].fty = Shape.VtxY(vtx+1) + cgo.Y - cgo.TargetY;
	}

	C4Application::Instance().pDraw->PerformMultiLines(cgo.Surface, &vertices[0], vertices.size(), 1.0f, nullptr);

	// reset blit mode
	FinishedDrawing();
#endif
}

void C4Object::DrawPicture(C4Facet &cgo, bool fSelected, C4DrawTransform* transform)
{
	// Draw def picture with object color
	Def->Draw(cgo,fSelected,Color,this,0,0,transform);
}

void C4Object::Picture2Facet(C4FacetSurface &cgo)
{
	// set picture rect to facet
	C4Rect fctPicRect = PictureRect;
	if (!fctPicRect.Wdt) fctPicRect = Def->PictureRect;
	C4Facet fctPicture;
	fctPicture.Set(GetGraphics()->GetBitmap(Color),fctPicRect.x,fctPicRect.y,fctPicRect.Wdt,fctPicRect.Hgt);

	// use direct facet w/o own data if possible
	if (ColorMod == 0xffffffff && BlitMode == C4GFXBLIT_NORMAL && !pGfxOverlay)
	{
		cgo.Set(fctPicture);
		return;
	}

	// otherwise, draw to picture facet
	if (!cgo.Create(cgo.Wdt, cgo.Hgt)) return;

	// specific object color?
	PrepareDrawing();

	// draw picture itself
	fctPicture.Draw(cgo,true);

	// draw overlays
	if (pGfxOverlay)
		for (C4GraphicsOverlay *pGfxOvrl = pGfxOverlay; pGfxOvrl; pGfxOvrl = pGfxOvrl->GetNext())
			if (pGfxOvrl->IsPicture())
				pGfxOvrl->DrawPicture(cgo, this, nullptr);

	// done; reset drawing states
	FinishedDrawing();
}

void C4Object::DrawSelectMark(C4TargetFacet &cgo) const
{
	// Status
	if (!Status) return;
	// No select marks in film playback
	if (C4Game::Active().C4S.Head.Film && C4Game::Active().C4S.Head.Replay) return;
	// target pos (parallax)
	float offX, offY, newzoom;
	GetDrawPosition(cgo, offX, offY, newzoom);
	// Output boundary
	if (!Inside<float>(offX, cgo.X, cgo.X + cgo.Wdt)
	    || !Inside<float>(offY, cgo.Y, cgo.Y + cgo.Hgt)) return;
	// Draw select marks
	float cox = offX + Shape.GetX() - cgo.X + cgo.X - 2;
	float coy = offY + Shape.GetY() - cgo.Y + cgo.Y - 2;
	C4Application::Instance().GraphicsResource.fctSelectMark.Draw(cgo.Surface,cox,coy,0);
	C4Application::Instance().GraphicsResource.fctSelectMark.Draw(cgo.Surface,cox+Shape.Wdt,coy,1);
	C4Application::Instance().GraphicsResource.fctSelectMark.Draw(cgo.Surface,cox,coy+Shape.Hgt,2);
	C4Application::Instance().GraphicsResource.fctSelectMark.Draw(cgo.Surface,cox+Shape.Wdt,coy+Shape.Hgt,3);
}

void C4Object::PrepareDrawing() const
{
	// color modulation
	if (ColorMod != 0xffffffff || (BlitMode & (C4GFXBLIT_MOD2 | C4GFXBLIT_CLRSFC_MOD2))) C4Application::Instance().pDraw->ActivateBlitModulation(ColorMod);
	// other blit modes
	C4Application::Instance().pDraw->SetBlitMode(BlitMode);
}

void C4Object::FinishedDrawing() const
{
	// color modulation
	C4Application::Instance().pDraw->DeactivateBlitModulation();
	// extra blitting flags
	C4Application::Instance().pDraw->ResetBlitMode();
}

void C4Object::GetParallaxity(int32_t *parX, int32_t *parY) const
{
	assert(parX); assert(parY);
	*parX = 100; *parY = 100;
	if (Category & C4D_Foreground)
	{
		*parX = 0; *parY = 0;
		return;
	}
	if (!(Category & C4D_Parallax)) return;
	C4Value parV; GetProperty(P_Parallaxity, &parV);
	C4ValueArray *par = parV.getArray();
	if (!par) return;
	*parX = par->GetItem(0).getInt();
	*parY = par->GetItem(1).getInt();
}

bool C4Object::GetDragImage(C4Object **drag_object, C4Def **drag_def) const
{
	// drag is possible if MouseDragImage is assigned
	C4Value parV; GetProperty(P_MouseDragImage, &parV);
	if (!parV) return false;
	// determine drag object/id
	C4Object *obj = parV.getObj();
	C4Def * def = nullptr;
	if (!obj) def = parV.getDef();
	if (drag_object) *drag_object = obj;
	if (drag_def) *drag_def = def;
	// drag possible, even w./o image
	return true;
}

void C4Object::GetViewPos(float & riX, float & riY, float tx, float ty, const C4Facet & fctViewport) const       // get position this object is seen at (for given scroll)
{
	if (Category & C4D_Parallax) GetViewPosPar(riX, riY, tx, ty, fctViewport); else { riX = float(GetX()); riY = float(GetY()); }
}

float C4Object::GetRenderX() const
{
	const float curr = fixtof(fix_x);
	if (!interp.valid) return curr;
	const float alpha = C4Application::Instance().GraphicsSystem.GetRenderAlpha();
	if (alpha >= 1.0f) return curr;
	return interp.prev_x + C4Landscape::Active().XAxis.DeltaF(interp.prev_x, curr) * alpha;
}

float C4Object::GetRenderY() const
{
	const float curr = fixtof(fix_y);
	if (!interp.valid) return curr;
	const float alpha = C4Application::Instance().GraphicsSystem.GetRenderAlpha();
	if (alpha >= 1.0f) return curr;
	return interp.prev_y + C4Landscape::Active().YAxis.DeltaF(interp.prev_y, curr) * alpha;
}

float C4Object::GetRenderR() const
{
	const float curr = fixtof(fix_r);
	if (!interp.valid) return curr;
	const float alpha = C4Application::Instance().GraphicsSystem.GetRenderAlpha();
	if (alpha >= 1.0f) return curr;
	float delta = std::fmod(curr - interp.prev_r + 180.0f, 360.0f);
	if (delta < 0.0f) delta += 360.0f;
	delta -= 180.0f;
	return interp.prev_r + delta * alpha;
}

bool C4Object::GetDrawPosition(const C4TargetFacet & cgo,
	float & resultx, float & resulty, float & resultzoom) const
{
	return GetDrawPosition(cgo, GetRenderX(), GetRenderY(), cgo.Zoom, resultx, resulty, resultzoom);
}

bool C4Object::GetDrawPosition(const C4TargetFacet & cgo, float objx, float objy, float zoom, float & resultx, float & resulty, float & resultzoom) const
{
	// for HUD
	if(Category & C4D_Foreground)
	{
		resultzoom = zoom;

		if(fix_x < 0)
			resultx = cgo.X + objx + cgo.Wdt;
		else
			resultx = cgo.X + objx;

		if(fix_y < 0)
			resulty = cgo.Y + objy + cgo.Hgt;
		else
			resulty = cgo.Y + objy;

		return true;
	}

	// zoom with parallaxity
	int iParX, iParY;
	GetParallaxity(&iParX, &iParY);
	float targetx = cgo.TargetX; float targety = cgo.TargetY;
	float parx = iParX / 100.0f; float pary = iParY / 100.0f;
	float par = parx; // and pary?

	// Step 1: project to landscape coordinates
	resultzoom = 1.0 / (1.0 - (par - par/zoom));
	// it would be par / (1.0 - (par - par/zoom)) if objects would get smaller farther away
	if (resultzoom <= 0 || resultzoom > 100) // FIXME: optimize treshhold
		return false;

	float rx = ((1 - parx) * cgo.ParRefX) * resultzoom + objx / (parx + zoom - parx * zoom);
	float ry = ((1 - pary) * cgo.ParRefY) * resultzoom + objy / (pary + zoom - pary * zoom);

	// Step 2: convert to screen coordinates
	if(parx == 0 && fix_x < 0)
		resultx = cgo.X + (objx + cgo.Wdt) * zoom / resultzoom;
	else
		resultx = cgo.X + (rx - targetx) * zoom / resultzoom;

	if(pary == 0 && fix_y < 0)
		resulty = cgo.Y + (objy + cgo.Hgt) * zoom / resultzoom;
	else
		resulty = cgo.Y + (ry - targety) * zoom / resultzoom;

	return true;
}

void C4Object::GetViewPosPar(float &riX, float &riY, float tx, float ty, const C4Facet &fctViewport) const
{
	int iParX, iParY;
	GetParallaxity(&iParX, &iParY);
	// get drawing pos, then subtract original target pos to get drawing pos on landscape
	if (!iParX && GetX()<0)
		// HUD element at right viewport pos
		riX=fixtof(fix_x)+tx+fctViewport.Wdt;
	else
		// regular parallaxity
		riX=fixtof(fix_x)-(tx*(iParX-100)/100);
	if (!iParY && GetY()<0)
		// HUD element at bottom viewport pos
		riY=fixtof(fix_y)+ty+fctViewport.Hgt;
	else
		// regular parallaxity
		riY=fixtof(fix_y)-(ty*(iParY-100)/100);
}

bool C4Object::SetGraphics(const char *szGraphicsName, C4Def *pSourceDef)
{
	// safety
	if (!Status) return false;
	// default def
	if (!pSourceDef) pSourceDef = Def;
	// get graphics
	C4DefGraphics *pGrp = pSourceDef->Graphics.Get(szGraphicsName);
	if (!pGrp) return false;
	// set new graphics
	pGraphics = pGrp;
	// update Color, etc.
	UpdateGraphics(true);
	// success
	return true;
}

bool C4Object::SetGraphics(C4DefGraphics *pNewGfx, bool fTemp)
{
	// safety
	if (!pNewGfx) return false;
	// set it and update related stuff
	pGraphics = pNewGfx;
	UpdateGraphics(true, fTemp);
	return true;
}

C4GraphicsOverlay *C4Object::GetGraphicsOverlay(int32_t iForID) const
{
	// search in list until ID is found or passed
	C4GraphicsOverlay *pOverlay = pGfxOverlay;
	while (pOverlay && pOverlay->GetID() < iForID) pOverlay = pOverlay->GetNext();
	// exact match found?
	if (pOverlay && pOverlay->GetID() == iForID) return pOverlay;
	// none found
	return nullptr;
}

C4GraphicsOverlay *C4Object::GetGraphicsOverlay(int32_t iForID, bool fCreate)
{
	// search in list until ID is found or passed
	C4GraphicsOverlay *pOverlay = pGfxOverlay, *pPrevOverlay = nullptr;
	while (pOverlay && pOverlay->GetID() < iForID) { pPrevOverlay = pOverlay; pOverlay = pOverlay->GetNext(); }
	// exact match found?
	if (pOverlay && pOverlay->GetID() == iForID) return pOverlay;
	// ID has been passed: Create new if desired
	if (!fCreate) return nullptr;
	C4GraphicsOverlay *pNewOverlay = new C4GraphicsOverlay();
	pNewOverlay->SetID(iForID);
	pNewOverlay->SetNext(pOverlay);
	if (pPrevOverlay) pPrevOverlay->SetNext(pNewOverlay); else pGfxOverlay = pNewOverlay;
	// return newly created overlay
	return pNewOverlay;
}

bool C4Object::RemoveGraphicsOverlay(int32_t iOverlayID)
{
	// search in list until ID is found or passed
	C4GraphicsOverlay *pOverlay = pGfxOverlay, *pPrevOverlay = nullptr;
	while (pOverlay && pOverlay->GetID() < iOverlayID) { pPrevOverlay = pOverlay; pOverlay = pOverlay->GetNext(); }
	// exact match found?
	if (pOverlay && pOverlay->GetID() == iOverlayID)
	{
		// remove it
		if (pPrevOverlay) pPrevOverlay->SetNext(pOverlay->GetNext()); else pGfxOverlay = pOverlay->GetNext();
		pOverlay->SetNext(nullptr); // prevents deletion of following overlays
		delete pOverlay;
		// removed
		return true;
	}
	// no match found
	return false;
}

void C4Object::RemoveGraphicsOverlaysFor(const C4DefGraphics *pGfx)
{
	if (!pGfx) return;
	for (;;)
	{
		C4GraphicsOverlay *pOverlay;
		for (pOverlay = pGfxOverlay; pOverlay; pOverlay = pOverlay->GetNext())
			if (pOverlay->GetGfx() == pGfx)
			{
				RemoveGraphicsOverlay(pOverlay->GetID());
				break;
			}
		if (!pOverlay) break;
	}
}

void C4Object::OnGraphicsDestroyed(const C4DefGraphics *pDestroyedGfx, bool fAllowDefaultFallback)
{
	if (!pDestroyedGfx) return;
	if (pGraphics == pDestroyedGfx)
	{
		if (pMeshInstance)
		{
			// Mesh has already been unloaded; remove the object and clear both fields together.
			AssignRemoval();
			pMeshInstance.reset();
			pGraphics = nullptr;
		}
		else if (!fAllowDefaultFallback || !SetGraphics())
		{
			AssignRemoval();
			pGraphics = nullptr;
		}
	}
	RemoveGraphicsOverlaysFor(pDestroyedGfx);
}

bool C4Object::HasGraphicsOverlayRecursion(const C4Object *pCheckObj) const
{
	C4Object *pGfxOvrlObj;
	if (pGfxOverlay)
		for (C4GraphicsOverlay *pGfxOvrl = pGfxOverlay; pGfxOvrl; pGfxOvrl = pGfxOvrl->GetNext())
			if ((pGfxOvrlObj = pGfxOvrl->GetOverlayObject()))
			{
				if (pGfxOvrlObj == pCheckObj) return true;
				if (pGfxOvrlObj->HasGraphicsOverlayRecursion(pCheckObj)) return true;
			}
	return false;
}

bool C4Object::CanConcatPictureWith(C4Object *pOtherObject) const
{
	// check current definition ID
	if (id != pOtherObject->id) return false;
	// def overwrite of stack conditions
	int32_t allow_picture_stack = Def->AllowPictureStack;
	if (!(allow_picture_stack & APS_Color))
	{
		// check color if ColorByOwner (flags)
		if (Color != pOtherObject->Color && Def->ColorByOwner) return false;
		// check modulation
		if (ColorMod != pOtherObject->ColorMod) return false;
		if (BlitMode != pOtherObject->BlitMode) return false;
	}
	if (!(allow_picture_stack & APS_Graphics))
	{
		// check graphics
		if (pGraphics != pOtherObject->pGraphics) return false;
		// check any own picture rect
		if (PictureRect != pOtherObject->PictureRect) return false;
	}
	if (!(allow_picture_stack & APS_Name))
	{
		// check name, so zagabar's sandwiches don't stack
		if (GetName() != pOtherObject->GetName()) return false;
	}
	if (!(allow_picture_stack & APS_Overlay))
	{
		// check overlay graphics
		for (C4GraphicsOverlay *pOwnOverlay = pGfxOverlay; pOwnOverlay; pOwnOverlay = pOwnOverlay->GetNext())
			if (pOwnOverlay->IsPicture())
			{
				C4GraphicsOverlay *pOtherOverlay = pOtherObject->GetGraphicsOverlay(pOwnOverlay->GetID(), false);
				if (!pOtherOverlay || !(*pOtherOverlay == *pOwnOverlay)) return false;
			}
		for (C4GraphicsOverlay *pOtherOverlay = pOtherObject->pGfxOverlay; pOtherOverlay; pOtherOverlay = pOtherOverlay->GetNext())
			if (pOtherOverlay->IsPicture())
				if (!GetGraphicsOverlay(pOtherOverlay->GetID())) return false;
	}
	// concat OK
	return true;
}
