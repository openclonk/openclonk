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
// a wrapper class to DirectDraw surfaces

#include "C4Include.h"
#include "game/C4Game.h"
#include "game/C4Application.h"
#include "C4ForbidLibraryCompilation.h"
#include "graphics/C4Surface.h"

#include "c4group/CStdFile.h"
#include "graphics/Bitmap256.h"
#include "graphics/C4Draw.h"
#include "graphics/C4DrawGL.h"
#include "graphics/StdPNG.h"
#include "lib/StdColors.h"
#include "platform/C4App.h"
#include "platform/C4Window.h"
#include "platform/StdRegistry.h"

#ifdef HAVE_IO_H
#include <io.h>
#endif

#ifdef USE_CONSOLE
class CStdGLCtx {};
#endif

C4Surface::C4Surface()
{
	Default();
}

C4Surface::C4Surface(int iWdt, int iHgt, int iFlags)
{
	Default();
	// create
	Create(iWdt, iHgt, iFlags);
}

C4Surface::C4Surface(C4AbstractApp * pApp, C4Window * pWindow):
		Wdt(0), Hgt(0)
{
	Default();
	fPrimary=true;
	this->pWindow=pWindow;
	// create rendering context
#ifndef USE_CONSOLE
	pCtx = C4Application::Instance().pGL->CreateContext(pWindow, pApp);
#endif
	// reset clipping
	NoClip();
}

C4Surface::~C4Surface()
{
	/*  for (C4ObjectLink *lnk = Game.Objects.First; lnk; lnk=lnk->Next)
	    if (lnk->Obj->Menu)
	      lnk->Obj->Menu->AssertSurfaceNotUsed(this);*/
	Clear();
}

void C4Surface::Default()
{
	Wdt=Hgt=0;
	Scale=1;
	PrimarySurfaceLockPitch=0; PrimarySurfaceLockBits.reset();
	ClipX=ClipY=ClipX2=ClipY2=0;
	Locked=0;
	Attached=false;
	fPrimary=false;
	pMainSfc=nullptr;
	pNormalSfc=nullptr;
#ifndef USE_CONSOLE
	pCtx.reset();
#endif
	pWindow=nullptr;
	ClrByOwnerClr=0;
	iTexSize=0;
	fIsBackground=false;
#ifdef _DEBUG
	dbg_idx = 0;
#endif
}

void C4Surface::MoveFrom(C4Surface *psfcFrom)
{
	// clear own
	Clear();
	// safety
	if (!psfcFrom) return;
	// grab data from other sfc
#ifdef _DEBUG
	dbg_idx = psfcFrom->dbg_idx;
#endif
	Wdt=psfcFrom->Wdt; Hgt=psfcFrom->Hgt;
	PrimarySurfaceLockPitch=psfcFrom->PrimarySurfaceLockPitch;
	PrimarySurfaceLockBits=std::move(psfcFrom->PrimarySurfaceLockBits);
	ClipX=psfcFrom->ClipX; ClipY=psfcFrom->ClipY;
	ClipX2=psfcFrom->ClipX2; ClipY2=psfcFrom->ClipY2;
	Locked=psfcFrom->Locked;
	Attached=psfcFrom->Attached;
	fPrimary=psfcFrom->fPrimary; // shouldn't be true!
	texture = std::move(psfcFrom->texture);
	pMainSfc=psfcFrom->pMainSfc;
	pNormalSfc=psfcFrom->pNormalSfc;
	ClrByOwnerClr=psfcFrom->ClrByOwnerClr;
	iTexSize=psfcFrom->iTexSize;
#ifndef USE_CONSOLE
	Format=psfcFrom->Format;
#endif
	fIsBackground = psfcFrom->fIsBackground;
	// default other sfc
	psfcFrom->Default();
}

void C4Surface::Clear()
{
	// Undo all locks
	while (Locked) Unlock();
	// release surface
#ifndef USE_CONSOLE
	pCtx.reset();
#endif
	texture.reset();
#ifdef _DEBUG
	dbg_idx = 0;
#endif
}

bool C4Surface::IsRenderTarget()
{
	// primary is always OK...
	return fPrimary;
}

void C4Surface::NoClip()
{
	ClipX=0; ClipY=0; ClipX2=Wdt-1; ClipY2=Hgt-1;
}

void C4Surface::Clip(int iX, int iY, int iX2, int iY2)
{
	ClipX=Clamp(iX,0,Wdt-1); ClipY=Clamp(iY,0,Hgt-1);
	ClipX2=Clamp(iX2,0,Wdt-1); ClipY2=Clamp(iY2,0,Hgt-1);
}

