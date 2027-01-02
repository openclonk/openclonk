/*
 * OpenClonk, http://www.openclonk.org
 *
 * Copyright (c) 2003-2009, RedWolf Design GmbH, http://www.clonk.de/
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

// text drawing facility for C4Draw

#include "C4Include.h"
#include "game/C4Application.h"
#include "c4group/C4Language.h"
#include "C4ForbidLibraryCompilation.h"
#include "graphics/C4FontLoader.h"

#ifndef USE_CONSOLE
#include "c4group/C4Components.h"
#include "lib/C4Markup.h"
#include "lib/StdColors.h"
#include "graphics/C4Draw.h"
#include "graphics/C4Surface.h"
#include "graphics/C4TextShaping.h"

#ifdef _WIN32
#include "platform/C4windowswrapper.h"
#endif

#include <cmath>
#include <algorithm>
#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_SYNTHESIS_H
#include <hb.h>
#if defined(__has_include)
#if __has_include(<hb-ft.h>)
#include <hb-ft.h>
#define OC_HAVE_HB_FT 1
#endif
#endif
#endif

/* Initialization */

bool C4FontLoader::InitFont(CStdFont * rFont, const char *szFontName, FontType eType, int32_t iSize, C4GroupSet *pGfxGroups, bool fDoShadow, float fTextureZoom)
{
#ifdef USE_CONSOLE
	return true;
#else
	// safety
	assert(szFontName);
	if (!szFontName || !*szFontName)
	{
		LogFatal(FormatString(R"(%s ("%s"))", LoadResStr("IDS_ERR_INITFONTS"), szFontName ? szFontName : "(null)").c_str());
		return false;
	}
	// if def has not been found, use the def as font name
	// determine font def string
	const char *szFontString = szFontName;
	// font not assigned?
	assert(*szFontString);
	if (!*szFontString)
	{
		// invalid call or spec
		LogFatal(LoadResStr("IDS_ERR_INITFONTS")); return false;
	}
	// get font name
	std::string FontFaceName(TextUntil(szFontString, ','));
	// is it an image file?
	int32_t iDefFontSize; uint32_t dwDefWeight=FW_NORMAL;
	switch (eType)
	{
	case C4FT_Log:     iDefFontSize = iSize*12/14; break;
	case C4FT_MainSmall:iDefFontSize = iSize*13/14; break;
	case C4FT_Main:    iDefFontSize = iSize; break;
	case C4FT_Caption: iDefFontSize = iSize*16/14; break;
	case C4FT_Title:   iDefFontSize = iSize*22/14; break;
	default: assert(false); LogFatal(LoadResStr("IDS_ERR_INITFONTS")); return false; // invalid call
	}
	// regular font name: let WinGDI or Freetype draw a font with the given parameters
	// font size given?
	if (std::optional<std::string_view> FontParam = GetSection(szFontString, 1, ','))
		sscanf(std::string(*FontParam).c_str(), "%i", &iDefFontSize);
	// font weight given?
	if (std::optional<std::string_view> FontParam = GetSection(szFontString, 2, ','))
	{
		int iDefWeight;
		sscanf(std::string(*FontParam).c_str(), "%i", &iDefWeight);
		dwDefWeight = iDefWeight;
	}
	// check if it's already loaded from that group with that parameters
	if (rFont->IsSameAs(FontFaceName.c_str(), iDefFontSize, dwDefWeight, fTextureZoom))
		return true;
	// it's not; so (re-)load it now!
	if (rFont->IsInitialized())
	{
		// reloading; don't report rendering the same font at another resolution
		const bool fOnlyZoomChanged = rFont->IsSameAs(FontFaceName.c_str(), iDefFontSize, dwDefWeight, rFont->GetTextureZoom());
		rFont->Clear();
		if (!fOnlyZoomChanged)
			LogF(LoadResStr("IDS_PRC_UPDATEFONT"), FontFaceName.c_str(), iDefFontSize, dwDefWeight);
	}
	// check if one of the internally listed fonts should be used
	const char * const extensions[] = { "ttf", "otf", "ttc", "fon", "fnt", "fot", nullptr };
	std::string FileName;
	int32_t ID;
	C4Group * pGrp = pGfxGroups->FindSuitableFile(FontFaceName.c_str(), extensions, &FileName, &ID);
	if (pGrp)
	{
		if (LastUsedGrpID != ID || LastUsedName != FontFaceName)
		{
			DestroyFont(pLastUsedFont);
			pLastUsedFont = nullptr;
		}
		if (!pLastUsedFont)
		{
			StdBuf Data;
			if (pGrp->LoadEntry(FileName, &Data))
			{
				try
				{
					pLastUsedFont = CreateFont(Data);
					LastUsedGrpID = ID;
					LastUsedName = FontFaceName;
				}
				catch (std::runtime_error & e)
				{
					LogFatal(e.what());
					pGrp = nullptr;
				}
			}
		}
	}
	// no internal font match? Then create one using the given face/filename (using a system font)
	if (!pGrp)
	{
		if (LastUsedGrpID != -1 || LastUsedName != FontFaceName)
		{
			DestroyFont(pLastUsedFont);
			pLastUsedFont = nullptr;
		}
		if (!pLastUsedFont)
		{
			try
			{
				pLastUsedFont = CreateFont(FontFaceName.c_str());
				if (!pLastUsedFont)
					// no match for font face found
					throw std::runtime_error(FormatString("Font face %s undefined", FontFaceName.c_str()).c_str());
				LastUsedGrpID = -1;
				LastUsedName = FontFaceName;
			}
			catch (std::runtime_error & e)
			{
				LogFatal(e.what());
			}
		}
	}
	if (!pLastUsedFont)
	{
		LogFatal(LoadResStr("IDS_ERR_INITFONTS"));
		return false;
	}
	try
	{
		rFont->Init(*pLastUsedFont, FontFaceName.c_str(), iDefFontSize, dwDefWeight, fDoShadow, fTextureZoom); // throws exception on error
		return true;
	}
	catch (std::runtime_error & e)
	{
		LogFatal(e.what());
		LogFatal(LoadResStr("IDS_ERR_INITFONTS"));
		return false;
	}
#endif
}

void C4FontLoader::Clear()
{
#ifndef USE_CONSOLE
	// delete vector font cache
	DestroyFont(pLastUsedFont);
	pLastUsedFont = nullptr;
#endif
}

#ifndef USE_CONSOLE
class CStdVectorFont
{
	FT_Library library{nullptr};
	FT_Face face{nullptr};
	StdBuf Data;
	hb_face_t *hbFace{nullptr};

