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

/* Solid areas of objects, put into the landscape */

#include "C4Include.h"
#include "game/C4Game.h"
#include "landscape/C4SolidMask.h"

#include "graphics/CSurface8.h"
#include "graphics/StdPNG.h"
#include "landscape/C4Landscape.h"
#include "landscape/C4Material.h"
#include "object/C4Def.h"
#include "object/C4GameObjects.h"
#include "object/C4Object.h"


// Mask buffers use local, contiguous coordinates even across world seams.
template<typename Fn>
static void ForMaskOverlap(C4Rect mask, C4Rect area, Fn fn)
{
	const auto &land = C4Landscape::Active();
	if (land.XAxis.period) area.Wdt = std::min(area.Wdt, land.XAxis.period);
	if (land.YAxis.period) area.Hgt = std::min(area.Hgt, land.YAxis.period);
	land.ForEachImage(mask.x, mask.y, mask.Wdt, mask.Hgt, area.x, area.y,
	                  area.x + area.Wdt, area.y + area.Hgt, [&](int dx, int dy)
	{
		C4Rect clip(area.x + dx, area.y + dy, area.Wdt, area.Hgt);
		if (clip.Overlap(mask)) fn(clip);
	});
}

void C4SolidMask::Put(bool fCauseInstability, C4TargetRect *pClipRect, bool fRestoreAttachment)
{
	// If not put, put mask to background,
	// storing background pixels in cSolidMask.

	// No mask
	if (!pForObject || !pForObject->Def || !pForObject->Def->pSolidMask || !pSolidMaskMatBuff) { iAttachingObjectsCount = 0; return; }
	// Contained
	if (pForObject->Contained) { iAttachingObjectsCount = 0; return; }
	// Mask is put
	if (fCauseInstability) CheckConsistency();

	bool RegularPut;
	if (!pClipRect)
	{
		// Regular Put: Update MaskPutRect and MaskPutRotation
		MaskPutRotation = pForObject->GetR();
		MaskPutX = pForObject->GetX();
		MaskPutY = pForObject->GetY();
		MaskPutMaterial = MaskMaterial;
		Overlapping = false;
		pClipRect = &MaskPutRect;
		RegularPut = true;
	}
	else
	{
		// Reput by C4SolidMask::Remove
		// Don't change MaskPutRotation or MaskPutRect
		// Intersect ClipRect with the MaskPutRect
		if (!pClipRect->ClipBy(MaskPutRect)) return;
		RegularPut = false;
	}
	// Get mask surface
	CSurface8 *pSolidMask = pForObject->Def->pSolidMask.get();
	// Keep the mask contiguous across seams. A pixel can have only one
	// backup in this mask, so never cover more than a period on either axis.
	auto setBounds = [&](int x, int y, int w, int h)
	{
		const auto &land = C4Landscape::Active();
		MaskPutRect.x = land.XAxis.period ? x : std::max(0, x);
		MaskPutRect.y = land.YAxis.period ? y : std::max(0, y);
		MaskPutRect.tx = MaskPutRect.x - x;
		MaskPutRect.ty = MaskPutRect.y - y;
		MaskPutRect.Wdt = land.XAxis.period ? std::min(w, land.GetWidth()) : std::min(x + w, land.GetWidth()) - MaskPutRect.x;
		MaskPutRect.Hgt = land.YAxis.period ? std::min(h, land.GetHeight()) : std::min(y + h, land.GetHeight()) - MaskPutRect.y;
	};
	// Store the background pixel below a mask pixel
	auto storeBackground = [&](uint8_t &stored, uint8_t background)
	{
		// If MCVehic, also store in initial put, but won't be used in restore
		// do not overwrite current value in re-put issued by SolidMask-remover
		if (IsSomeVehicle(background))
		{
			if (!RegularPut) return;
			Overlapping = true;
		}
		// below another mask, and that one is gone or replaced
		if (RegularPut && IsSomeVehicle(stored) && background != MaskMaterial) Disturbed = true;
		stored = background;
	};
	// Put mask pixels
	int xcnt,ycnt,iTx,iTy;
	uint8_t byPixel;
	// not rotated?
	if (!MaskPutRotation)
	{
		// calc put rect
		if (RegularPut)
		{
			int ox, oy;
			ox = pForObject->GetX() + pForObject->Def->Shape.x + pForObject->SolidMask.tx;
			oy = pForObject->GetY() + pForObject->Def->Shape.y + pForObject->SolidMask.ty;
			setBounds(ox, oy, pForObject->SolidMask.Wdt, pForObject->SolidMask.Hgt);
		}
		// fill rect with mask
		for (ycnt=0; ycnt<pClipRect->Hgt; ++ycnt)
		{
			uint8_t *pPix=pSolidMask->Bits.get() + (ycnt+pClipRect->ty+pForObject->SolidMask.y)*pSolidMask->Pitch + pClipRect->tx + pForObject->SolidMask.x;
			for (xcnt=0; xcnt<pClipRect->Wdt; ++xcnt,++pPix)
			{
				if (*pPix)
				{
					// solid mask present here
					// calc position in landscape
					iTx=pClipRect->x+xcnt; iTy=pClipRect->y+ycnt;
					// is background mat to be stored? always do this in the given rect
					if (!MaskPut)
					{
						// get background pixel
						byPixel=C4Game::Active().Landscape.GetPix(iTx,iTy);
						storeBackground(pSolidMaskMatBuff[(ycnt+pClipRect->ty)*MatBuffPitch+xcnt+pClipRect->tx], byPixel);
					}
					// and set mask
					C4Game::Active().Landscape.SetPix2(iTx,iTy,MaskMaterial,C4Game::Active().Landscape.Transparent);
				}
				else
					// no SolidMask: mark buffer as unused here
					if (!MaskPut)
						pSolidMaskMatBuff[(ycnt+pClipRect->ty)*MatBuffPitch+xcnt+pClipRect->tx]=MCVehic;
			}
		}
	}
	else
	{
		// calc matrix for given rotation
		C4Real Ma1 = Cos(itofix(-MaskPutRotation)), Ma2 = -Sin(itofix(-MaskPutRotation)),
		            Mb1 = Sin(itofix(-MaskPutRotation)), Mb2 = Cos(itofix(-MaskPutRotation));
		// get upper-left corner of landscape copy rect
		int centerx = pForObject->Def->Shape.x + pForObject->SolidMask.tx + pForObject->SolidMask.Wdt / 2;
		int centery = pForObject->Def->Shape.y + pForObject->SolidMask.ty + pForObject->SolidMask.Hgt / 2;
		int xstart = pForObject->GetX() + fixtoi(Ma1 * itofix(centerx) - Ma2 * itofix(centery)) - MatBuffPitch / 2;
		int ystart = pForObject->GetY() + fixtoi(-Mb1 * itofix(centerx) + Mb2 * itofix(centery)) - MatBuffPitch / 2;
		// store put rect
		if (RegularPut)
		{
			setBounds(xstart, ystart, MatBuffPitch, MatBuffPitch);
		}
		// go through clipping rect
		const C4Real y0 = itofix(pClipRect->ty - MatBuffPitch/2);
		const C4Real x0 = itofix(pClipRect->tx - MatBuffPitch/2);
		iTy=pClipRect->y;
		int32_t w = pForObject->SolidMask.Wdt;
		int32_t h = pForObject->SolidMask.Hgt;
		int32_t mx0 = pForObject->SolidMask.x;
		int32_t my0 = pForObject->SolidMask.y;
		C4Real ya = y0 * Ma2;
		C4Real yb = y0 * Mb2;
		for (ycnt = 0; ycnt < pClipRect->Hgt; ycnt++)
		{
			iTx=pClipRect->x;
			int i = (ycnt + pClipRect->ty) * MatBuffPitch + pClipRect->tx;
			C4Real xa = x0 * Ma1;
			C4Real xb = x0 * Mb1;
			for (xcnt = 0; xcnt < pClipRect->Wdt; xcnt++)
			{
				// calc position in solidmask buffer
				int32_t iMx = fixtoi(xa + ya) + w / 2;
				int32_t iMy = fixtoi(xb + yb) + h / 2;
				// in bounds? and solidmask?
				if (iMx >= 0 && iMy >= 0 && iMx < w && iMy < h && pSolidMask->_GetPix(iMx+mx0, iMy+my0))
				{
					// is background mat to be stored?
					if (!MaskPut)
					{
						// get background pixel
						byPixel=C4Game::Active().Landscape.GetPix(iTx,iTy);
						storeBackground(pSolidMaskMatBuff[i + xcnt], byPixel);
					}
					// set mask pix
					C4Game::Active().Landscape.SetPix2(iTx, iTy, MaskMaterial, C4Game::Active().Landscape.Transparent);
				}
				else if (!MaskPut)
					// mark pix as unused in buf
					pSolidMaskMatBuff[i+xcnt] = MCVehic;
				xa += Ma1; xb += Mb1;
				++iTx;
			}
			ya += Ma2; yb += Mb2;
			++iTy;
		}
	}
	// Store mask put status
	MaskPut=true;
	// masks that share pixels take turns in owning the background, so none of them can rest
	if (RegularPut && Overlapping)
		for (C4SolidMask *pSolid = C4SolidMask::Last; pSolid; pSolid = pSolid->Prev)
			if (pSolid->MaskPut) ForMaskOverlap(pSolid->MaskPutRect, MaskPutRect, [&](const C4Rect &) { pSolid->Settled = false; });
	// restore attached object positions if moved
	if (fRestoreAttachment && iAttachingObjectsCount)
	{
		C4Real dx = pForObject->GetFixedX() - MaskRemovalX;
		const auto &land = C4Landscape::Active();
		if (land.XAxis.period) dx += itofix(land.XAxis.Delta(0, fixtoi(dx)) - fixtoi(dx));
		int32_t dy = land.YAxis.Delta(MaskRemovalY, pForObject->GetY());
		if (dx != Fix0 || dy != 0)
			for (int i = 0; i < iAttachingObjectsCount; ++i)
			{
				C4Object *pObj = ppAttachingObjects[i];
				if (pObj->IsMoveableBySolidMask(pForObject->GetSolidMaskPlane()))
					if (!pObj->Shape.ContactCheck(fixtoi(pObj->GetFixedX()+dx), fixtoi(pObj->GetFixedY()+dy)))
						if (pObj->iLastAttachMovementFrame != C4Game::Active().FrameCounter)
						{
							pObj->iLastAttachMovementFrame = C4Game::Active().FrameCounter;
							pObj->MovePosition(dx, itofix(dy));
						}
			}
		iAttachingObjectsCount = 0;
	}

	if (fCauseInstability) CheckConsistency();
}