bool C4Surface::Create(int iWdt, int iHgt, int iFlags)
{
	Clear(); Default();
	// check size
#if defined(OC_PLATFORM_WEB) && !defined(USE_CONSOLE)
	if (iWdt <= 0 || iHgt <= 0) return false;
	if (C4Application::Instance().pDraw && (iWdt > C4Application::Instance().pDraw->MaxTexSize || iHgt > C4Application::Instance().pDraw->MaxTexSize))
	{
		LogF("  gl: Cannot allocate %dx%d surface (texture limit %d)", iWdt, iHgt, C4Application::Instance().pDraw->MaxTexSize);
		return false;
	}
#else
	if (!iWdt || !iHgt) return false;
#endif
	Wdt=iWdt; Hgt=iHgt;
	// create texture: check gfx system
	if (!C4Application::Instance().pDraw) return false;
	if (!C4Application::Instance().pDraw->DeviceReady()) return false;

	// store color format that will be used
#ifndef USE_CONSOLE
	Format=C4Application::Instance().pGL->sfcFmt;
#endif
	// create texture
	iTexSize = std::max(iWdt, iHgt);
	texture = std::make_unique<C4TexRef>(iWdt, iHgt, iFlags);
#if defined(OC_PLATFORM_WEB) && !defined(USE_CONSOLE)
	if (!texture->texName)
	{
		Clear();
		return false;
	}
#endif
	// update clipping
	NoClip();
	// success
	return true;
}

bool C4Surface::CreateFromPixels(int iWdt, int iHgt, int iFlags, const uint32_t *pPixels)
{
	Clear(); Default();
	if (!iWdt || !iHgt || !pPixels) return false;
	Wdt = iWdt; Hgt = iHgt;
	if (!C4Application::Instance().pDraw) return false;
	if (!C4Application::Instance().pDraw->DeviceReady()) return false;
#ifdef USE_CONSOLE
	// In console/headless mode there is no GL texture; retain pixels in CPU lock buffer
	iTexSize = std::max(iWdt, iHgt);
	texture = std::make_unique<C4TexRef>(iWdt, iHgt, iFlags);
	if (texture && texture->texLock.pBits)
	{
		memcpy(texture->texLock.pBits.get(), pPixels, static_cast<size_t>(iWdt) * iHgt * sizeof(uint32_t));
	}
#else
	Format = C4Application::Instance().pGL->sfcFmt;
	iTexSize = std::max(iWdt, iHgt);
	// Upload decoded pixels directly in a single glTexImage2D + single glGenerateMipmap
	// without allocating/zeroing a temporary lock buffer or doing a redundant glTexSubImage2D.
	texture = std::make_unique<C4TexRef>(iWdt, iHgt, iFlags | C4SF_Unlocked, pPixels);
#endif
	NoClip();
	return true;
}

bool C4Surface::Copy(C4Surface &fromSfc)
{
	// Clear anything old
	Clear();
	// Default to other surface's color depth
	Default();
	// Create surface (TODO: copy flags)
	if (!Create(fromSfc.Wdt, fromSfc.Hgt)) return false;
	// Blit copy
	if (!C4Application::Instance().pDraw->BlitSurface(&fromSfc, this, 0, 0, false))
		{ Clear(); return false; }
	// Success
	return true;
}

#define  RANGE    255
#define  HLSMAX   RANGE
#define  RGBMAX   255

bool ClrByOwner(uint32_t &dwClr) // new style, based on Microsoft Knowledge Base Article - 29240
{
	int H,L,S;
	uint16_t R,G,B;
	uint8_t cMax,cMin;
	uint16_t  Rdelta,Gdelta,Bdelta;
	// get RGB
	R = GetRedValue(dwClr);
	G = GetGreenValue(dwClr);
	B = GetBlueValue(dwClr);
	// calculate lightness
	cMax = std::max<int>(std::max<int>(R,G),B);
	cMin = std::min<int>(std::min<int>(R,G),B);
	L = ( ((cMax+cMin)*HLSMAX) + RGBMAX )/(2*RGBMAX);
	// achromatic case
	if (cMax == cMin)
	{
		S = 0;
		H = (HLSMAX*2/3);
	}
	// chromatic case
	else
	{
		// saturation
		if (L <= (HLSMAX/2))
			S = ( ((cMax-cMin)*HLSMAX) + ((cMax+cMin)/2) ) / (cMax+cMin);
		else
			S = ( ((cMax-cMin)*HLSMAX) + ((2*RGBMAX-cMax-cMin)/2) )
			    / (2*RGBMAX-cMax-cMin);
		// hue
		Rdelta = ( ((cMax-R)*(HLSMAX/6)) + ((cMax-cMin)/2) ) / (cMax-cMin);
		Gdelta = ( ((cMax-G)*(HLSMAX/6)) + ((cMax-cMin)/2) ) / (cMax-cMin);
		Bdelta = ( ((cMax-B)*(HLSMAX/6)) + ((cMax-cMin)/2) ) / (cMax-cMin);
		if (R == cMax)
			H = Bdelta - Gdelta;
		else if (G == cMax)
			H = (HLSMAX/3) + Rdelta - Bdelta;
		else
			H = ((2*HLSMAX)/3) + Gdelta - Rdelta;
		if (H < 0)
			H += HLSMAX;
		if (H > HLSMAX)
			H -= HLSMAX;
	}
	// Not blue
	if (!(Inside(H, 145, 175) && (S > 100))) return false;
	// It's blue: make it gray
	uint8_t b = GetBlueValue(dwClr);
	dwClr = RGBA(b, b, b, 0) | (dwClr & 0xff000000);
	return true;
}