	void InitHarfBuzzFaceFromMemory()
	{
		hb_blob_t *blob = hb_blob_create(
			static_cast<const char *>(Data.getData()),
			static_cast<unsigned int>(Data.getSize()),
			HB_MEMORY_MODE_READONLY,
			nullptr,
			nullptr);
		hbFace = hb_face_create(blob, 0);
		hb_blob_destroy(blob);
		// Non-OpenType bitmap fonts (e.g. .fon/.fnt/.fot) produce an empty HarfBuzz face
		// with 0 glyphs; leave hbFace null so CStdFont falls back to hb-ft.
		if (hbFace && hb_face_get_glyph_count(hbFace) == 0 && face && face->num_glyphs > 0)
		{
			hb_face_destroy(hbFace);
			hbFace = nullptr;
		}
	}
public:
	CStdVectorFont(const char * FontFaceName): RefCnt(1)
	{
#if defined(_WIN32)
	// Win32 using freetype: Load TrueType-data from WinGDI into Data-buffer to be used by FreeType
	bool fSuccess = false;
	HDC hDC = ::CreateCompatibleDC(nullptr);
	if (hDC)
	{
		HFONT hFont = ::CreateFontA(0, 0, 0, 0, FW_DONTCARE, false,
		                           false, false, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
		                           CLIP_DEFAULT_PRECIS, 5,
		                           VARIABLE_PITCH, FontFaceName);
		if (hFont)
		{
			SelectObject( hDC, hFont );
			uint32_t dwTTFSize = ::GetFontData(hDC, 0, 0, nullptr, 0);
			if (dwTTFSize && dwTTFSize != GDI_ERROR)
			{
				Data.SetSize(dwTTFSize);
				uint32_t dwRealTTFSize = ::GetFontData(hDC, 0, 0, Data.getMData(), dwTTFSize);
				if (dwRealTTFSize == dwTTFSize)
				{
					fSuccess = true;
				}
				else
					Data.Clear();
			}
			DeleteObject(hFont);
		}
		DeleteDC(hDC);
	}
	if (!fSuccess)
		throw std::runtime_error("Some Win32 error");
	// Initialize Freetype
	if (FT_Init_FreeType(&library))
		throw std::runtime_error("Cannot init Freetype");
	// Load the font
	FT_Error e;
	if ((e=FT_New_Memory_Face(library, static_cast<const FT_Byte *>(Data.getData()), Data.getSize(), 0, &face)))
	{
		FT_Done_FreeType(library);
		throw std::runtime_error(std::string("Cannot load font: ") + FormatString("%d",e).c_str());
	}
	InitHarfBuzzFaceFromMemory();
#else
		//FIXME: get path name from OS
		// Initialize Freetype
		if (FT_Init_FreeType(&library))
			throw std::runtime_error("Cannot init Freetype");
		// Load the font
		FT_Error e;
		if ((e=FT_New_Face(library, FontFaceName, 0, &face)))
		{
			FT_Done_FreeType(library);
			throw std::runtime_error(std::string("Cannot load ") + FontFaceName + ": " + FormatString("%d",e).c_str());
		}
		hb_blob_t *blob = hb_blob_create_from_file(FontFaceName);
		hbFace = hb_face_create(blob, 0);
		hb_blob_destroy(blob);
		if (hbFace && hb_face_get_glyph_count(hbFace) == 0 && face && face->num_glyphs > 0)
		{
			hb_face_destroy(hbFace);
			hbFace = nullptr;
		}
#endif
	}
	CStdVectorFont(const StdBuf & FontData) : Data(FontData), RefCnt(1)
	{
		// Initialize Freetype
		if (FT_Init_FreeType(&library))
			throw std::runtime_error("Cannot init Freetype");
		// Load the font from our own copy: FreeType keeps reading the buffer as long as the face exists
		FT_Error e;
		if ((e=FT_New_Memory_Face(library, static_cast<const FT_Byte *>(this->Data.getData()), this->Data.getSize(), 0, &face)))
		{
			FT_Done_FreeType(library);
			throw std::runtime_error(std::string("Cannot load font: ") + FormatString("%d",e).c_str());
		}
		InitHarfBuzzFaceFromMemory();
	}
	~CStdVectorFont()
	{
		if (hbFace) hb_face_destroy(hbFace);
		if (face) FT_Done_Face(face);
		if (library) FT_Done_FreeType(library);
	}
	operator FT_Face () { return face; }
	FT_Face operator -> () { return face; }
	hb_face_t *GetHBFace() const { return hbFace; }
	int RefCnt;
};

CStdVectorFont * C4FontLoader::CreateFont(const char *szFaceName)
{
	return new CStdVectorFont(szFaceName);
}
CStdVectorFont * C4FontLoader::CreateFont(StdBuf & Data)
{
	return new CStdVectorFont(Data);
}
void C4FontLoader::DestroyFont(CStdVectorFont * pFont)
{
	if (!pFont) return;
	--(pFont->RefCnt);
	if (!pFont->RefCnt)
		delete pFont;
}
#endif

CStdFont::CStdFont()
{
	// set default values
	sfcCurrent = nullptr;
	iSfcSizes = 256;
	iCurrentSfcX = iCurrentSfcY = iCurrentRowHgt = 0;
#ifdef USE_CONSOLE
	dwDefFontHeight = iRasterHgt = 1;
	iLineHgt = iFontHgt = 1;
#else
	dwDefFontHeight = iLineHgt = iFontHgt = iRasterHgt = 10;
#endif
	iBaseline = 8;
	iShadowOffset = 0;
	fFontZoom = 1.0f;
	iHSpace = 0;
	iGfxLineHgt = iLineHgt + 1;
	dwWeight = FW_NORMAL;
	fDoShadow = false;
	// font not yet initialized
	FontName.clear();
	id = 0;
	pCustomImages = nullptr;
	pVectorFont = nullptr;
}

bool CStdFont::IsInitialized() const
{
#ifdef USE_CONSOLE
	return true;
#else
	return !FontName.empty();
#endif
}

bool CStdFont::IsSameAsID(const char *szCFontName, int iCID, int iCIndent) const
{
#ifdef USE_CONSOLE
	return true;
#else
	return szCFontName && FontName == szCFontName && iCID == id && iCIndent == -iHSpace;
#endif
}

bool CStdFont::IsSameAs(const char *szCFontName, uint32_t iCHeight, uint32_t dwCWeight, float fCTextureZoom) const
{
#ifdef USE_CONSOLE
	return true;
#else
	return szCFontName && FontName == szCFontName && !id && iCHeight == dwDefFontHeight && dwCWeight == dwWeight && fCTextureZoom == fFontZoom;
#endif
}

#ifndef USE_CONSOLE
struct C4ShapedRunCache
{
	struct Entry
	{
		std::vector<C4ShapedGlyph> glyphs;
		bool isRtl{false};
	};

	static constexpr size_t MAX_ENTRIES = 512;
	static constexpr size_t MAX_CACHED_BYTES = 256;

	std::unordered_map<std::string, Entry> entries;
	std::string lookupKey;
	Entry scratchRun;
	std::vector<C4ShapedCluster> scratchClusters;

	const Entry &ShapeOrLookup(hb_font_t *hbFont, hb_buffer_t *hbBuffer, CStdVectorFont *pVectorFont, int iRasterHgt, bool fUsingFtFont, float fEmboldenAdvance, const char *text, size_t byteLen)
	{
		if (byteLen == 0 || !text || !hbFont || !hbBuffer)
		{
			scratchRun.glyphs.clear();
			scratchRun.isRtl = false;
			return scratchRun;
		}
		if (byteLen <= MAX_CACHED_BYTES)
		{
			lookupKey.assign(text, byteLen);
			auto it = entries.find(lookupKey);
			if (it != entries.end())
				return it->second;
			if (entries.size() >= MAX_ENTRIES)
				entries.clear();
#ifdef OC_HAVE_HB_FT
			if (fUsingFtFont && pVectorFont)
			{
				FT_Set_Pixel_Sizes(*pVectorFont, iRasterHgt, iRasterHgt);
				hb_ft_font_changed(hbFont);
			}
#else
			(void)pVectorFont; (void)iRasterHgt; (void)fUsingFtFont;
#endif
			Entry &entry = entries[lookupKey];
			C4TextShaping::ShapeRun(hbFont, hbBuffer, text, byteLen, fEmboldenAdvance, entry.glyphs, entry.isRtl);
			return entry;
		}
#ifdef OC_HAVE_HB_FT
		if (fUsingFtFont && pVectorFont)
		{
			FT_Set_Pixel_Sizes(*pVectorFont, iRasterHgt, iRasterHgt);
			hb_ft_font_changed(hbFont);
		}
#else
		(void)pVectorFont; (void)iRasterHgt; (void)fUsingFtFont;
#endif
		C4TextShaping::ShapeRun(hbFont, hbBuffer, text, byteLen, fEmboldenAdvance, scratchRun.glyphs, scratchRun.isRtl);
		return scratchRun;
	}
};

