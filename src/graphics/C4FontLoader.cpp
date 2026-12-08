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

#ifdef _WIN32
#include "platform/C4windowswrapper.h"
#endif

#include <cmath>
#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_SYNTHESIS_H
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
	FT_Library library;
	FT_Face face;
	StdBuf Data;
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
		throw std::runtime_error(std::string("Cannot load font: ") + FormatString("%d",e).c_str());
#else
		//FIXME: get path name from OS
		// Initialize Freetype
		if (FT_Init_FreeType(&library))
			throw std::runtime_error("Cannot init Freetype");
		// Load the font
		FT_Error e;
		if ((e=FT_New_Face(library, FontFaceName, 0, &face)))
			throw std::runtime_error(std::string("Cannot load ") + FontFaceName + ": " + FormatString("%d",e).c_str());
#endif
	}
	CStdVectorFont(const StdBuf & FontData) : Data(FontData), RefCnt(1)
	{
		// Initialize Freetype
		if (FT_Init_FreeType(&library))
			throw std::runtime_error("Cannot init Freetype");
		// Load the font from our own copy: FreeType keeps reading the buffer as long as the face exists
		FT_Error e;
		if ((e=FT_New_Memory_Face(library, static_cast<const FT_Byte *>(Data.getData()), Data.getSize(), 0, &face)))
			throw std::runtime_error(std::string("Cannot load font: ") + FormatString("%d",e).c_str());
	}
	~CStdVectorFont()
	{
		FT_Done_Face(face);
		FT_Done_FreeType(library);
	}
	operator FT_Face () { return face; }
	FT_Face operator -> () { return face; }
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
	fHasKerning = false;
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