bool C4Surface::CreateColorByOwner(C4Surface *pBySurface)
{
	// safety
	if (!pBySurface) return false;
	if (!pBySurface->texture) return false;
	// create in same size
	if (!Create(pBySurface->Wdt, pBySurface->Hgt)) return false;
	// copy scale
	Scale = pBySurface->Scale;
	// set main surface
	pMainSfc=pBySurface;
	// lock it
	if (!pMainSfc->Lock()) return false;
	if (!Lock()) { pMainSfc->Unlock(); return false; }
	// set ColorByOwner-pixels
	for (int iY=0; iY<Hgt; ++iY)
		for (int iX=0; iX<Wdt; ++iX)
		{
			// get pixel
			uint32_t dwPix=pMainSfc->GetPixDw(iX, iY, false);
			// is it a ClrByOwner-px?
			if (!ClrByOwner(dwPix)) continue;
			// set in this surface
			SetPixDw(iX, iY, dwPix);
			// clear in the other
			pMainSfc->SetPixDw(iX, iY, 0x00ffffff);
		}
	// unlock
	Unlock();
	pMainSfc->Unlock();
	// success
	return true;
}

bool C4Surface::SetAsClrByOwnerOf(C4Surface *pOfSurface)
{
	// safety
	if (!pOfSurface) return false;
	if (Wdt != pOfSurface->Wdt || Hgt != pOfSurface->Hgt)
		return false;
	// set main surface
	pMainSfc=pOfSurface;
	// success
	return true;
}

bool C4Surface::UpdateSize(int wdt, int hgt)
{
	assert(fPrimary);
	if (!fPrimary)
		return false;
	this->Wdt = wdt; this->Hgt = hgt;
	return true;
}

bool C4Surface::PageFlip(C4Rect *pSrcRt, C4Rect *pDstRt)
{
	assert(fPrimary);
	if (!fPrimary)
		return false;
	// call from gfx thread only!
	if (!C4Application::Instance().pDraw->pApp || !C4Application::Instance().pDraw->pApp->AssertMainThread()) return false;
#ifndef USE_CONSOLE
	C4Application::Instance().pDraw->pApp->OnBeforePageFlip(this);
	return pCtx->PageFlip();
#endif
	return true;
}

bool C4Surface::ReadBMP(CStdStream &hGroup, int iFlags)
{
	int lcnt;
	C4BMP256Info BitmapInfo;
	// read bmpinfo-header
	if (!hGroup.Read(&BitmapInfo,sizeof(C4BMPInfo))) return false;
	// is it 8bpp?
	if (BitmapInfo.Info.biBitCount == 8)
	{
		if (!hGroup.Read(((uint8_t *) &BitmapInfo)+sizeof(C4BMPInfo),
		                 std::min(sizeof(BitmapInfo)-sizeof(C4BMPInfo),sizeof(BitmapInfo)-sizeof(C4BMPInfo)+BitmapInfo.FileBitsOffset())))
			return false;
		if (!hGroup.Advance(BitmapInfo.FileBitsOffset())) return false;
	}
	else
	{
		// read 24bpp
		if (BitmapInfo.Info.biBitCount != 24) return false;
		if (!hGroup.Advance(((C4BMPInfo) BitmapInfo).FileBitsOffset())) return false;
	}

	// Create and lock surface
	if (!Create(BitmapInfo.Info.biWidth,BitmapInfo.Info.biHeight, iFlags)) return false;
	if (!Lock()) { Clear(); return false; }

	// create line buffer
	int iBufSize=DWordAligned(BitmapInfo.Info.biWidth*BitmapInfo.Info.biBitCount/8);
	auto pBuf = std::make_unique<uint8_t[]>(iBufSize);
	// Read lines
	for (lcnt=Hgt-1; lcnt>=0; lcnt--)
	{
		if (!hGroup.Read(pBuf.get(), iBufSize))
			{ Clear(); return false; }
		uint8_t *pPix=pBuf.get();
		for (int x=0; x<BitmapInfo.Info.biWidth; ++x)
			switch (BitmapInfo.Info.biBitCount)
			{
			case 8:
				SetPixDw(x, lcnt, C4RGB(
				         BitmapInfo.Colors[*pPix].rgbRed,
				         BitmapInfo.Colors[*pPix].rgbGreen,
				         BitmapInfo.Colors[*pPix].rgbBlue));
				++pPix;
				break;
			case 24:
				SetPixDw(x, lcnt, C4RGB(pPix[0], pPix[1], pPix[2]));
				pPix+=3;
				break;
			}
	}
	Unlock();

	return true;
}