namespace
{
	constexpr int32_t GLYPH_ATLAS_PAD = 1;
}

bool CStdFont::AddSurface(bool fKeepLocked)
{
	// add new surface as render target
	auto sfcNew = std::make_unique<C4Surface>(iSfcSizes, iSfcSizes, 0);
	if (!sfcNew->texture) return false;
	const bool wasLocked = sfcCurrent && sfcCurrent->IsLocked();
	// If old surface was locked, unlock it so its glyphs are uploaded
	if (wasLocked)
	{
		sfcCurrent->Unlock();
	}
	// Initialize the entire atlas to transparent white (0x00ffffff) so GL_LINEAR
	// never interpolates dark RGB fringes from transparent padding texels.
	if (!sfcNew->Lock()) return false;
	C4Rect fullRect(0, 0, iSfcSizes, iSfcSizes);
	if (!sfcNew->texture->LockForUpdate(fullRect))
	{
		sfcNew->Unlock();
		return false;
	}
	for (int y = 0; y < iSfcSizes; ++y)
		for (int x = 0; x < iSfcSizes; ++x)
			sfcNew->texture->SetPix(x, y, 0x00ffffffu);
	if (!wasLocked && !fKeepLocked)
	{
		sfcNew->Unlock();
	}
	sfcCurrent = sfcNew.get();
	psfcFontData.push_back(std::move(sfcNew));
	iCurrentSfcX = GLYPH_ATLAS_PAD;
	iCurrentSfcY = GLYPH_ATLAS_PAD;
	iCurrentRowHgt = 0;
	return true;
}

bool CStdFont::CheckRenderedCharSpace(uint32_t iCharWdt, uint32_t iCharHgt)
{
	// need to do a line break?
	if (iCurrentSfcX + static_cast<int32_t>(iCharWdt) + GLYPH_ATLAS_PAD > iSfcSizes)
	{
		if (iCurrentSfcX > GLYPH_ATLAS_PAD)
		{
			iCurrentSfcX = GLYPH_ATLAS_PAD;
			iCurrentSfcY += iCurrentRowHgt + GLYPH_ATLAS_PAD;
			iCurrentRowHgt = 0;
		}
	}
	if (iCurrentSfcY + static_cast<int32_t>(iCharHgt) + GLYPH_ATLAS_PAD > iSfcSizes)
	{
		// surface is full: Next one
		if (!AddSurface()) return false;
	}
	// OK draw it there
	return true;
}

bool CStdFont::AddRenderedGlyph(uint32_t glyphIndex, GlyphData &rTarget)
{
	if (!pVectorFont) return false;
	rTarget.Default();
	rTarget.rendered = true;
	// Freetype character rendering
	FT_Set_Pixel_Sizes(*pVectorFont, iRasterHgt, iRasterHgt);
	FT_Set_Transform(*pVectorFont, nullptr, nullptr);

	// Use light auto-hinting: aligns horizontal stems/baselines to pixel rows
	// while preserving horizontal glyph proportions and advance widths.
	FT_Int32 loadFlags = FT_LOAD_TARGET_LIGHT;
	const bool doEmbolden = dwWeight > FW_NORMAL;
	if (!doEmbolden)
		loadFlags |= FT_LOAD_RENDER;

	if (FT_Load_Glyph(*pVectorFont, glyphIndex, loadFlags))
	{
		// although the character was not drawn, assume it's not in the font and won't be needed
		// so return success here
		return true;
	}
	// Make a shortcut to the glyph
	FT_GlyphSlot slot = (*pVectorFont)->glyph;
	if (doEmbolden)
	{
		FT_GlyphSlot_Embolden(slot);
		if (FT_Render_Glyph(slot, FT_RENDER_MODE_NORMAL))
			return true;
	}
	rTarget.bearingX = slot->bitmap_left;
	rTarget.bearingY = slot->bitmap_top;

	const unsigned int bmpW = slot->bitmap.width;
	const unsigned int bmpH = slot->bitmap.rows;
	if (bmpW == 0 || bmpH == 0)
	{
		// Empty/whitespace glyph (e.g. space): metrics recorded, no atlas pixels needed
		return true;
	}
	if (slot->bitmap.pixel_mode != FT_PIXEL_MODE_GRAY)
	{
		// although the character was drawn in a strange way, assume it's not in the font and won't be needed
		// so return success here
		return true;
	}
	if (static_cast<int32_t>(bmpW) + 2 * GLYPH_ATLAS_PAD > iSfcSizes ||
	    static_cast<int32_t>(bmpH) + 2 * GLYPH_ATLAS_PAD > iSfcSizes)
	{
		return true;
	}
	// linebreak / new surface check using tight glyph bitmap dimensions
	if (!CheckRenderedCharSpace(bmpW, bmpH)) return false;

	const int32_t at_x = iCurrentSfcX;
	const int32_t at_y = iCurrentSfcY;

	// Copy glyph coverage into atlas as pure white (RGB=255, A=coverage).
	// During Init(), sfcCurrent is already bulk-locked; for on-the-fly Unicode
	// glyphs, lock only the tight glyph subrect to avoid glGetTexImage stalls.
	const bool bulkLocked = sfcCurrent->IsLocked() != 0;
	if (!bulkLocked)
	{
		if (!sfcCurrent->texture) return false;
		C4Rect rtUpdate(at_x, at_y, static_cast<int32_t>(bmpW), static_cast<int32_t>(bmpH));
		if (!sfcCurrent->texture->LockForUpdate(rtUpdate)) return false;
	}
	const int pitch = slot->bitmap.pitch;
	for (unsigned int y = 0; y < bmpH; ++y)
	{
		const unsigned char *rowPtr = (pitch >= 0)
			? (slot->bitmap.buffer + static_cast<size_t>(y) * static_cast<size_t>(pitch))
			: (slot->bitmap.buffer + static_cast<size_t>(bmpH - 1 - y) * static_cast<size_t>(-pitch));
		for (unsigned int x = 0; x < bmpW; ++x)
		{
			const uint32_t alpha = rowPtr[x];
			sfcCurrent->texture->SetPix(at_x + static_cast<int32_t>(x), at_y + static_cast<int32_t>(y), (alpha << 24) | 0x00ffffffu);
		}
	}
	if (!bulkLocked)
	{
		sfcCurrent->texture->Unlock();
	}

	// Save the tight atlas position of the glyph
	rTarget.facet.Set(sfcCurrent, at_x, at_y, static_cast<int32_t>(bmpW), static_cast<int32_t>(bmpH));

	// advance atlas cursor with padding
	iCurrentSfcX += static_cast<int32_t>(bmpW) + GLYPH_ATLAS_PAD;
	iCurrentRowHgt = std::max<int32_t>(iCurrentRowHgt, static_cast<int32_t>(bmpH));
	return true;
}