int32_t C4SolidMask::DensityProvider::GetDensity(int32_t x, int32_t y) const
{
	// outside SolidMask: free
	x = C4Landscape::Active().XAxis.Nearest(rSolidMaskData.MaskPutRect.x + rSolidMaskData.MaskPutRect.Wdt / 2, x) - rSolidMaskData.MaskPutRect.x;
	y = C4Landscape::Active().YAxis.Nearest(rSolidMaskData.MaskPutRect.y + rSolidMaskData.MaskPutRect.Hgt / 2, y) - rSolidMaskData.MaskPutRect.y;
	if (!Inside<int32_t>(x, 0, rSolidMaskData.MaskPutRect.Wdt-1)
	    || !Inside<int32_t>(y, 0, rSolidMaskData.MaskPutRect.Hgt-1))
		return 0;
	// check put mask. Easy for unrotated
	uint8_t pix;
	if (!rSolidMaskData.MaskPutRotation)
	{
		CSurface8 *pSolidMask = rSolidMaskData.pForObject->Def->pSolidMask.get();
		if (!pSolidMask) return 0; // can't really happen
		pix=pSolidMask->_GetPix(x+rSolidMaskData.pForObject->SolidMask.x+rSolidMaskData.MaskPutRect.tx,
		                        y+rSolidMaskData.pForObject->SolidMask.y+rSolidMaskData.MaskPutRect.ty);
		if (pix == 0xff)
			return C4M_Vehicle;
		else
			return 0;
	}
	else
	{
		// Using put-buffer for rotated masks
		// for SolidMask-pixels not put because there was another SolidMask already, this will not return solid
		pix=*(rSolidMaskData.pSolidMaskMatBuff.get()+(y+rSolidMaskData.MaskPutRect.ty)*rSolidMaskData.MatBuffPitch+rSolidMaskData.MaskPutRect.tx+x);
		if (IsSomeVehicle(pix))
			return 0;
		else
			return C4M_Vehicle;
	}
}