#ifndef USE_CONSOLE
void C4ReadFramebufferBGRRow(int x, int y, int width, void *pixels, bool alpha)
{
	std::vector<uint8_t> rgba(static_cast<size_t>(width) * 4);
	glPixelStorei(GL_PACK_ALIGNMENT, 1);
	glReadPixels(x, y, width, 1, GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
	uint8_t *dest = static_cast<uint8_t *>(pixels);
	for (int i = 0; i < width; ++i)
	{
		*dest++ = rgba[4 * i + 2];
		*dest++ = rgba[4 * i + 1];
		*dest++ = rgba[4 * i];
		if (alpha) *dest++ = rgba[4 * i + 3];
	}
}
#endif

bool C4Surface::SavePNG(const char *szFilename, bool fSaveAlpha, bool fSaveOverlayOnly, bool use_background_thread)
{
	// Lock - WARNING - maybe locking primary surface here...
	if (!Lock()) return false;

	// create png file
	auto png = std::make_unique<CPNGFile>();
	if (!png->Create(Wdt, Hgt, fSaveAlpha)) { Unlock(); return false; }

	// reset overlay if desired
	C4Surface *pMainSfcBackup = nullptr;
	if (fSaveOverlayOnly) { pMainSfcBackup=pMainSfc; pMainSfc=nullptr; }

#ifndef USE_CONSOLE
	if (fPrimary)
	{
		for (int y = 0; y < Hgt; ++y)
			C4ReadFramebufferBGRRow(0, Hgt - y - 1, Wdt, png->GetRow(y), fSaveAlpha);
	}
	else
#endif
	{
		// write pixel values
		for (int y=0; y<Hgt; ++y)
			for (int x=0; x<Wdt; ++x)
			{
				uint32_t dwClr = GetPixDw(x, y, false);
				png->SetPix(x, y, dwClr);
			}
	}

	// reset overlay
	if (fSaveOverlayOnly) pMainSfc=pMainSfcBackup;

	// Unlock
	Unlock();

	// save png - either directly or delayed in a background thread if desired
	if (use_background_thread)
	{
		CPNGFile::ScheduleSaving(std::move(png), szFilename);
	}
	else
	{
		if (!png->Save(szFilename)) return false;
	}

	// Success
	return true;
}


bool C4Surface::AttachPalette()
{
	return true;
}

double ColorDistance(uint8_t *bpRGB1, uint8_t *bpRGB2)
{
	return (double) (Abs(bpRGB1[0]-bpRGB2[0]) + Abs(bpRGB1[1]-bpRGB2[1]) + Abs(bpRGB1[2]-bpRGB2[2])) / 6.0;
}

bool C4Surface::GetSurfaceSize(int &irX, int &irY)
{
	// simply assign stored values
	irX=Wdt;
	irY=Hgt;
	// success
	return true;
}

bool C4Surface::Lock()
{
	// lock main sfc
	if (pMainSfc) if (!pMainSfc->Lock()) return false;
	// lock texture
	if (!Locked && !fPrimary && !texture)
		return false;
	// count lock
	Locked++; return true;
}

bool C4Surface::Unlock()
{
	// unlock main sfc
	if (pMainSfc) pMainSfc->Unlock();
	// locked?
	if (!Locked) return false;
	// decrease lock counter; check if zeroed and unlock then
	Locked--;
	if (!Locked)
	{
		if (fPrimary)
		{
			// emulated primary locks in OpenGL
			PrimarySurfaceLockBits.reset();
			return true;
		}
		else
		{
			// non-primary unlock: unlock all texture surfaces (if locked)
			if (texture)
				texture->Unlock();
		}
	}
	return true;
}

uint32_t C4Surface::GetPixDw(int iX, int iY, bool fApplyModulation)
{
	uint8_t *pBuf = nullptr; int iPitch = 0; // TODO: are those initialised to something sensible?
	// backup pos
	int iX2=iX; int iY2=iY;
	// primary?
	if (fPrimary)
	{
#ifndef USE_CONSOLE
		if (!PrimarySurfaceLockBits)
		{
			PrimarySurfaceLockPitch = Wdt * 4;
			PrimarySurfaceLockBits.reset(new unsigned char[static_cast<size_t>(PrimarySurfaceLockPitch) * Hgt]);
			glPixelStorei(GL_PACK_ALIGNMENT, 1);
			glReadPixels(0, 0, Wdt, Hgt, GL_RGBA, GL_UNSIGNED_BYTE, PrimarySurfaceLockBits.get());
		}
		const uint8_t *pixel = PrimarySurfaceLockBits.get() + (Hgt - iY - 1) * PrimarySurfaceLockPitch + iX * 4;
		return RGBA(pixel[0], pixel[1], pixel[2], pixel[3]);
#endif
	}
	else
	{
		// get+lock affected texture
		if (!texture) return 0;
		if (!texture->Lock()) return 0;
		pBuf=(uint8_t *) texture->texLock.pBits.get();
		iPitch=texture->texLock.Pitch;
	}
	// get pix of surface
	uint32_t dwPix;
	uint32_t *pPix=(uint32_t *) (pBuf+iY*iPitch+iX*4);
	dwPix = *pPix;
	// this is a ColorByOwner-surface?
	if (pMainSfc)
	{
		uint8_t byAlpha=uint8_t(dwPix>>24);
		// pix is fully transparent?
		if (byAlpha==0x00)
			// then get the main surfaces's pixel
			dwPix = pMainSfc->GetPixDw(iX2, iY2, fApplyModulation);
		else
		{
			// otherwise, it's a ColorByOwner-pixel: adjust the color
			if (fApplyModulation)
			{
				if (C4Application::Instance().pDraw->dwBlitMode & C4GFXBLIT_CLRSFC_MOD2)
					ModulateClrMOD2(dwPix, ClrByOwnerClr);
				else
					ModulateClr(dwPix, ClrByOwnerClr);
				if (C4Application::Instance().pDraw->BlitModulated && !(C4Application::Instance().pDraw->dwBlitMode & C4GFXBLIT_CLRSFC_OWNCLR))
					ModulateClr(dwPix, C4Application::Instance().pDraw->BlitModulateClr);
			}
			else
				ModulateClr(dwPix, ClrByOwnerClr);
			// does it contain transparency? then blit on main sfc
			if (byAlpha)
			{
				uint32_t dwMainPix = pMainSfc->GetPixDw(iX2, iY2, fApplyModulation);
				BltAlpha(dwMainPix, dwPix); dwPix=dwMainPix;
			}
		}
	}
	else
	{
		// single main surface
		// apply color modulation if desired
		if (fApplyModulation && C4Application::Instance().pDraw->BlitModulated)
		{
			if (C4Application::Instance().pDraw->dwBlitMode & C4GFXBLIT_MOD2)
				ModulateClrMOD2(dwPix, C4Application::Instance().pDraw->BlitModulateClr);
			else
				ModulateClr(dwPix, C4Application::Instance().pDraw->BlitModulateClr);
		}
	}
	// return pixel value
	return dwPix;
}

bool C4Surface::IsPixTransparent(int iX, int iY)
{
	// get pixel value
	uint32_t dwPix=GetPixDw(iX, iY, false);
	// get alpha value
	return (dwPix>>24) < 128;
}

bool C4Surface::SetPixDw(int iX, int iY, uint32_t dwClr)
{
	// clip
	if ((iX<ClipX) || (iX>ClipX2) || (iY<ClipY) || (iY>ClipY2)) return true;
	// get+lock affected texture
	if (!texture || !texture->Lock()) return false;
	// if color is fully transparent, ensure it's black
	if (dwClr>>24 == 0x00) dwClr=0x00000000;
	// ...and set in actual surface
	texture->SetPix(iX, iY, dwClr);
	// success
	return true;
}

bool C4Surface::BltPix(int iX, int iY, C4Surface *sfcSource, int iSrcX, int iSrcY, bool fTransparency)
{
	// 32bit-blit. lock target
	if (!texture) return false;
	texture->Lock();
	uint32_t *pPix32 = (uint32_t *)(((uint8_t *)texture->texLock.pBits.get()) + iY*texture->texLock.Pitch + iX * 4);
	// get source pix as dword
	uint32_t srcPix=sfcSource->GetPixDw(iSrcX, iSrcY, true);
	// merge
	if (!fTransparency)
	{
		// set it
		*pPix32=srcPix;
	}
	else
	{
		if (C4Application::Instance().pDraw->dwBlitMode & C4GFXBLIT_ADDITIVE)
			BltAlphaAdd(*pPix32, srcPix);
		else
			BltAlpha(*pPix32, srcPix);
	}
	// done
	return true;
}

void C4Surface::ClearBoxDw(int iX, int iY, int iWdt, int iHgt)
{
	// lock
	if (!Locked) return;
	// clip to target size
	if (iX<0) { iWdt+=iX; iX=0; }
	if (iY<0) { iHgt+=iY; iY=0; }
	int iOver;
	iOver=Wdt-(iX+iWdt); if (iOver<0) iWdt+=iOver;
	iOver=Hgt-(iY+iHgt); if (iOver<0) iHgt+=iOver;
	C4Rect rtClear{ iX, iY, iWdt, iHgt };
	if (pMainSfc && pMainSfc->texture)
	{
		// assuming this is only valid as long as there's no texture management,
		// organizing partially used textures together!
		pMainSfc->texture->ClearRect(rtClear);
	}
	// clear this texture
	texture->ClearRect(rtClear);
}

C4TexRef::C4TexRef(int iSizeX, int iSizeY, int iFlags, const void *initial_pixels)
{
	// zero fields
#ifndef USE_CONSOLE
	texName = 0;
#endif
	texLock.pBits.reset(); fIntLock=false;
	// store size
	this->iSizeX=iSizeX;
	this->iSizeY=iSizeY;
	this->iFlags=iFlags;
	// add to texture manager
	C4Application::Instance().TexMgr.RegTex(this);
	// create texture: check ddraw
	if (!C4Application::Instance().pDraw) return;
	if (!C4Application::Instance().pDraw->DeviceReady()) return;
	// create it!
	// Reserve video memory (and upload initial pixels directly if provided)
	CreateTexture(initial_pixels);
#if defined(OC_PLATFORM_WEB) && !defined(USE_CONSOLE)
	if (!texName) return;
#endif

#ifdef OC_PLATFORM_WEB
	const int deferredLockFlags = C4SF_Unlocked | C4SF_Streamed;
#else
	const int deferredLockFlags = C4SF_Unlocked;
#endif
	if ((iFlags & deferredLockFlags) == 0 && C4Application::Instance().pDraw)
	{
		texLock.pBits = std::make_unique<unsigned char[]>(static_cast<size_t>(iSizeX) * iSizeY * C4Draw::COLOR_DEPTH_BYTES);
		texLock.Pitch = iSizeX * C4Draw::COLOR_DEPTH_BYTES;
		memset(texLock.pBits.get(), 0x00, texLock.Pitch*iSizeY);
		// Always locked
		LockSize.x = LockSize.y = 0;
		LockSize.Wdt = iSizeX; LockSize.Hgt = iSizeY;
	}
}

C4TexRef::~C4TexRef()
{
	fIntLock=false;
	// free texture
#ifndef USE_CONSOLE
	if (C4Application::Instance().pGL && C4Application::Instance().pGL->pCurrCtx) glDeleteTextures(1, &texName);
#endif
	if (C4Application::Instance().pDraw) texLock.pBits = nullptr;
	// remove from texture manager
	C4Application::Instance().TexMgr.UnregTex(this);
}

void C4TexRef::CreateTexture(const void *initial_pixels)
{
#ifndef USE_CONSOLE
	assert(texName == 0);

	const bool fTileable = (iFlags & C4SF_Tileable) != 0;
	const bool fMipMap = (iFlags & C4SF_MipMap) != 0;

	glGenTextures(1, &texName);
	glBindTexture(GL_TEXTURE_2D, texName);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, fTileable ? GL_REPEAT : GL_CLAMP_TO_EDGE);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, fTileable ? GL_REPEAT : GL_CLAMP_TO_EDGE);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, fMipMap ? GL_LINEAR_MIPMAP_NEAREST : GL_LINEAR);
	const bool use_gles = C4Application::Instance().pGL && C4Application::Instance().pGL->IsGLES;
	if (initial_pixels) glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
	if (use_gles)
	{
		if (initial_pixels)
		{
			const size_t pixelCount = static_cast<size_t>(iSizeX) * iSizeY;
			const auto *src = static_cast<const uint32_t *>(initial_pixels);
			std::vector<uint8_t> rgba(pixelCount * 4);
			for (size_t i = 0; i < pixelCount; ++i)
				C4GLWriteRGBA8(rgba.data() + i * 4, src[i]);
			glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, iSizeX, iSizeY, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
			if (!(iFlags & C4SF_Streamed))
			{
				pixelShadow = std::make_unique<unsigned char[]>(pixelCount * C4Draw::COLOR_DEPTH_BYTES);
				std::memcpy(pixelShadow.get(), initial_pixels, pixelCount * C4Draw::COLOR_DEPTH_BYTES);
			}
		}
		else
		{
			glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, iSizeX, iSizeY, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
		}
	}
	else
	{
#ifndef OC_PLATFORM_WEB
		glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, iSizeX, iSizeY, 0, GL_BGRA, GL_UNSIGNED_INT_8_8_8_8_REV, initial_pixels);