const CStdFont::GlyphData &CStdFont::GetGlyphByIndex(uint32_t glyphIndex)
{
	GlyphData &rGlyph = (glyphIndex < FAST_GLYPH_CACHE_SIZE)
		? fastGlyphs[glyphIndex]
		: extraGlyphs[glyphIndex];
	if (!rGlyph.rendered)
		AddRenderedGlyph(glyphIndex, rGlyph);
	return rGlyph;
}
#endif

void CStdFont::Init(CStdVectorFont & VectorFont, const char *font_face_name, uint32_t dwHeight, uint32_t dwFontWeight, bool fDoShadow, float fTextureZoom)
{
#ifndef USE_CONSOLE
	// clear previous
	Clear();
	// set values
	iHSpace = 0;
	dwWeight = dwFontWeight;
	this->fDoShadow = fDoShadow;
	// glyphs are rendered at a higher resolution if the UI is drawn zoomed
	fFontZoom = std::max(fTextureZoom, 0.1f);
	iRasterHgt = std::max<int>(1, static_cast<int>(std::lround(dwHeight * fFontZoom)));
	iShadowOffset = fDoShadow ? std::max<int>(1, static_cast<int>(std::lround(fFontZoom))) : 0;
	// determine needed texture size (minimum 256 so ASCII + common Latin-1 fit on one atlas)
	if (iRasterHgt > 96)
		iSfcSizes = 2048;
	else if (iRasterHgt > 64)
		iSfcSizes = 1024;
	else if (iRasterHgt > 24)
		iSfcSizes = 512;
	else
		iSfcSizes = 256;
	FontName = font_face_name;
	dwDefFontHeight = dwHeight;
	// create surface kept locked for bulk ASCII rasterization
	if (!AddSurface(true))
	{
		Clear();
		throw std::runtime_error(std::string("Cannot create surface (") + FontName + ")");
	}

	// Store vector font
	pVectorFont = &VectorFont;
	++(pVectorFont->RefCnt);

	// Initialize HarfBuzz font & reusable shaping buffer sized to iRasterHgt.
	// OpenType fonts (.ttf/.otf/.ttc) use HarfBuzz's native hb-ot face so multiple
	// CStdFont sizes sharing one FT_Face never contend on FT_Size. Non-OpenType
	// bitmap fonts (.fon/.fnt/.fot) fall back to hb-ft.
	if (pVectorFont->GetHBFace())
	{
		hbFont = hb_font_create(pVectorFont->GetHBFace());
		hb_font_set_scale(hbFont, iRasterHgt * 64, iRasterHgt * 64);
		hb_font_set_ppem(hbFont, iRasterHgt, iRasterHgt);
		fUsingFtFont = false;
	}
	else
	{
#ifdef OC_HAVE_HB_FT
		FT_Set_Pixel_Sizes(*pVectorFont, iRasterHgt, iRasterHgt);
		hbFont = hb_ft_font_create_referenced(*pVectorFont);
		fUsingFtFont = true;
#else
		Clear();
		throw std::runtime_error(std::string("Unsupported non-OpenType font without hb-ft (") + FontName + ")");
#endif
	}
	hbBuffer = hb_buffer_create();
	pShapedCache = new C4ShapedRunCache();
	if (dwWeight > FW_NORMAL)
	{
		FT_Set_Pixel_Sizes(*pVectorFont, iRasterHgt, iRasterHgt);
		const FT_Pos xstr = FT_MulFix((*pVectorFont)->units_per_EM, (*pVectorFont)->size->metrics.y_scale) / 24;
		fEmboldenAdvance = static_cast<float>(xstr) / 64.0f;
	}
	else
	{
		fEmboldenAdvance = 0.0f;
	}

	// Get vertical metrics: separate glyph height (iFontHgt) from multi-line advance (iLineHgt)
	// with comfortable ~1.35x line spacing. Line 0 occupies [0, iFontHgt] so single-line 1em
	// controls never clip or trigger scrollbars, while consecutive lines advance by iLineHgt.
	// Rendering metrics are in texture pixels, layout metrics (iFontHgt, iLineHgt) in UI pixels.
	const int iTexFontHgt = std::max<int>(1, (VectorFont->ascender - VectorFont->descender) * iRasterHgt / VectorFont->units_per_EM);
	iFontHgt = std::max<int>(1, (VectorFont->ascender - VectorFont->descender) * dwHeight / VectorFont->units_per_EM);
	iLineHgt = std::max<int>(iFontHgt, static_cast<int>(std::lround(iFontHgt * 1.35f)));
	iBaseline = (VectorFont->ascender * iRasterHgt + VectorFont->units_per_EM / 2) / VectorFont->units_per_EM;
	iGfxLineHgt = iTexFontHgt + iShadowOffset; // vertical shadow

	// Pre-rasterize glyphs for printable ASCII characters while the atlas is bulk-locked.
	// Ligatures and non-ASCII glyphs are rasterized on the fly by glyph index.
	int cMax = 127;
	for (int c = ' '; c <= cMax; ++c)
	{
		const uint32_t glyphIndex = FT_Get_Char_Index(*pVectorFont, static_cast<FT_ULong>(c));
		GlyphData &target = (glyphIndex < FAST_GLYPH_CACHE_SIZE)
			? fastGlyphs[glyphIndex]
			: extraGlyphs[glyphIndex];
		if (!target.rendered && !AddRenderedGlyph(glyphIndex, target))
		{
			sfcCurrent->Unlock();
			Clear();
			throw std::runtime_error(std::string("Cannot render characters for Font (") + FontName + ")");
		}
	}
	sfcCurrent->Unlock();
	// Optically center capital height within [0, iFontHgt] for fonts whose ascender
	// has little or no internal leading above cap height (such as Endeavour), so
	// button labels and top-aligned dialogue boxes look visually balanced.
	const uint32_t hGlyphIdx = FT_Get_Char_Index(*pVectorFont, 'H');
	const int32_t capHgt = GetGlyphByIndex(hGlyphIdx).bearingY;
	if (capHgt > 0 && capHgt < iTexFontHgt)
	{
		const int32_t opticalBaseline = (iTexFontHgt + capHgt + 1) / 2;
		if (opticalBaseline > iBaseline)
			iBaseline = std::min<int32_t>(opticalBaseline, iTexFontHgt - 1);
	}
	// The lowered baseline may push descenders out of [0, iFontHgt]
	int32_t iTextBottom = 0;
	for (const char c : {'g', 'j', 'p', 'q', 'y'})
	{
		const GlyphData &glyph = GetGlyphByIndex(FT_Get_Char_Index(*pVectorFont, static_cast<FT_ULong>(c)));
		if (glyph.facet.Surface)
			iTextBottom = std::max<int32_t>(iTextBottom, iBaseline - glyph.bearingY + static_cast<int32_t>(glyph.facet.Hgt) + iShadowOffset);
	}
	iDescentOverhang = std::max<int>(0, static_cast<int>(std::ceil(iTextBottom / fFontZoom)) - iFontHgt);
#endif
}