void C4SolidMask::Remove(bool fBackupAttachment, bool fCauseInstability)
{
	// If put, restore background pixels from buffer

	// Not put
	if (!MaskPut || !pSolidMaskMatBuff) return;

	CheckConsistency();

	// reput background pixels
	for (int ycnt=0; ycnt<MaskPutRect.Hgt; ++ycnt)
	{
		uint8_t *pPix=pSolidMaskMatBuff.get()+(ycnt+MaskPutRect.ty)*MatBuffPitch+MaskPutRect.tx;
		for (int xcnt=0; xcnt<MaskPutRect.Wdt; ++xcnt,++pPix)
			// only if mask was used here
			if (*pPix != MCVehic)
			{
				// calc position in landscape
				int iTx=MaskPutRect.x+xcnt; int iTy=MaskPutRect.y+ycnt;
				C4Landscape::Active().Normalize(iTx, iTy);
				// restore pixel here
				// The pPix-check ensures that only pixels that hads been overwritten by this SolidMask are restored
				// Non-SolidMask-pixels should not happen here, because all relevant landscape change routines should
				// temp remove SolidMasks before
				assert(IsSomeVehicle(C4Game::Active().Landscape._GetPix(iTx,iTy)));
				if (C4Game::Active().Landscape._GetPix(iTx, iTy) != MaskPutMaterial) Disturbed = true;
				if (IsSomeVehicle(C4Game::Active().Landscape._GetPix(iTx, iTy)))
					C4Game::Active().Landscape._SetPix2(iTx, iTy, *pPix, C4Game::Active().Landscape.Transparent);
				// Instability
				if (fCauseInstability) C4Game::Active().Landscape.CheckInstabilityRange(iTx,iTy);
			}
	}
	// Mask not put flag
	MaskPut=false;
	// update surrounding masks in that range
	C4TargetRect ClipRect;
	for (C4SolidMask *pSolid = C4SolidMask::Last; pSolid; pSolid = pSolid->Prev)
		if (pSolid->MaskPut) ForMaskOverlap(pSolid->MaskPutRect, MaskPutRect, [&](const C4Rect &area)
			{
				// set clipping rect for all calls, since they may modify it
				ClipRect.Set(area.x, area.y, area.Wdt, area.Hgt, 0, 0);
				// doubled solidmask-pixels have just been removed in the clipped area!
				pSolid->MaskPut = false;
				// re-put the solidmask
				pSolid->Put(false, &ClipRect, false);
			});

	// backup attachment if desired: Backup old pos and all objects that attach to or lie on the SolidMask
	if (fBackupAttachment)
	{
		MaskRemovalX = pForObject->GetFixedX();
		MaskRemovalY = pForObject->GetY();
		iAttachingObjectsCount = 0;
		// Search in area slightly larger than SolidMask because objects might have vertices slightly outside their shape
		C4LArea SolidArea(&C4Game::Active().Objects.Sectors, MaskPutRect.x-1, MaskPutRect.y-4, MaskPutRect.Wdt+2, MaskPutRect.Hgt+2);
		C4LSector *pSct;
		for (C4ObjectList *pLst=SolidArea.FirstObjectShapes(&pSct); pLst; pLst=SolidArea.NextObjectShapes(pLst, &pSct))
			for (C4Object *pObj : *pLst)
				if (pObj && pObj != pForObject && pObj->IsMoveableBySolidMask(pForObject->GetSolidMaskPlane()) && !pObj->Shape.CheckContact(pObj->GetX(),pObj->GetY()))
				{
					// avoid duplicate that may be found due to sector overlaps
					bool has_dup = false;
					for (int32_t i_dup = 0; i_dup < iAttachingObjectsCount; ++i_dup)
						if (ppAttachingObjects[i_dup] == pObj)
						{
							has_dup = true;
							break;
						}
					if (has_dup) continue;
					// check for any contact to own SolidMask - attach-directions, bottom - "stuck" (CNAT_Center) is ignored, because that causes problems with things being stuck in basements :(
					int iVtx = 0;
					for (; iVtx < pObj->Shape.VtxNum; ++iVtx)
						if (pObj->Shape.GetVertexContact(iVtx, pObj->Action.t_attach | CNAT_Bottom, pObj->GetX(), pObj->GetY(), DensityProvider(*this)))
							break;
					if (iVtx == pObj->Shape.VtxNum) continue; // no contact
					// contact: Add object to list
					if (iAttachingObjectsCapacity == iAttachingObjectsCount)
					{
						iAttachingObjectsCapacity += 4;
						std::unique_ptr<C4Object *[]> ppNewAttachingObjects(new C4Object *[iAttachingObjectsCapacity]);
						if (iAttachingObjectsCount) memcpy(ppNewAttachingObjects.get(), ppAttachingObjects.get(), sizeof(C4Object *) * iAttachingObjectsCount);
						ppAttachingObjects = std::move(ppNewAttachingObjects);
					}
					ppAttachingObjects[iAttachingObjectsCount++] = pObj;
				}
	}

	CheckConsistency();
}