bool CStdFont::AddRenderedChar(uint32_t dwChar, GlyphData &rTarget)
{
	if (!pVectorFont) return false;
	rTarget.Default();
	rTarget.rendered = true;
	// Freetype character rendering
	FT_Set_Pixel_Sizes(*pVectorFont, iRasterHgt, iRasterHgt);
	FT_Set_Transform(*pVectorFont, nullptr, nullptr);

	const FT_UInt glyphIndex = FT_Get_Char_Index(*pVectorFont, dwChar);
	rTarget.glyphIndex = glyphIndex;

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
	// Record accurate typographic metrics independent of bitmap bounding box
	if (!doEmbolden && slot->linearHoriAdvance)
		rTarget.advanceX = static_cast<float>(slot->linearHoriAdvance) / 65536.0f;
	else
		rTarget.advanceX = static_cast<float>(slot->advance.x) / 64.0f;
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

const CStdFont::GlyphData &CStdFont::GetUnicodeGlyphData(uint32_t c)
{
	// find/add glyph in map
	GlyphData &rGlyph = unicodeGlyphs[c];
	// create character on the fly if necessary and possible
	if (!rGlyph.rendered) AddRenderedChar(c, rGlyph);
	return rGlyph;
}

float CStdFont::GetKerning(uint32_t prevGlyphIndex, uint32_t curGlyphIndex)
{
	if (!fHasKerning || !prevGlyphIndex || !curGlyphIndex || !pVectorFont)
		return 0.0f;
	const uint64_t key = (static_cast<uint64_t>(prevGlyphIndex) << 32) | static_cast<uint64_t>(curGlyphIndex);
	auto it = kerningCache.find(key);
	if (it != kerningCache.end())
		return it->second;
	FT_Set_Pixel_Sizes(*pVectorFont, iRasterHgt, iRasterHgt);
	FT_Vector delta{};
	float kern = 0.0f;
	if (FT_Get_Kerning(*pVectorFont, prevGlyphIndex, curGlyphIndex, FT_KERNING_UNFITTED, &delta) == 0)
		kern = static_cast<float>(delta.x) / 64.0f;
	kerningCache.emplace(key, kern);
	return kern;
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
	fHasKerning = (FT_HAS_KERNING(*pVectorFont) != 0);
	// Get vertical metrics: separate glyph height (iFontHgt) from multi-line advance (iLineHgt)
	// with comfortable ~1.35x line spacing. Line 0 occupies [0, iFontHgt] so single-line 1em
	// controls never clip or trigger scrollbars, while consecutive lines advance by iLineHgt.
	// Rendering metrics are in texture pixels, layout metrics (iFontHgt, iLineHgt) in UI pixels.
	const int iTexFontHgt = std::max<int>(1, (VectorFont->ascender - VectorFont->descender) * iRasterHgt / VectorFont->units_per_EM);
	iFontHgt = std::max<int>(1, (VectorFont->ascender - VectorFont->descender) * dwHeight / VectorFont->units_per_EM);
	iLineHgt = std::max<int>(iFontHgt, static_cast<int>(std::lround(iFontHgt * 1.35f)));
	iBaseline = (VectorFont->ascender * iRasterHgt + VectorFont->units_per_EM / 2) / VectorFont->units_per_EM;
	iGfxLineHgt = iTexFontHgt + iShadowOffset; // vertical shadow

	// loop through all ASCII printable characters and prepare them
	// Non-ASCII Unicode characters will be created on the fly
	int cMax = 127;
	for (int c = ' '; c <= cMax; ++c)
	{
		if (!AddRenderedChar(c, asciiGlyphs[c - ' ']))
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
	const int32_t capHgt = asciiGlyphs['H' - ' '].bearingY;
	if (capHgt > 0 && capHgt < iTexFontHgt)
	{
		const int32_t opticalBaseline = (iTexFontHgt + capHgt + 1) / 2;
		if (opticalBaseline > iBaseline)
			iBaseline = std::min<int32_t>(opticalBaseline, iTexFontHgt - 1);
	}
#endif
}

void CStdFont::Clear()
{
#ifndef USE_CONSOLE
	C4FontLoader::DestroyFont(pVectorFont);
	pVectorFont = nullptr;

	// clear font sfcs
	sfcCurrent = nullptr;
	psfcFontData.clear();
	for (auto &glyph : asciiGlyphs) glyph.Default();
	unicodeGlyphs.clear();
	kerningCache.clear();
	// set default values
	iCurrentSfcX = iCurrentSfcY = iCurrentRowHgt = 0;
	dwDefFontHeight = iLineHgt = iFontHgt = iRasterHgt = 10;
	iBaseline = 8;
	iShadowOffset = 0;
	fFontZoom = 1.0f;
	iHSpace = 0;
	iGfxLineHgt = iLineHgt + 1;
	dwWeight = FW_NORMAL;
	fDoShadow = false;
	fHasKerning = false;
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
	uint32_t prevGlyph = 0;
	// ignore any markup
	C4Markup MarkupChecker(false);
	// go through all text
	while (*szText)
	{
		// ignore markup
		if (fCheckMarkup) MarkupChecker.SkipTags(&szText);
		// done? (must check before GetNextCharacter, which advances past '\0')
		if (!*szText) break;
		// get current char
		uint32_t c = GetNextCharacter(&szText);
		// line break?
		if (c == '\n' || (fCheckMarkup && c == '|'))
		{
			fMaxWdt = std::max(fMaxWdt, std::max(fRowWdt, fRowInkWdt));
			fRowWdt = fRowInkWdt = 0.0f;
			prevGlyph = 0;
			iHgt += iLineHgt;
			continue;
		}
		// ignore system characters
		if (c < ' ') continue;
		// image?
		int iImgLgt;
		if (fCheckMarkup && c == '{' && szText[0] == '{' && szText[1] != '{' && (iImgLgt = SCharPos('}', szText + 1)) > 0 && szText[iImgLgt + 2] == '}')
		{
			std::string imgbuf(szText + 1, iImgLgt);

			int w2, h2;
			if (!GetFontImageSize(imgbuf.c_str(), w2, h2))
				{ w2 = 0; h2 = 0; }

			fRowWdt += static_cast<float>(w2);
			fRowInkWdt = std::max(fRowInkWdt, fRowWdt);
			prevGlyph = 0;
			// skip image tag
			szText += iImgLgt + 3;
		}
		else
		{
			// regular char
			const GlyphData &g = GetGlyphData(c);
			fRowWdt += GetKerning(prevGlyph, g.glyphIndex) / fFontZoom;
			if (g.facet.Surface)
			{
				const float snappedX = std::floor(fRowWdt + 0.5f);
				const float inkRight = snappedX + (static_cast<float>(g.bearingX + g.facet.Wdt) + static_cast<float>(iShadowOffset)) / fFontZoom;
				fRowInkWdt = std::max(fRowInkWdt, inkRight);
			}
			fRowWdt += g.advanceX / fFontZoom;
			prevGlyph = g.glyphIndex;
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
	uint32_t c;
	const char *szPos = szMsg,   // current parse position in the text
	           *szLastBreakPos = szMsg, // points to the char after at (whitespace) or after ('-') which text can be broken
	           *szLastEmergenyBreakPos = nullptr, // same, but at last char in case no suitable linebreak could be found
	           *szLastPos;              // last position until which buffer has been transferred to output
	size_t iLastBreakOutLen = 0, iLastEmergencyBreakOutLen = 0; // size of output string at break positions
	const int scaledFontHgt = std::max<int>(1, static_cast<int>(fZoom * iFontHgt));
	const int scaledLineHgt = std::max<int>(1, static_cast<int>(fZoom * iLineHgt));
	float fX = 0.0f,            // current text width at parse pos
	      fXBreak = 0.0f,       // text width as it was at last break pos
	      fXEmergencyBreak = 0.0f; // same, but at last char in case no suitable linebreak could be found
	int iHgt = scaledFontHgt;   // total height of output text (1 line = scaledFontHgt, +scaledLineHgt per break)
	uint32_t prevGlyph = 0;
	bool fIsFirstLineChar = true;
	// ignore any markup
	C4Markup MarkupChecker(false);
	// go through all text
	while (*(szLastPos = szPos))
	{
		// ignore markup
		if (fCheckMarkup) MarkupChecker.SkipTags(&szPos);
		// done? (must check before GetNextCharacter, which advances past '\0')
		if (!*szPos) break;
		// get current char
		c = GetNextCharacter(&szPos);
		// manual break?
		float fCharWdt = 0.0f;
		float fCharOverhang = 0.0f;
		if (c != '\n' && (!fCheckMarkup || c != '|'))
		{
			// image?
			int iImgLgt;
			if (fCheckMarkup && c == '{' && szPos[0] == '{' && szPos[1] != '{' && (iImgLgt = SCharPos('}', szPos + 1)) > 0 && szPos[iImgLgt + 2] == '}')
			{
				std::string imgbuf(szPos + 1, iImgLgt);

				int iImgWdt, iImgHgt;
				if (!GetFontImageSize(imgbuf.c_str(), iImgWdt, iImgHgt))
					iImgWdt = 0;
				fCharWdt = fZoom * static_cast<float>(iImgWdt);
				prevGlyph = 0;

				// skip image tag
				szPos += iImgLgt + 3;
			}
			else
			{
				// regular char
				if (c >= ' ')
				{
					const GlyphData &g = GetGlyphData(c);
					const float kern = GetKerning(prevGlyph, g.glyphIndex);
					fCharWdt = fZoom * (kern + g.advanceX) / fFontZoom;
					if (g.facet.Surface)
					{
						const float rightExtent = fZoom * (kern + static_cast<float>(g.bearingX + g.facet.Wdt) + static_cast<float>(iShadowOffset)) / fFontZoom;
						fCharOverhang = std::max(0.0f, rightExtent - fCharWdt);
					}
					prevGlyph = g.glyphIndex;
				}
				else
				{
					fCharWdt = 0.0f; // ctrl char
					prevGlyph = 0;
				}
			}
			// add chars to output
			out.append(szLastPos, szPos - szLastPos);
			// add to line; always add one char at minimum
			fX += fCharWdt;
			if (fX + fCharOverhang <= static_cast<float>(iWdt) || fIsFirstLineChar)
			{
				// check whether linebreak possibility shall be marked here
				if (c < 256 && (isspace(static_cast<unsigned char>(c)) || c == '-'))
				{
					szLastBreakPos = szPos;
					iLastBreakOutLen = out.size();
					// space: Break directly at space if it isn't the first char here
					// first char spaces must remain, in case the output area is just one char width
					if (c != '-' && !fIsFirstLineChar) --szLastBreakPos; // because c<256, the character length can be safely assumed to be 1 here
					fXBreak = fX;
				}
				// always mark emergency break after char that fitted the line
				szLastEmergenyBreakPos = szPos;
				fXEmergencyBreak = fX;
				iLastEmergencyBreakOutLen = out.size();
				// line OK; continue filling it
				fIsFirstLineChar = false;
				continue;
			}
			// line must be broken now
			// check if a linebreak is possible directly here, because it's a space
			// only check for space and not for other breakable characters (such as '-'), because the break would happen after those characters instead of at them
			if (c < 128 && isspace(static_cast<unsigned char>(c)))
			{
				szLastBreakPos = szPos - 1;
				iLastBreakOutLen = out.size();
				fXBreak = fX;
			}
			// if there was no linebreak, do it at emergency pos
			else if (szLastBreakPos == szMsg)
			{
				szLastBreakPos = szLastEmergenyBreakPos;
				iLastBreakOutLen = iLastEmergencyBreakOutLen;
				fXBreak = fXEmergencyBreak;
			}
			// insert linebreak at linebreak pos
			// was it a space? Then just overwrite space with a linebreak
			if (static_cast<uint8_t>(*szLastBreakPos) < 128 && isspace(static_cast<unsigned char>(*szLastBreakPos)))
				out.at(iLastBreakOutLen - 1) = '\n';
			else
			{
				// otherwise, insert line break
				out.insert(iLastBreakOutLen, 1, '\n');
			}
			// calc next line usage
			fX -= fXBreak;
			prevGlyph = 0;
		}
		else
		{
			// a static linebreak: Everything's well; this just resets the line width
			fX = 0.0f;
			prevGlyph = 0;
			// add to output
			out.append(szLastPos, szPos - szLastPos);
		}
		// forced or manual line break: set new line beginning to char after line break
		szLastBreakPos = szMsg = szPos;
		// manual line break or line width overflow: add char to next line
		iHgt += scaledLineHgt;
		fIsFirstLineChar = true;
	}
	// transfer final data to buffer (any missing markup)
	out.append(szLastPos, szPos - szLastPos);
	// return text height
	return std::make_tuple(out, iHgt);
#endif
}

// get message break and pos after message break (UTF-8, markup, inline image, and kerning aware)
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
	uint32_t prevGlyph = 0;
	bool hasChar = false;
	C4Markup MarkupChecker(false);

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
		const char *szCharStart = szPos;
		uint32_t c = GetNextCharacter(&szPos);

		float fCharWdt = 0.0f;
		float fCharOverhang = 0.0f;
		int iImgLgt;
		if (fCheckMarkup && c == '{' && szPos[0] == '{' && szPos[1] != '{' && (iImgLgt = SCharPos('}', szPos + 1)) > 0 && szPos[iImgLgt + 2] == '}')
		{
			std::string imgbuf(szPos + 1, iImgLgt);
			int iImgWdt, iImgHgt;
			if (!GetFontImageSize(imgbuf.c_str(), iImgWdt, iImgHgt))
				iImgWdt = 0;
			fCharWdt = fZoom * static_cast<float>(iImgWdt);
			prevGlyph = 0;
			szPos += iImgLgt + 3;
		}
		else if (c >= ' ')
		{
			const GlyphData &g = GetGlyphData(c);
			const float kern = GetKerning(prevGlyph, g.glyphIndex);
			fCharWdt = fZoom * (kern + g.advanceX) / fFontZoom;
			if (g.facet.Surface)
			{
				const float rightExtent = fZoom * (kern + static_cast<float>(g.bearingX + g.facet.Wdt) + static_cast<float>(iShadowOffset)) / fFontZoom;
				fCharOverhang = std::max(0.0f, rightExtent - fCharWdt);
			}
			prevGlyph = g.glyphIndex;
		}
		else
		{
			prevGlyph = 0;
		}

		if (hasChar && fWdt + fCharWdt + fCharOverhang > static_cast<float>(iBreakWidth))
		{
			// Line overflowed: break at current space, previous break opportunity, or emergency before this char
			if (c < 128 && isspace(static_cast<unsigned char>(c)))
			{
				*ppNewPos = szPos;
				return static_cast<int>(szCharStart - szMsg);
			}
			if (szLastBreakEnd)
			{
				*ppNewPos = szLastBreakNext;
				return static_cast<int>(szLastBreakEnd - szMsg);
			}
			*ppNewPos = szTokenStart;
			return static_cast<int>(szTokenStart - szMsg);
		}

		fWdt += fCharWdt;
		if (c < 128 && isspace(static_cast<unsigned char>(c)))
		{
			if (hasChar)
			{
				szLastBreakEnd = szCharStart;
				szLastBreakNext = szPos;
			}
		}
		else if (c == '-')
		{
			szLastBreakEnd = szPos;
			szLastBreakNext = szPos;
		}
		hasChar = true;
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

	float penX = iX;
	uint32_t prevGlyph = 0;
	uint32_t c;
	while ((c = GetNextCharacter(&szText)))
	{
		// ignore system characters
		if (c < ' ') continue;
		// apply markup
		if (c == '<' && (~dwFlags & STDFONT_NOMARKUP))
		{
			if (Markup.Read(&--szText))
			{
				fUseMarkupTransform = true;
				continue;
			}
			++szText;
		}

		// custom image?
		int iImgLgt;
		if (c == '{' && szText[0] == '{' && szText[1] != '{' && (iImgLgt = SCharPos('}', szText + 1)) > 0 && szText[iImgLgt + 2] == '}' && !(dwFlags & STDFONT_NOMARKUP))
		{
			std::string imgbuf(szText + 1, iImgLgt);
			szText += iImgLgt + 3;
			int imgW, imgH;
			if (!GetFontImageSize(imgbuf.c_str(), imgW, imgH))
				continue;

			PendingItem item;
			item.imgTag = std::move(imgbuf);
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
			prevGlyph = 0;
			continue;
		}

		// regular char
		const GlyphData &g = GetGlyphData(c);
		penX += GetKerning(prevGlyph, g.glyphIndex) * fZoom;
		prevGlyph = g.glyphIndex;

		if (g.facet.Surface)
		{
			PendingItem item;
			item.facet = g.facet;
			item.w = static_cast<float>(g.facet.Wdt) * fZoom;
			item.h = static_cast<float>(g.facet.Hgt) * fZoom;
			item.x = (fSnapToPixels ? snapX(penX) : penX) + static_cast<float>(g.bearingX) * fZoom;
			item.y = fBaseY + static_cast<float>(iBaseline - g.bearingY) * fZoom;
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

		penX += g.advanceX * fZoom;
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