void CStdFont::Clear()
{
#ifndef USE_CONSOLE
	++iRevision;
	delete pShapedCache;
	pShapedCache = nullptr;
	if (hbBuffer)
	{
		hb_buffer_destroy(hbBuffer);
		hbBuffer = nullptr;
	}
	if (hbFont)
	{
		hb_font_destroy(hbFont);
		hbFont = nullptr;
	}
	fEmboldenAdvance = 0.0f;
	fUsingFtFont = false;

	C4FontLoader::DestroyFont(pVectorFont);
	pVectorFont = nullptr;

	// clear font sfcs
	sfcCurrent = nullptr;
	psfcFontData.clear();
	for (auto &glyph : fastGlyphs) glyph.Default();
	extraGlyphs.clear();
	// set default values
	iCurrentSfcX = iCurrentSfcY = iCurrentRowHgt = 0;
	dwDefFontHeight = iLineHgt = iFontHgt = iRasterHgt = 10;
	iBaseline = 8;
	iDescentOverhang = 0;
	iShadowOffset = 0;
	fFontZoom = 1.0f;
	iHSpace = 0;
	iGfxLineHgt = iLineHgt + 1;
	dwWeight = FW_NORMAL;
	fDoShadow = false;
	// font not yet initialized
	FontName.clear();
	id = 0;
#endif
}

/* Text size measurement */
bool CStdFont::GetTextExtent(const char *szText, int32_t &rsx, int32_t &rsy, bool fCheckMarkup)
{
	// safety
	if (!szText) return false;
	assert(IsValidUtf8(szText));
#ifdef USE_CONSOLE
	rsx = rsy = 0;
#else
	// keep track of each row's size (single line = iFontHgt, each additional line adds iLineHgt)
	float fRowWdt = 0.0f, fRowInkWdt = 0.0f, fMaxWdt = 0.0f;
	int iHgt = iFontHgt;
	// ignore any markup
	C4Markup MarkupChecker(false);
	std::string imgTag;
	// go through all text
	while (*szText)
	{
		// ignore markup
		if (fCheckMarkup) MarkupChecker.SkipTags(&szText);
		if (!*szText) break;

		// line break?
		if (*szText == '\n' || (fCheckMarkup && *szText == '|'))
		{
			++szText;
			fMaxWdt = std::max(fMaxWdt, std::max(fRowWdt, fRowInkWdt));
			fRowWdt = fRowInkWdt = 0.0f;
			iHgt += iLineHgt;
			continue;
		}
		// ignore other control characters
		if (static_cast<unsigned char>(*szText) < ' ')
		{
			++szText;
			continue;
		}
		// inline image?
		size_t imgConsumed = 0;
		if (fCheckMarkup && C4TextShaping::TryParseInlineImage(szText, imgTag, imgConsumed))
		{
			int w2, h2;
			if (!GetFontImageSize(imgTag.c_str(), w2, h2))
				{ w2 = 0; h2 = 0; }

			fRowWdt += static_cast<float>(w2);
			fRowInkWdt = std::max(fRowInkWdt, fRowWdt);
			szText += imgConsumed;
			fMaxWdt = std::max(fMaxWdt, std::max(fRowWdt, fRowInkWdt));
			continue;
		}

		// shape maximal plain-text run (markup tags and inline images split runs)
		const char *runStart = szText;
		const char *runEnd = C4TextShaping::ScanPlainTextRun(szText, fCheckMarkup, true);
		szText = runEnd;
		if (!pShapedCache) continue;
		const auto &shapedRun = pShapedCache->ShapeOrLookup(hbFont, hbBuffer, pVectorFont, iRasterHgt, fUsingFtFont, fEmboldenAdvance, runStart, static_cast<size_t>(runEnd - runStart));
		for (const auto &sg : shapedRun.glyphs)
		{
			const GlyphData &g = GetGlyphByIndex(sg.glyphIndex);
			if (g.facet.Surface)
			{
				const float glyphX = fRowWdt + sg.xOffset / fFontZoom;
				const float snappedX = std::floor(glyphX + 0.5f);
				const float inkRight = snappedX + (static_cast<float>(g.bearingX + g.facet.Wdt) + static_cast<float>(iShadowOffset)) / fFontZoom;
				fRowInkWdt = std::max(fRowInkWdt, inkRight);
			}
			fRowWdt += sg.xAdvance / fFontZoom;
		}
		// adjust max row size
		fMaxWdt = std::max(fMaxWdt, std::max(fRowWdt, fRowInkWdt));
	}
	// store output
	rsx = static_cast<int32_t>(std::ceil(fMaxWdt));
	rsy = iHgt;
	// done, success
#endif
	return true;
}

int CStdFont::BreakMessage(const char *szMsg, int iWdt, char *szOut, int iMaxOutLen, bool fCheckMarkup, float fZoom)
{
#ifdef USE_CONSOLE
	return 0;
#else
	// note iMaxOutLen does not include terminating null character
	// safety
	if (!iMaxOutLen) return 0;
	if (!szMsg)
	{
		if (szOut) *szOut=0;
		return 0;
	}
	auto t = BreakMessage(szMsg, iWdt, fCheckMarkup, fZoom);
	auto str = std::get<0>(t);
	auto len = str.copy(szOut, iMaxOutLen);
	szOut[len] = '\0';
	return std::get<1>(t);
#endif
}

int CStdFont::BreakMessage(const char *szMsg, int iWdt, std::string *pOut, bool fCheckMarkup, float fZoom)
{
#ifdef USE_CONSOLE
	return 0;
#else
	if (!szMsg || !pOut) return 0;
	auto t = BreakMessage(szMsg, iWdt, fCheckMarkup, fZoom);
	*pOut = std::move(std::get<0>(t));
	return std::get<1>(t);
#endif
}