void C4SolidMask::Update(bool fRestoreAttachment)
{
	auto &land = C4Landscape::Active();
	const bool in_place = MaskPut && !iAttachingObjectsCount && MaskPutMaterial == MaskMaterial && MaskPutRotation == pForObject->GetR()
	                      && MaskPutX == pForObject->GetX() && MaskPutY == pForObject->GetY();
	// Taking out a mask that rests has side effects only through the instability checks around its pixels. If they found
	// nothing the last time and the landscape is still the same, they will find nothing again. They look at most three
	// pixels far (CheckInstabilityRange), and DrawChunks can draw one pixel outside of the area it marks as changed.
	const bool resting = in_place && Settled && !land.HasChangedSince(C4Rect(MaskPutRect.x - 4, MaskPutRect.y - 4, MaskPutRect.Wdt + 8, MaskPutRect.Hgt + 8), MaskPutSerial);
#ifdef NDEBUG
	if (resting) return;
#endif
	const uint32_t instability_count = land.GetInstabilityCount();
	Disturbed = false;
	// A mask that returns to its place leaves the landscape as it was. Do not wake up its neighbours.
	land.PauseChangeTracking = in_place;
	Remove(false);
	Put(true, nullptr, fRestoreAttachment);
	land.PauseChangeTracking = false;
	if (in_place && Disturbed) land.MarkChanged(MaskPutRect);
	Settled = in_place && !Disturbed && !Overlapping && instability_count == land.GetInstabilityCount();
	// Debug builds do the full update even if the mask rests, to find landscape changes that were not recorded.
	assert(!resting || Settled);
	MaskPutSerial = land.GetNextChangeSerial();
}

