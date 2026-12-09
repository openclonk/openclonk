/*
 * OpenClonk, http://www.openclonk.org
 *
 * Copyright (c) 2026, The OpenClonk Team and contributors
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

// HarfBuzz text shaping and run-splitting helpers shared by CStdFont and unit tests.

#ifndef INC_C4TextShaping
#define INC_C4TextShaping

#include "lib/C4Markup.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>
#include <hb.h>

struct C4ShapedGlyph
{
	uint32_t glyphIndex{0}; // font glyph index produced by HarfBuzz
	uint32_t cluster{0};    // byte offset into the shaped UTF-8 slice
	float xAdvance{0.0f};   // horizontal pen advance in texture pixels
	float yAdvance{0.0f};   // vertical pen advance in texture pixels
	float xOffset{0.0f};    // horizontal glyph offset in texture pixels (+right)
	float yOffset{0.0f};    // vertical glyph offset in texture pixels (+up)
};

struct C4ShapedCluster
{
	size_t byteStart{0};
	size_t byteEnd{0};
	size_t glyphBegin{0};
	size_t glyphEnd{0};
};

namespace C4TextShaping
{
	inline bool TryParseInlineImage(const char *p, std::string &outTag, size_t &outConsumed)
	{
		if (p[0] != '{' || p[1] != '{' || p[2] == '{')
			return false;
		const int iImgLgt = SCharPos('}', p + 2);
		if (iImgLgt <= 0 || p[iImgLgt + 3] != '}')
			return false;
		outTag.assign(p + 2, static_cast<size_t>(iImgLgt));
		outConsumed = static_cast<size_t>(iImgLgt) + 4;
		return true;
	}

	inline bool IsInlineImageStart(const char *p)
	{
		if (p[0] != '{' || p[1] != '{' || p[2] == '{')
			return false;
		const int iImgLgt = SCharPos('}', p + 2);
		return iImgLgt > 0 && p[iImgLgt + 3] == '}';
	}

	// Scan a maximal non-empty plain-text run starting at p (caller has already handled
	// any control char, line break, markup tag, or inline image at p itself).
	inline const char *ScanPlainTextRun(const char *p, bool fCheckMarkup, bool fBreakOnPipe)
	{
		if (!*p) return p;
		C4Markup probe(false);
		++p;
		while (*p)
		{
			const unsigned char ch = static_cast<unsigned char>(*p);
			if (ch < ' ')
				break;
			if (fCheckMarkup)
			{
				if (fBreakOnPipe && ch == '|')
					break;
				if (ch == '<')
				{
					const char *test = p;
					if (probe.Read(&test, true))
						break;
				}
				else if (ch == '{' && IsInlineImageStart(p))
				{
					break;
				}
			}
			++p;
		}
		return p;
	}

	inline void ShapeRun(hb_font_t *hbFont, hb_buffer_t *hbBuffer, const char *text, size_t byteLen, float emboldenAdvance, std::vector<C4ShapedGlyph> &out, bool &outIsRtl)
	{
		out.clear();
		outIsRtl = false;
		if (!text || byteLen == 0 || !hbFont || !hbBuffer)
			return;

		hb_buffer_clear_contents(hbBuffer);
		hb_buffer_add_utf8(hbBuffer, text, static_cast<int>(byteLen), 0, static_cast<int>(byteLen));
		// Single-direction, single-script shaping per run (markup tags and inline images split runs).
		hb_buffer_guess_segment_properties(hbBuffer);
		hb_shape(hbFont, hbBuffer, nullptr, 0);

		outIsRtl = HB_DIRECTION_IS_BACKWARD(hb_buffer_get_direction(hbBuffer));

		unsigned int glyphCount = 0;
		const hb_glyph_info_t *infos = hb_buffer_get_glyph_infos(hbBuffer, &glyphCount);
		const hb_glyph_position_t *positions = hb_buffer_get_glyph_positions(hbBuffer, &glyphCount);

		out.reserve(glyphCount);
		for (unsigned int i = 0; i < glyphCount; ++i)
		{
			C4ShapedGlyph sg;
			sg.glyphIndex = infos[i].codepoint;
			sg.cluster = infos[i].cluster;
			sg.xAdvance = static_cast<float>(positions[i].x_advance) / 64.0f
				+ (positions[i].x_advance != 0 ? emboldenAdvance : 0.0f);
			sg.yAdvance = static_cast<float>(positions[i].y_advance) / 64.0f;
			sg.xOffset = static_cast<float>(positions[i].x_offset) / 64.0f;
			sg.yOffset = static_cast<float>(positions[i].y_offset) / 64.0f;
			out.push_back(sg);
		}
	}

	inline void BuildClusters(const std::vector<C4ShapedGlyph> &shaped, size_t runLen, bool isRtl, std::vector<C4ShapedCluster> &clusters)
	{
		clusters.clear();
		if (shaped.empty()) return;
		size_t i = 0;
		while (i < shaped.size())
		{
			const size_t begin = i;
			const uint32_t c = shaped[i].cluster;
			while (i < shaped.size() && shaped[i].cluster == c)
				++i;
			C4ShapedCluster cl;
			cl.byteStart = c;
			cl.glyphBegin = begin;
			cl.glyphEnd = i;
			clusters.push_back(cl);
		}
		if (isRtl)
			std::reverse(clusters.begin(), clusters.end());
		clusters.front().byteStart = 0;
		for (size_t k = 0; k < clusters.size(); ++k)
		{
			const size_t nextStart = (k + 1 < clusters.size()) ? clusters[k + 1].byteStart : runLen;
			clusters[k].byteEnd = (nextStart >= clusters[k].byteStart && nextStart <= runLen) ? nextStart : runLen;
		}
	}
}

#endif // INC_C4TextShaping