#endif
	}
	if (fMipMap && (initial_pixels || (iFlags & C4SF_Unlocked) != 0))
		glGenerateMipmap(GL_TEXTURE_2D);
	if (use_gles)
	{
		if (const GLenum error = glGetError())
		{
			LogF("  gl: Could not allocate %dx%d RGBA8 surface (GL error 0x%x)", iSizeX, iSizeY, error);
			glDeleteTextures(1, &texName);
			texName = 0;
		}
	}
#endif
}

bool C4TexRef::LockForUpdate(C4Rect & rtUpdate)
{
	// already locked?
	if (texLock.pBits)
	{
		// fully locked
		if (LockSize.x == 0 && LockSize.Wdt == iSizeX && LockSize.y == 0 && LockSize.Hgt == iSizeY)
		{
			return true;
		}
		else
		{
			// Commit previous changes to the texture
			Unlock();
		}
	}
	// lock
#ifndef USE_CONSOLE
	// prepare texture data
#ifdef OC_PLATFORM_WEB
	if (!texName) return false;
#endif
	texLock.pBits = std::make_unique<unsigned char[]>(static_cast<size_t>(rtUpdate.Wdt) * rtUpdate.Hgt * C4Draw::COLOR_DEPTH_BYTES);
	texLock.Pitch = rtUpdate.Wdt * C4Draw::COLOR_DEPTH_BYTES;
	LockSize = rtUpdate;
	return true;
#endif
	// failure
	return false;
}