void C4SolidMask::Draw(C4TargetFacet &cgo)
{
	// only if put
	if (!MaskPut) return;
	// set topface facet
	C4Facet fct; fct.Set(pForObject->GetGraphics()->GetBitmap(), pForObject->SolidMask.x, pForObject->SolidMask.y, pForObject->SolidMask.Wdt, pForObject->SolidMask.Hgt);
	// draw it
	if (MaskPutRotation)
		fct.DrawXR(cgo.Surface, pForObject->GetX()+pForObject->Shape.x+cgo.X-cgo.TargetX+pForObject->SolidMask.tx, pForObject->GetY()+pForObject->Shape.y+cgo.Y-cgo.TargetY+pForObject->SolidMask.ty, fct.Wdt, fct.Hgt, 0, 0, MaskPutRotation);
	else
		fct.DrawX(cgo.Surface, pForObject->GetX()+pForObject->Shape.x+cgo.X-cgo.TargetX+pForObject->SolidMask.tx, pForObject->GetY()+pForObject->Shape.y+cgo.Y-cgo.TargetY+pForObject->SolidMask.ty, fct.Wdt, fct.Hgt, 0, 0);
}


void C4SolidMask::RemoveTemporary(C4Rect where)
{
	if (!MaskPut || !pSolidMaskMatBuff) return;
	ForMaskOverlap(MaskPutRect, where, [&](C4Rect clip)
	{
		clip.Intersect(MaskPutRect);
		// reput background pixels
		for (int y = clip.y; y < clip.y + clip.Hgt; ++y)
		{
			for (int x = clip.x; x < clip.x + clip.Wdt; ++x)
			{
				uint8_t *pPix = pSolidMaskMatBuff.get() + (y - MaskPutRect.y + MaskPutRect.ty) * MatBuffPitch + x - MaskPutRect.x + MaskPutRect.tx;
				// only if mask was used here
				if (!IsSomeVehicle(*pPix)) //
				{
					// restore
					assert(IsSomeVehicle(C4Game::Active().Landscape.GetPix(x,y)));
					C4Game::Active().Landscape._SetPix2Tmp(C4Landscape::Active().XAxis.Normalize(x), C4Landscape::Active().YAxis.Normalize(y), *pPix, C4Game::Active().Landscape.Transparent);
				}
			}
		}
	});
}

