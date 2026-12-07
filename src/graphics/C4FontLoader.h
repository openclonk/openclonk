/*
 * OpenClonk, http://www.openclonk.org
 *
 * Copyright (c) 2003-2009, RedWolf Design GmbH, http://www.clonk.de/
 * Copyright (c) 2010-2016, The OpenClonk Team and contributors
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

#ifndef INC_STDFONT
#define INC_STDFONT

#include "C4ForbidLibraryCompilation.h"
#include "lib/C4Markup.h"
#include "graphics/C4Facet.h"
#include "graphics/C4Surface.h"
#include "graphics/C4FontLoaderCustomImages.h"

#include <unordered_map>

// Font rendering flags
#define STDFONT_CENTERED    0x0001
#define STDFONT_TWOSIDED    0x0002
#define STDFONT_FILTERED    0x0004
#define STDFONT_RIGHTALGN   0x0008
#define STDFONT_SHADOW      0x0010
#define STDFONT_NOMARKUP    0x0020

#ifndef FW_NORMAL
#define FW_NORMAL 400
#define FW_MEDIUM 500
#define FW_SEMIBOLD 600
#define FW_BOLD 700
#endif

class C4Markup;
class CStdVectorFont;

// font loader
class C4FontLoader
{
public:
	// enum of different fonts used in the clonk engine
	enum FontType { C4FT_Log, C4FT_MainSmall, C4FT_Main, C4FT_Caption, C4FT_Title };

	C4FontLoader() = default; // ctor
	~C4FontLoader() { Clear(); } // dtor

	void Clear();                   // clear loaded fonts
	// init a font class of the given type
	// iSize is always the size of the normal font, which is adjusted for larger (title) and smaller (log) font types
	// iSize is in UI pixels; glyphs are rendered at iSize*fTextureZoom screen pixels so text stays sharp when the UI is drawn zoomed
	bool InitFont(CStdFont * Font, const char *szFontName, FontType eType, int32_t iSize, C4GroupSet *pGfxGroups, bool fDoShadow=true, float fTextureZoom=1.0f);

protected:
#ifndef USE_CONSOLE
	CStdVectorFont * pLastUsedFont{nullptr}; // cache
	std::string LastUsedName;
	int32_t LastUsedGrpID{0};

	CStdVectorFont * CreateFont(StdBuf & Data);
	CStdVectorFont * CreateFont(const char *szFaceName);
	void DestroyFont(CStdVectorFont * pFont);
	friend class CStdFont;
#endif
};

extern C4FontLoader FontLoader;

class CStdFont
{
public:
	typedef CStdFontCustomImages CustomImages;
	int id;                // used by the engine to keep track of where the font came from

protected:
#ifndef USE_CONSOLE
	uint32_t dwDefFontHeight; // configured font size (in UI pixels)
	int iRasterHgt;        // size the glyphs are rendered at (dwDefFontHeight * fFontZoom)
	std::string FontName; // used font name (or surface file name)

	std::vector<std::unique_ptr<C4Surface>> psfcFontData; // font resource surfaces - additional surfaces created as needed
	int iSfcSizes;          // size for font surfaces
	float fFontZoom;        // texture pixels per UI pixel

	C4Surface *sfcCurrent;  // current surface font data can be written to at runtime
	int32_t iCurrentSfcX, iCurrentSfcY; // current character rendering position
	int32_t iCurrentRowHgt; // tallest glyph packed in the current atlas row

	int iHSpace; // horizontal space to be added between two characters (kept for legacy IsSameAsID)
	int iGfxLineHgt; // height of characters; may be larger than line height (in texture pixels)
	int iBaseline; // distance from top of line to font baseline (in texture pixels)
	int iShadowOffset; // shadow offset (in texture pixels); 0 if not shadowed
	uint32_t dwWeight; // font weight (usually FW_NORMAL or FW_BOLD)
	bool fDoShadow; // if the font is shadowed
	bool fHasKerning; // whether the underlying vector font provides kerning pairs

	struct GlyphData
	{
		C4Facet facet;         // tight glyph rect in atlas surface; Surface == nullptr for empty glyphs
		bool rendered{false};  // whether AddRenderedChar has been attempted
		uint32_t glyphIndex{0};// FreeType glyph index (for kerning)
		float advanceX{0.0f};  // horizontal pen advance in pixels
		int32_t bearingX{0};   // signed horizontal offset from pen X to left edge of facet
		int32_t bearingY{0};   // signed vertical offset from baseline to top edge of facet

		void Default()
		{
			facet.Default();
			rendered = false;
			glyphIndex = 0;
			advanceX = 0.0f;
			bearingX = 0;
			bearingY = 0;
		}
	};

	GlyphData asciiGlyphs[128 - ' ']; // cached metrics and texture coordinates of ASCII letters
	std::unordered_map<uint32_t, GlyphData> unicodeGlyphs; // cached metrics and texture coordinates of Unicode letters
	std::unordered_map<uint64_t, float> kerningCache; // cached kerning deltas keyed by (prevGlyph << 32) | curGlyph

	CustomImages *pCustomImages; // callback class for custom images

	CStdVectorFont *pVectorFont; // class assumed to be held externally!

	bool AddSurface(bool fKeepLocked = false);
	bool CheckRenderedCharSpace(uint32_t iCharWdt, uint32_t iCharHgt);
	bool AddRenderedChar(uint32_t dwChar, GlyphData &rTarget);

	const GlyphData &GetGlyphData(uint32_t c)
	{
		if (c >= ' ' && c < 128) return asciiGlyphs[c - ' '];
		return GetUnicodeGlyphData(c);
	}
	const GlyphData &GetUnicodeGlyphData(uint32_t c);
	float GetKerning(uint32_t prevGlyphIndex, uint32_t curGlyphIndex);

	int iLineHgt;        // height of one line of font including line spacing (in UI pixels)
	int iFontHgt;        // height of the font glyphs without extra line spacing (in UI pixels)
#endif

public:
	// draw ine line of text
	void DrawText(C4Surface * sfcDest, float iX, float iY, uint32_t dwColor, const char *szText, uint32_t dwFlags, C4Markup &Markup, float fZoom);

	// get text size
	bool GetTextExtent(const char *szText, int32_t &rsx, int32_t &rsy, bool fCheckMarkup = true);
	// get height of a line
	inline int GetLineHeight() const
	{
#ifdef USE_CONSOLE
		return 1;
#else
		return iLineHgt;
#endif
	}
	// get height of the font in pixels (without line spacing)
	inline int GetFontHeight() const
	{
#ifdef USE_CONSOLE
		return 1;
#else
		return iFontHgt;
#endif
	}
	// texture pixels per UI pixel
	float GetTextureZoom() const
	{
#ifdef USE_CONSOLE
		return 1.0f;
#else
		return fFontZoom;
#endif
	}
	// Sometimes, only the width of a text is needed
	int32_t GetTextWidth(const char *szText, bool fCheckMarkup = true) { int32_t x, y; GetTextExtent(szText, x, y, fCheckMarkup); return x; }
	// insert line breaks into a message and return overall height - uses and regards '|' as line breaks
	std::tuple<std::string, int> BreakMessage(const char *szMsg, int iWdt, bool fCheckMarkup, float fZoom=1.0f);
	int BreakMessage(const char *szMsg, int iWdt, char *szOut, int iMaxOutLen, bool fCheckMarkup, float fZoom=1.0f);
	int BreakMessage(const char *szMsg, int iWdt, std::string *pOut, bool fCheckMarkup, float fZoom=1.0f);
	// get message break and pos after message break - does not regard any manual line breaks!
	int GetMessageBreak(const char *szMsg, const char **ppNewPos, int iBreakWidth, float fZoom=1.0f, bool fCheckMarkup=true);

	// ctor
	CStdFont();
	~CStdFont() { Clear(); }

	// function throws std::runtime_error in case of failure
	// font initialization from vector font
	void Init(CStdVectorFont & VectorFont, const char *font_face_name, uint32_t dwHeight, uint32_t dwFontWeight=FW_NORMAL, bool fDoShadow=true, float fTextureZoom=1.0f);

	void Clear(); // clear font

	// query whether font is initialized
	bool IsInitialized() const {
#ifdef USE_CONSOLE
		return true;
#else
		return !FontName.empty();
#endif
	}

	// query whether font is already initialized with certain data
	bool IsSameAsID(const char *szCFontName, int iCID, int iCIndent) const
	{
#ifdef USE_CONSOLE
		return true;
#else
		return szCFontName && FontName == szCFontName && iCID==id && iCIndent==-iHSpace;
#endif
	}
	bool IsSameAs(const char *szCFontName, uint32_t iCHeight, uint32_t dwCWeight, float fCTextureZoom) const
	{
#ifdef USE_CONSOLE
		return true;
#else
		return szCFontName && FontName == szCFontName && !id && iCHeight==dwDefFontHeight && dwCWeight==dwWeight && fCTextureZoom==fFontZoom;
#endif
	}

	// set custom image request handler
	void SetCustomImages(CustomImages *pHandler)
	{
#ifndef USE_CONSOLE
		pCustomImages = pHandler;
#endif
	}

	bool GetFontImageSize(const char* szTag, int& width, int& height) const;
};

#endif // INC_STDFONT