// Returns broken message and resulting height.
std::tuple<std::string, int> CStdFont::BreakMessage(const char *szMsg, int iWdt, bool fCheckMarkup, float fZoom)
{
#ifdef USE_CONSOLE
	return std::make_tuple("", 0);
#else
	if (!szMsg) return std::make_tuple("", 0);
	std::string out;
	const char *szPos = szMsg,
	           *szLineStart = szMsg,
	           *szLastBreakPos = szMsg, // points to the char at (whitespace) or after ('-') which text can be broken
	           *szLastEmergencyBreakPos = nullptr; // same, but at last cluster in case no suitable linebreak could be found
	size_t iLastBreakOutLen = 0, iLastEmergencyBreakOutLen = 0; // size of output string at break positions
	const int scaledFontHgt = std::max<int>(1, static_cast<int>(fZoom * iFontHgt));
	const int scaledLineHgt = std::max<int>(1, static_cast<int>(fZoom * iLineHgt));
	float fX = 0.0f,            // current text width at parse pos
	      fXBreak = 0.0f,       // text width as it was at last break pos
	      fXEmergencyBreak = 0.0f; // same, but at last cluster in case no suitable linebreak could be found
	int iHgt = scaledFontHgt;   // total height of output text (1 line = scaledFontHgt, +scaledLineHgt per break)
	bool fIsFirstLineChar = true;
	C4Markup MarkupChecker(false);
	std::string imgTag;

	auto consumeToken = [&](const char *tokStart, const char *tokEnd, float fTokWdt, float fTokOverhang, bool isSpace, bool isHyphen)
	{
		out.append(tokStart, tokEnd - tokStart);
		fX += fTokWdt;
		if (fX + fTokOverhang <= static_cast<float>(iWdt) || fIsFirstLineChar)
		{
			if (isSpace || isHyphen)
			{
				szLastBreakPos = (isSpace && !fIsFirstLineChar) ? tokStart : tokEnd;
				iLastBreakOutLen = out.size();
				fXBreak = fX;
			}
			szLastEmergencyBreakPos = tokEnd;
			fXEmergencyBreak = fX;
			iLastEmergencyBreakOutLen = out.size();
			fIsFirstLineChar = false;
			return;
		}
		// line must be broken now
		if (isSpace)
		{
			szLastBreakPos = tokStart;
			iLastBreakOutLen = out.size();
			fXBreak = fX;
		}
		else if (szLastBreakPos == szLineStart)
		{
			szLastBreakPos = szLastEmergencyBreakPos;
			iLastBreakOutLen = iLastEmergencyBreakOutLen;
			fXBreak = fXEmergencyBreak;
		}
		// insert linebreak at linebreak pos
		if (szLastBreakPos && static_cast<uint8_t>(*szLastBreakPos) < 128 && isspace(static_cast<unsigned char>(*szLastBreakPos)))
			out.at(iLastBreakOutLen - 1) = '\n';
		else
			out.insert(iLastBreakOutLen, 1, '\n');
		fX -= fXBreak;
		szLastBreakPos = szLineStart = tokEnd;
		iHgt += scaledLineHgt;
		fIsFirstLineChar = true;
	};

	while (*szPos)
	{
		const char *szTagStart = szPos;
		if (fCheckMarkup) MarkupChecker.SkipTags(&szPos);
		if (szPos > szTagStart)
			out.append(szTagStart, szPos - szTagStart);
		if (!*szPos) break;

		// manual line break?
		if (*szPos == '\n' || (fCheckMarkup && *szPos == '|'))
		{
			out.push_back(*szPos);
			++szPos;
			fX = 0.0f;
			szLastBreakPos = szLineStart = szPos;
			iHgt += scaledLineHgt;
			fIsFirstLineChar = true;
			continue;
		}

		// other control character?
		if (static_cast<unsigned char>(*szPos) < ' ')
		{
			const char *ctrlStart = szPos;
			++szPos;
			consumeToken(ctrlStart, szPos, 0.0f, 0.0f, false, false);
			continue;
		}

		// inline image?
		size_t imgConsumed = 0;
		if (fCheckMarkup && C4TextShaping::TryParseInlineImage(szPos, imgTag, imgConsumed))
		{
			int iImgWdt, iImgHgt;
			if (!GetFontImageSize(imgTag.c_str(), iImgWdt, iImgHgt))
				iImgWdt = 0;
			const char *imgStart = szPos;
			szPos += imgConsumed;
			consumeToken(imgStart, szPos, fZoom * static_cast<float>(iImgWdt), 0.0f, false, false);
			continue;
		}

		// shape maximal plain-text run and step through HarfBuzz clusters
		// (note: line breaking measures clusters in the unbroken run context; each wrapped line is shaped fresh on draw)
		const char *runStart = szPos;
		const char *runEnd = C4TextShaping::ScanPlainTextRun(szPos, fCheckMarkup, true);
		szPos = runEnd;
		const size_t runLen = static_cast<size_t>(runEnd - runStart);
		if (!pShapedCache)
		{
			consumeToken(runStart, runEnd, 0.0f, 0.0f, false, false);
			continue;
		}
		const auto &shapedRun = pShapedCache->ShapeOrLookup(hbFont, hbBuffer, pVectorFont, iRasterHgt, fUsingFtFont, fEmboldenAdvance, runStart, runLen);
		auto &clusters = pShapedCache->scratchClusters;
		C4TextShaping::BuildClusters(shapedRun.glyphs, runLen, shapedRun.isRtl, clusters);

		if (clusters.empty())
		{
			// fallback if shaper produced no glyphs for non-empty run
			consumeToken(runStart, runEnd, 0.0f, 0.0f, false, false);
			continue;
		}

		for (const auto &cl : clusters)
		{
			float adv = 0.0f;
			float maxRight = 0.0f;
			float localPen = 0.0f;
			for (size_t gi = cl.glyphBegin; gi < cl.glyphEnd; ++gi)
			{
				const C4ShapedGlyph &sg = shapedRun.glyphs[gi];
				const GlyphData &g = GetGlyphByIndex(sg.glyphIndex);
				if (g.facet.Surface)
				{
					const float right = localPen + sg.xOffset + static_cast<float>(g.bearingX + g.facet.Wdt + iShadowOffset);
					maxRight = std::max(maxRight, right);
				}
				localPen += sg.xAdvance;
				adv += sg.xAdvance;
			}
			const float fClWdt = fZoom * adv / fFontZoom;
			const float fClOverhang = std::max(0.0f, fZoom * maxRight / fFontZoom - fClWdt);
			const size_t clLen = cl.byteEnd - cl.byteStart;
			const unsigned char firstByte = (clLen == 1) ? static_cast<unsigned char>(runStart[cl.byteStart]) : 0;
			const bool isSpace = (clLen == 1 && firstByte < 128 && isspace(firstByte) != 0);
			const bool isHyphen = (clLen == 1 && firstByte == '-');
			consumeToken(runStart + cl.byteStart, runStart + cl.byteEnd, fClWdt, fClOverhang, isSpace, isHyphen);
		}
	}
	// return text height
	return std::make_tuple(out, iHgt);
#endif
}