bool C4TexRef::Lock()
{
	if (iFlags & C4SF_Streamed) return false;
	// already locked?
	if (texLock.pBits) return true;
	LockSize.Wdt = iSizeX; LockSize.Hgt = iSizeY;
	LockSize.x = LockSize.y = 0;
	// lock
#ifndef USE_CONSOLE
	if (C4Application::Instance().pGL && C4Application::Instance().pGL->IsGLES)
	{
		if (!texName) return false;
		texLock.Pitch = iSizeX * C4Draw::COLOR_DEPTH_BYTES;
		texLock.pBits = std::move(pixelShadow);
		if (!texLock.pBits)
			texLock.pBits = std::make_unique<unsigned char[]>(static_cast<size_t>(texLock.Pitch) * iSizeY);
		return true;
	}
#ifndef OC_PLATFORM_WEB
	if (texName)
	{
		if (!C4Application::Instance().pGL->pCurrCtx) return false;
		// get texture
		texLock.pBits = std::make_unique<unsigned char[]>(static_cast<size_t>(iSizeX) * iSizeY * C4Draw::COLOR_DEPTH_BYTES);
		texLock.Pitch = iSizeX * C4Draw::COLOR_DEPTH_BYTES;
		glBindTexture(GL_TEXTURE_2D, texName);
		glGetTexImage(GL_TEXTURE_2D, 0, GL_BGRA, GL_UNSIGNED_INT_8_8_8_8_REV, texLock.pBits.get());
		return true;
	}
#endif
#endif
	// failure
	return false;
}