void C4SolidMask::PutTemporary(C4Rect where)
{
	if (!MaskPut || !pSolidMaskMatBuff) return;
	ForMaskOverlap(MaskPutRect, where, [&](C4Rect clip)
	{
		clip.Intersect(MaskPutRect);
		// reput vehicle pixels
		for (int y = clip.y; y < clip.y + clip.Hgt; ++y)
		{
			for (int x = clip.x; x < clip.x + clip.Wdt; ++x)
			{
				uint8_t *pPix = pSolidMaskMatBuff.get() + (y - MaskPutRect.y + MaskPutRect.ty) * MatBuffPitch + x - MaskPutRect.x + MaskPutRect.tx;
				// only if mask was used here
				if (!IsSomeVehicle(*pPix))
				{
					// put
					assert(C4Game::Active().Landscape.GetPix(x,y)==*pPix);
					C4Game::Active().Landscape._SetPix2Tmp(C4Landscape::Active().XAxis.Normalize(x), C4Landscape::Active().YAxis.Normalize(y), MaskMaterial, C4Game::Active().Landscape.Transparent);
				}
			}
		}
	});
}

void C4SolidMask::Repair(C4Rect where)
{
	if (!MaskPut || !pSolidMaskMatBuff) return;
	ForMaskOverlap(MaskPutRect, where, [&](C4Rect clip)
	{
		clip.Intersect(MaskPutRect);
		// reput vehicle pixels
		for (int y = clip.y; y < clip.y + clip.Hgt; ++y)
		{
			for (int x = clip.x; x < clip.x + clip.Wdt; ++x)
			{
				uint8_t *pPix = pSolidMaskMatBuff.get() + (y - MaskPutRect.y + MaskPutRect.ty) * MatBuffPitch + x - MaskPutRect.x + MaskPutRect.tx;
				// only if mask was used here
				if (!IsSomeVehicle(*pPix))
				{
					// record changed landscape in MatBuff
					*pPix = C4Game::Active().Landscape.GetPix(x,y);
					// put
					C4Game::Active().Landscape.SetPix2(x, y, MaskMaterial, C4Game::Active().Landscape.Transparent);
				}
			}
		}
	});
}

C4SolidMask::C4SolidMask(C4Object *pForObject) : pForObject(pForObject)
{
	// zero fields
	MaskPut=false;
	MaskPutRotation=0;
	MaskRemovalX = Fix0;
	MaskRemovalY = 0;
	ppAttachingObjects.reset();
	iAttachingObjectsCount=iAttachingObjectsCapacity=0;
	MaskMaterial=MaskPutMaterial=MCVehic;
	MaskPutX = MaskPutY = 0;
	MaskPutSerial = 0;
	Settled = Overlapping = Disturbed = false;
	// Update linked list
	Next = nullptr;
	Prev = Last;
	Last = this;
	if (Prev) Prev->Next = this;
	else First = this;
	// create mat buff to store the material replaced by the solid mask
	// the upper left corner is here the [objpos]+rot([shapexy]+[targetxy]+[realWH]/2)-maxWH/2
	MatBuffPitch = (int) sqrt(double(pForObject->SolidMask.Wdt * pForObject->SolidMask.Wdt + pForObject->SolidMask.Hgt * pForObject->SolidMask.Hgt))+1;
	pSolidMaskMatBuff.reset(new uint8_t [MatBuffPitch * MatBuffPitch]);
	memset(pSolidMaskMatBuff.get(), 0, MatBuffPitch * MatBuffPitch);
}