// get message break and pos after message break (UTF-8, markup, inline image, and HarfBuzz shaping aware)
int CStdFont::GetMessageBreak(const char *szMsg, const char **ppNewPos, int iBreakWidth, float fZoom, bool fCheckMarkup)
{
#ifdef USE_CONSOLE
	*ppNewPos = szMsg;
	while (**ppNewPos) ++*ppNewPos;
	return *ppNewPos - szMsg;
#else
	// safety
	if (!szMsg || !*szMsg) { *ppNewPos = szMsg; return 0; }
	const char *szPos = szMsg;
	const char *szLastBreakEnd = nullptr;  // byte end of line at last breakable char
	const char *szLastBreakNext = nullptr; // start of next line after last breakable char
	float fWdt = 0.0f;
	bool hasChar = false;
	C4Markup MarkupChecker(false);
	std::string imgTag;

	while (*szPos)
	{
		const char *szTokenStart = szPos;
		if (fCheckMarkup) MarkupChecker.SkipTags(&szPos);
		if (!*szPos)
		{
			// trailing markup tags only: everything fits
			*ppNewPos = szPos;
			return static_cast<int>(szPos - szMsg);
		}

		// control character?
		if (static_cast<unsigned char>(*szPos) < ' ')
		{
			++szPos;
			hasChar = true;
			continue;
		}

		// inline image?
		size_t imgConsumed = 0;
		if (fCheckMarkup && C4TextShaping::TryParseInlineImage(szPos, imgTag, imgConsumed))
		{
			int iImgWdt, iImgHgt;
			if (!GetFontImageSize(imgTag.c_str(), iImgWdt, iImgHgt))
				iImgWdt = 0;
			const float fImgWdt = fZoom * static_cast<float>(iImgWdt);
			szPos += imgConsumed;
			if (hasChar && fWdt + fImgWdt > static_cast<float>(iBreakWidth))
			{
				if (szLastBreakEnd)
				{
					*ppNewPos = szLastBreakNext;
					return static_cast<int>(szLastBreakEnd - szMsg);
				}
				*ppNewPos = szTokenStart;
				return static_cast<int>(szTokenStart - szMsg);
			}
			fWdt += fImgWdt;
			hasChar = true;
			continue;
		}

		// shape maximal plain-text run (note: GetMessageBreak does not regard manual line breaks)
		const char *runStart = szPos;
		const char *runEnd = C4TextShaping::ScanPlainTextRun(szPos, fCheckMarkup, false);
		szPos = runEnd;
		const size_t runLen = static_cast<size_t>(runEnd - runStart);
		if (!pShapedCache)
		{
			hasChar = true;
			continue;
		}
		const auto &shapedRun = pShapedCache->ShapeOrLookup(hbFont, hbBuffer, pVectorFont, iRasterHgt, fUsingFtFont, fEmboldenAdvance, runStart, runLen);
		auto &clusters = pShapedCache->scratchClusters;
		C4TextShaping::BuildClusters(shapedRun.glyphs, runLen, shapedRun.isRtl, clusters);

		if (clusters.empty())
		{
			hasChar = true;
			continue;
		}

		for (size_t ci = 0; ci < clusters.size(); ++ci)
		{
			const auto &cl = clusters[ci];
			float adv = 0.0f;
			float maxRight = 0.0f;
			float localPen = 0.0f;
			for (size_t gi = cl.glyphBegin; gi < cl.glyphEnd; ++gi)
			{
				const C4ShapedGlyph &sg = shapedRun.glyphs[gi];
				const GlyphData &g = GetGlyphByIndex(sg.glyphIndex);
				if (g.facet.Surface)
				{
					const float right = localPen + sg.xOffset + static_cast<float>(g.bearingX + g.facet.Wdt + iShadowOffset);
					maxRight = std::max(maxRight, right);
				}
				localPen += sg.xAdvance;
				adv += sg.xAdvance;
			}
			const float fClWdt = fZoom * adv / fFontZoom;
			const float fClOverhang = std::max(0.0f, fZoom * maxRight / fFontZoom - fClWdt);
			const char *clStart = runStart + cl.byteStart;
			const char *clEnd = runStart + cl.byteEnd;
			const char *clTokenStart = (ci == 0) ? szTokenStart : clStart;
			const size_t clLen = cl.byteEnd - cl.byteStart;
			const unsigned char firstByte = (clLen == 1) ? static_cast<unsigned char>(*clStart) : 0;
			const bool isSpace = (clLen == 1 && firstByte < 128 && isspace(firstByte) != 0);
			const bool isHyphen = (clLen == 1 && firstByte == '-');

			if (hasChar && fWdt + fClWdt + fClOverhang > static_cast<float>(iBreakWidth))
			{
				if (isSpace)
				{
					*ppNewPos = clEnd;
					return static_cast<int>(clStart - szMsg);
				}
				if (szLastBreakEnd)
				{
					*ppNewPos = szLastBreakNext;
					return static_cast<int>(szLastBreakEnd - szMsg);
				}
				*ppNewPos = clTokenStart;
				return static_cast<int>(clTokenStart - szMsg);
			}

			fWdt += fClWdt;
			if (isSpace)
			{
				if (hasChar)
				{
					szLastBreakEnd = clStart;
					szLastBreakNext = clEnd;
				}
			}
			else if (isHyphen)
			{
				szLastBreakEnd = clEnd;
				szLastBreakNext = clEnd;
			}
			hasChar = true;
		}
	}

	// Entire string fits on one line
	*ppNewPos = szPos;
	return static_cast<int>(szPos - szMsg);
#endif
}




/* Text drawing */