void C4TexRef::Unlock()
{
	// locked?
	if (!texLock.pBits || fIntLock) return;
#ifndef USE_CONSOLE
			if (!C4Application::Instance().pGL->pCurrCtx)
			{
//      BREAKPOINT_HERE;
				assert(C4Application::Instance().pGL->pMainCtx);
				C4Application::Instance().pGL->pMainCtx->Select();
			}

			const bool fMipMap = (iFlags & C4SF_MipMap) != 0;

			glPixelStorei(GL_UNPACK_ALIGNMENT, 1);

			// reuse the existing texture
			glBindTexture(GL_TEXTURE_2D, texName);
			if (C4Application::Instance().pGL->IsGLES)
			{
				if (!texName) return;
				const size_t rowBytes = static_cast<size_t>(LockSize.Wdt) * 4;
				const size_t shadowPitch = static_cast<size_t>(iSizeX) * 4;
				const bool shadowed = !(iFlags & C4SF_Streamed);
				const bool full = LockSize.x == 0 && LockSize.y == 0 &&
				                  LockSize.Wdt == iSizeX && LockSize.Hgt == iSizeY;
				if (shadowed && !full && !pixelShadow)
					pixelShadow = std::make_unique<unsigned char[]>(shadowPitch * iSizeY);

				// Convert in short strips to bound upload staging for large surfaces.
				const int stripRows = 32;
				std::vector<uint8_t> rgba(rowBytes * std::min(stripRows, LockSize.Hgt));
				for (int y = 0; y < LockSize.Hgt; y += stripRows)
				{
					const int rows = std::min(stripRows, LockSize.Hgt - y);
					for (int row = 0; row < rows; ++row)
					{
						const uint8_t *packed = texLock.pBits.get() + static_cast<size_t>(y + row) * texLock.Pitch;
						if (shadowed && !full)
							std::memcpy(pixelShadow.get() + (LockSize.y + y + row) * shadowPitch + LockSize.x * 4,
							            packed, rowBytes);
						for (int x = 0; x < LockSize.Wdt; ++x)
						{
							uint32_t argb;
							std::memcpy(&argb, packed + x * 4, sizeof(argb));
							C4GLWriteRGBA8(rgba.data() + row * rowBytes + x * 4, argb);
						}
					}
					glTexSubImage2D(GL_TEXTURE_2D, 0, LockSize.x, LockSize.y + y, LockSize.Wdt, rows,
					                GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
				}
				if (shadowed && full)
					pixelShadow = std::move(texLock.pBits);
				else
					texLock.pBits.reset();
			}
			else
			{
#ifndef OC_PLATFORM_WEB
				glTexSubImage2D(GL_TEXTURE_2D, 0,
				                LockSize.x, LockSize.y, LockSize.Wdt, LockSize.Hgt,
				                GL_BGRA, GL_UNSIGNED_INT_8_8_8_8_REV, texLock.pBits.get());
#endif
				texLock.pBits.reset();
			}
			if (fMipMap) glGenerateMipmap(GL_TEXTURE_2D);
#endif
}

bool C4TexRef::ClearRect(C4Rect &rtClear)
{
	// ensure locked
	if (!LockForUpdate(rtClear)) return false;
	// clear pixels
	int y;
	for (y = rtClear.y; y < rtClear.y + rtClear.Hgt; ++y)
	{
		for (int x = rtClear.x; x < rtClear.x + rtClear.Wdt; ++x)
			SetPix(x, y, 0x00000000);
	}
	// success
	return true;
}

bool C4TexRef::FillBlack()
{
	// overwrite entire texture without reading back from GPU
	C4Rect rtAll(0, 0, iSizeX, iSizeY);
	if (!LockForUpdate(rtAll)) return false;
	// clear pixels
	int y;
	for (y=0; y<iSizeY; ++y)
	{
		for (int x = 0; x < iSizeX; ++x)
			SetPix(x, y, 0xff000000);
	}
	// success
	return true;
}

// texture manager

C4TexMgr::C4TexMgr()
{
	// clear textures
	Textures.clear();
}

C4TexMgr::~C4TexMgr()
{
	// unlock all textures
	IntUnlock();
}

void C4TexMgr::RegTex(C4TexRef *pTex)
{
	// add texture to list
	Textures.push_front(pTex);
}

void C4TexMgr::UnregTex(C4TexRef *pTex)
{
	// remove texture from list
	Textures.remove(pTex);
}

void C4TexMgr::IntLock()
{
	// lock all textures
	int j=Textures.size();
	for (std::list<C4TexRef *>::iterator i=Textures.begin(); j--; ++i)
	{
		C4TexRef *pRef = *i;
#if defined(OC_PLATFORM_WEB) && !defined(USE_CONSOLE)
		// Commit a dirty rectangle before taking the complete shadow.
		if (pRef->texLock.pBits && (pRef->LockSize.x != 0 || pRef->LockSize.y != 0 ||
		    pRef->LockSize.Wdt != pRef->iSizeX || pRef->LockSize.Hgt != pRef->iSizeY))
			pRef->Unlock();
#endif
		if (pRef->Lock() && pRef->texLock.pBits)
		{
			pRef->fIntLock = true;
#ifndef USE_CONSOLE
			// Release the underlying texture with GL and recreate
			// it on unlock, so that the texture survives
			// context recreation.
			if(C4Application::Instance().pGL)
			{
				glDeleteTextures(1, &pRef->texName);
				pRef->texName = 0;
			}
#endif
		}
	}
}

void C4TexMgr::IntUnlock()
{
	// unlock all internally locked textures
	int j=Textures.size();
	for (std::list<C4TexRef *>::iterator i=Textures.begin(); j--; ++i)
	{
		C4TexRef *pRef = *i;
		if (pRef->fIntLock)
		{
			pRef->fIntLock = false;
			pRef->CreateTexture();
			pRef->Unlock();
		}
	}
}