C4SolidMask::~C4SolidMask()
{
	Remove(false);
	// Update linked list
	if (Next) Next->Prev = Prev;
	if (Prev) Prev->Next = Next;
	if (First == this) First = Next;
	if (Last == this) Last = Prev;
	pSolidMaskMatBuff.reset();
	ppAttachingObjects.reset();
}

void C4SolidMask::RemoveSolidMasks()
{
#ifdef OC_PLATFORM_WEB
	RemoveSolidMasks(C4Rect(0, 0, C4Game::Active().Landscape.GetWidth(), C4Game::Active().Landscape.GetHeight()));
}

void C4SolidMask::RemoveSolidMasks(const C4Rect &SolidMaskRect)
{
#else
	C4Rect SolidMaskRect(0,0,C4Game::Active().Landscape.GetWidth(),C4Game::Active().Landscape.GetHeight());
#endif
	C4SolidMask *pSolid;
	for (pSolid = C4SolidMask::Last; pSolid; pSolid = pSolid->Prev)
	{
		pSolid->RemoveTemporary(SolidMaskRect);
	}
}

void C4SolidMask::PutSolidMasks()
{
#ifdef OC_PLATFORM_WEB
	PutSolidMasks(C4Rect(0, 0, C4Game::Active().Landscape.GetWidth(), C4Game::Active().Landscape.GetHeight()));
}

void C4SolidMask::PutSolidMasks(const C4Rect &SolidMaskRect)
{
#else
	C4Rect SolidMaskRect(0,0,C4Game::Active().Landscape.GetWidth(),C4Game::Active().Landscape.GetHeight());
#endif
	C4SolidMask *pSolid;
	// Restore Solidmasks
	for (pSolid = C4SolidMask::First; pSolid; pSolid = pSolid->Next)
	{
		pSolid->PutTemporary(SolidMaskRect);
	}
}

void C4SolidMask::InvalidateSolidMasks()
{
	for (C4SolidMask *pSolid = C4SolidMask::First; pSolid; pSolid = pSolid->Next)
		pSolid->MaskPutMaterial = 0; // never the material of a mask
}

C4SolidMask * C4SolidMask::First = nullptr;
C4SolidMask * C4SolidMask::Last = nullptr;


bool C4SolidMask::CheckConsistency()
{
	if (!SOLIDMASK_DEBUG)
		return true;

	C4Rect SolidMaskRect(0,0,C4Game::Active().Landscape.GetWidth(),C4Game::Active().Landscape.GetHeight());
	C4SolidMask *pSolid;
	for (pSolid = C4SolidMask::Last; pSolid; pSolid = pSolid->Prev)
	{
		pSolid->RemoveTemporary(SolidMaskRect);
	}
	assert(!C4Game::Active().Landscape.GetMatCount(MVehic));
	// Restore Solidmasks
	for (pSolid = C4SolidMask::First; pSolid; pSolid = pSolid->Next)
	{
		pSolid->PutTemporary(SolidMaskRect);
	}
	return true;
}

std::unique_ptr<CSurface8> C4SolidMask::LoadMaskFromFile(class C4Group &hGroup, const char *szFilename)
{
	// Construct SolidMask surface from PNG bitmap:
	// All pixels that are more than 50% transparent are not solid
	CPNGFile png;
	StdBuf png_buf;
	if (!hGroup.LoadEntry(szFilename, &png_buf)) return nullptr; // error messages done by caller
	if (!png.Load((uint8_t*)png_buf.getMData(), png_buf.getSize())) return nullptr;
	auto result = std::make_unique<CSurface8>(png.iWdt, png.iHgt);
	for (size_t y=0u; y<png.iHgt; ++y)
		for (size_t x=0u; x<png.iWdt; ++x)
			result->SetPix(x,y,((png.GetPix(x,y)>>24)<128) ? 0x00 : 0xff);
	return result;
}

void C4SolidMask::SetHalfVehicle(bool set)
{
	const uint8_t material = set ? MCHalfVehic : MCVehic;
	if (material == MaskMaterial) return;
	MaskMaterial = material;
	// a neighbour that takes its mask out and in also puts parts of this one again
	if (MaskPut) C4Landscape::Active().MarkChanged(MaskPutRect);
	// TODO: Redraw
}