void CStdFont::DrawText(C4Surface * sfcDest, float iX, float iY, uint32_t dwColor, const char *szText, uint32_t dwFlags, C4Markup &Markup, float fZoom)
{
#ifndef USE_CONSOLE
	assert(IsValidUtf8(szText));
	// set blit color
	uint32_t dwOldModClr;
	bool fWasModulated = C4Application::Instance().pDraw->GetBlitModulation(dwOldModClr);
	if (fWasModulated) ModulateClr(dwColor, dwOldModClr);
	// get alpha fade percentage
	uint32_t dwAlphaMod = std::min<uint32_t>(((dwColor >> 0x18) * 0xff) / 0xaf, 255) << 0x18 | 0xffffff;

	// adjust text starting position (horizontal only)
	if (dwFlags & STDFONT_CENTERED)
	{
		int32_t sx, sy;
		GetTextExtent(szText, sx, sy, !(dwFlags & STDFONT_NOMARKUP));
		iX -= std::floor(fZoom * sx * 0.5f);
	}
	else if (dwFlags & STDFONT_RIGHTALGN)
	{
		int32_t sx, sy;
		GetTextExtent(szText, sx, sy, !(dwFlags & STDFONT_NOMARKUP));
		iX -= std::ceil(fZoom * sx);
	}
	// fUIZoom converts UI pixels to target coordinates; fZoom converts texture pixels
	const float fUIZoom = fZoom;
	fZoom /= fFontZoom;

	struct PendingItem
	{
		C4Facet facet;
		std::string imgTag;
		float x{0.0f}, y{0.0f}, w{0.0f}, h{0.0f};
		uint32_t color{0};
		bool modulateImage{false};
		bool hasTransform{false};
		C4DrawTransform transform;
	};
	std::vector<PendingItem> items;
	items.reserve(64);

	// set start markup transformation
	bool fUseMarkupTransform = !Markup.Clean();
	// Snap glyphs to screen pixels if texture pixels map 1:1 to screen pixels.
	// The target may be zoomed (e.g. GUI drawn zoomed), so snap in screen space.
	ZoomData DrawZoom;
	C4Application::Instance().pDraw->GetZoom(&DrawZoom);
	const float fScreenZoom = DrawZoom.Zoom > 0.0f ? DrawZoom.Zoom : 1.0f;
	const bool fSnapToPixels = std::fabs(fZoom * fScreenZoom - 1.0f) < 0.001f;
	auto snapX = [&](float x) { return std::floor((x - DrawZoom.X) * fScreenZoom + 0.5f) / fScreenZoom + DrawZoom.X; };
	auto snapY = [&](float y) { return std::floor((y - DrawZoom.Y) * fScreenZoom + 0.5f) / fScreenZoom + DrawZoom.Y; };
	const float fBaseY = fSnapToPixels ? snapY(iY) : iY;
	// Consistent vertical pivot for italic shear across the whole line so baseline stays level
	const float fItalicPivotY = fBaseY + static_cast<float>(iBaseline) * fZoom - static_cast<float>(iFontHgt) * 0.25f * fUIZoom;

	const bool fCheckMarkup = (~dwFlags & STDFONT_NOMARKUP) != 0;
	float penX = iX;
	std::string imgTag;
	while (*szText)
	{
		// ignore system characters
		if (static_cast<unsigned char>(*szText) < ' ')
		{
			++szText;
			continue;
		}
		// apply markup
		if (fCheckMarkup && *szText == '<')
		{
			if (Markup.Read(&szText))
			{
				fUseMarkupTransform = true;
				continue;
			}
		}

		// custom image?
		size_t imgConsumed = 0;
		if (fCheckMarkup && C4TextShaping::TryParseInlineImage(szText, imgTag, imgConsumed))
		{
			szText += imgConsumed;
			int imgW, imgH;
			if (!GetFontImageSize(imgTag.c_str(), imgW, imgH))
				continue;

			PendingItem item;
			item.imgTag = imgTag;
			item.w = static_cast<float>(imgW) * fUIZoom;
			item.h = static_cast<float>(imgH) * fUIZoom;
			item.x = fSnapToPixels ? snapX(penX) : penX;
			item.y = fBaseY + (static_cast<float>(iGfxLineHgt) * fZoom - item.h) * 0.5f;
			if ((dwColor >> 0x18) >= 0xaf)
			{
				item.modulateImage = false;
				item.color = dwColor;
			}
			else
			{
				item.modulateImage = true;
				item.color = (dwColor & 0xff000000) | 0xffffff;
			}
			if (fUseMarkupTransform)
			{
				uint32_t dwBlitClr = dwColor;
				item.transform.Set(1, 0, 0, 0, 1, 0, 0, 0, 1);
				Markup.Apply(item.transform, dwBlitClr);
				if (dwBlitClr != dwColor) ModulateClrA(dwBlitClr, dwAlphaMod);
				item.color = dwBlitClr;
				item.modulateImage = true;
				item.hasTransform = true;
				const float fOffX = item.x + item.w * 0.5f;
				const float fOffY = item.y + item.h * 0.5f;
				item.transform.mat[2] += fOffX - fOffX * item.transform.mat[0] - fOffY * item.transform.mat[1];
				item.transform.mat[5] += fOffY - fOffX * item.transform.mat[3] - fOffY * item.transform.mat[4];
			}
			items.push_back(std::move(item));
			penX += static_cast<float>(imgW) * fUIZoom;
			continue;
		}

		// shape maximal plain-text run (DrawText is single-line; '|' is not a break here)
		const char *runStart = szText;
		const char *runEnd = C4TextShaping::ScanPlainTextRun(szText, fCheckMarkup, false);
		szText = runEnd;
		if (!pShapedCache) continue;
		const auto &shapedRun = pShapedCache->ShapeOrLookup(hbFont, hbBuffer, pVectorFont, iRasterHgt, fUsingFtFont, fEmboldenAdvance, runStart, static_cast<size_t>(runEnd - runStart));
		for (const auto &sg : shapedRun.glyphs)
		{
			const GlyphData &g = GetGlyphByIndex(sg.glyphIndex);
			if (g.facet.Surface)
			{
				PendingItem item;
				item.facet = g.facet;
				item.w = static_cast<float>(g.facet.Wdt) * fZoom;
				item.h = static_cast<float>(g.facet.Hgt) * fZoom;
				const float glyphX = penX + sg.xOffset * fZoom;
				item.x = (fSnapToPixels ? snapX(glyphX) : glyphX) + static_cast<float>(g.bearingX) * fZoom;
				item.y = fBaseY + (static_cast<float>(iBaseline - g.bearingY) - sg.yOffset) * fZoom;
				item.color = dwColor;
				if (fUseMarkupTransform)
				{
					uint32_t dwBlitClr = dwColor;
					item.transform.Set(1, 0, 0, 0, 1, 0, 0, 0, 1);
					Markup.Apply(item.transform, dwBlitClr);
					if (dwBlitClr != dwColor) ModulateClrA(dwBlitClr, dwAlphaMod);
					item.color = dwBlitClr;
					item.hasTransform = true;
					const float fOffX = item.x + item.w * 0.5f;
					const float fOffY = fItalicPivotY;
					item.transform.mat[2] += fOffX - fOffX * item.transform.mat[0] - fOffY * item.transform.mat[1];
					item.transform.mat[5] += fOffY - fOffX * item.transform.mat[3] - fOffY * item.transform.mat[4];
				}
				items.push_back(std::move(item));
			}
			penX += sg.xAdvance * fZoom;
		}
	}

	// Pass 1: draw crisp drop shadows behind the entire line so neighboring
	// glyphs' shadows never darken adjacent foreground pixels
	if (fDoShadow)
	{
		const float shadowOff = static_cast<float>(iShadowOffset) * fZoom;
		for (const auto &item : items)
		{
			if (!item.imgTag.empty()) continue;
			const uint32_t textAlpha = (item.color >> 24) & 0xffu;
			const uint32_t shadowAlpha = (textAlpha * 225u) / 255u;
			if (!shadowAlpha) continue;
			C4Application::Instance().pDraw->ActivateBlitModulation(shadowAlpha << 24);
			if (item.hasTransform)
			{
				C4DrawTransform shadowTrf = item.transform;
				shadowTrf.mat[2] += shadowOff;
				shadowTrf.mat[5] += shadowOff;
				C4Application::Instance().pDraw->Blit(item.facet.Surface, float(item.facet.X), float(item.facet.Y), float(item.facet.Wdt), float(item.facet.Hgt),
				            sfcDest, item.x, item.y, item.w, item.h, true, &shadowTrf);
			}
			else
			{
				C4Application::Instance().pDraw->Blit(item.facet.Surface, float(item.facet.X), float(item.facet.Y), float(item.facet.Wdt), float(item.facet.Hgt),
				            sfcDest, item.x + shadowOff, item.y + shadowOff, item.w, item.h, true, nullptr);
			}
		}
	}

	// Pass 2: draw foreground glyphs and inline images
	for (auto &item : items)
	{
		if (!item.imgTag.empty())
		{
			if (item.modulateImage)
				C4Application::Instance().pDraw->ActivateBlitModulation(item.color);
			else
				C4Application::Instance().pDraw->DeactivateBlitModulation();
			C4Facet fct;
			fct.Set(sfcDest, item.x, item.y, item.w, item.h);
			pCustomImages->DrawFontImage(item.imgTag.c_str(), fct, item.hasTransform ? &item.transform : nullptr);
		}
		else
		{
			C4Application::Instance().pDraw->ActivateBlitModulation(item.color);
			C4Application::Instance().pDraw->Blit(item.facet.Surface, float(item.facet.X), float(item.facet.Y), float(item.facet.Wdt), float(item.facet.Hgt),
			            sfcDest, item.x, item.y, item.w, item.h, true, item.hasTransform ? &item.transform : nullptr);
		}
	}

	// reset blit modulation
	if (fWasModulated)
		C4Application::Instance().pDraw->ActivateBlitModulation(dwOldModClr);
	else
		C4Application::Instance().pDraw->DeactivateBlitModulation();
#endif
}

bool CStdFont::GetFontImageSize(const char* szTag, int& width, int& height) const
{
#ifdef USE_CONSOLE
	width = height = 0;
#else
	const float aspect = pCustomImages ? pCustomImages->GetFontImageAspect(szTag) : -1.0f;

	// aspect < 0 means there is no such image
	if (aspect < 0.0f) return false;

	// image found: adjust aspect by font height and calc appropriate width
	height = iFontHgt + fDoShadow;
	width = static_cast<int>(height * aspect + 0.5f);

	// make images not ridiciously wide
	if(width > height)
	{
		float scale = static_cast<float>(height)/static_cast<float>(width);

		width = height;//static_cast<int32_t>(width*scale + 0.5f);
		height = static_cast<int32_t>(height*scale + 0.5f);
	}
#endif

	return true;
}
