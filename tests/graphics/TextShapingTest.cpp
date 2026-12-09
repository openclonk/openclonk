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

#include <C4Include.h>
#include "graphics/C4TextShaping.h"

#include <gtest/gtest.h>
#include <hb.h>

#include <cmath>
#include <cstring>
#include <string>
#include <vector>

namespace
{
	class HarfBuzzFontFixture : public ::testing::Test
	{
	protected:
		hb_face_t *face{nullptr};
		hb_font_t *font{nullptr};
		hb_buffer_t *buffer{nullptr};

		void SetUp() override
		{
			hb_blob_t *blob = hb_blob_create_from_file(OC_TEST_FONT_PATH);
			ASSERT_GT(hb_blob_get_length(blob), 0u) << "Failed to load test font: " << OC_TEST_FONT_PATH;
			face = hb_face_create(blob, 0);
			hb_blob_destroy(blob);
			ASSERT_GT(hb_face_get_glyph_count(face), 0u);

			font = hb_font_create(face);
			const int rasterHgt = 32;
			hb_font_set_scale(font, rasterHgt * 64, rasterHgt * 64);
			hb_font_set_ppem(font, rasterHgt, rasterHgt);

			buffer = hb_buffer_create();
		}

		void TearDown() override
		{
			if (buffer) hb_buffer_destroy(buffer);
			if (font) hb_font_destroy(font);
			if (face) hb_face_destroy(face);
		}

		float TotalAdvance(const char *text, float embolden = 0.0f)
		{
			std::vector<C4ShapedGlyph> glyphs;
			bool isRtl = false;
			C4TextShaping::ShapeRun(font, buffer, text, std::strlen(text), embolden, glyphs, isRtl);
			float sum = 0.0f;
			for (const auto &g : glyphs)
				sum += g.xAdvance;
			return sum;
		}
	};

	hb_blob_t *LoadFirstAvailableSystemFont()
	{
		const char *candidates[] = {
#ifdef _WIN32
			"C:/Windows/Fonts/arial.ttf",
			"C:/Windows/Fonts/calibri.ttf",
			"C:/Windows/Fonts/segoeui.ttf",
#elif defined(__APPLE__)
			"/System/Library/Fonts/Supplemental/Arial.ttf",
			"/Library/Fonts/Arial.ttf",
#else
			"/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
			"/usr/share/fonts/truetype/liberation/LiberationSans-Regular.ttf",
#endif
		};
		for (const char *path : candidates)
		{
			hb_blob_t *b = hb_blob_create_from_file(path);
			if (b && hb_blob_get_length(b) > 0)
				return b;
			if (b) hb_blob_destroy(b);
		}
		return nullptr;
	}
}

TEST(TextShapingParseTest, InlineImageParsing)
{
	std::string tag;
	size_t consumed = 0;

	EXPECT_TRUE(C4TextShaping::TryParseInlineImage("{{Clonk}}rest", tag, consumed));
	EXPECT_EQ(tag, "Clonk");
	EXPECT_EQ(consumed, 9u);

	EXPECT_FALSE(C4TextShaping::TryParseInlineImage("{{{Clonk}}}", tag, consumed));
	EXPECT_FALSE(C4TextShaping::TryParseInlineImage("{{{x}}", tag, consumed));
	EXPECT_FALSE(C4TextShaping::TryParseInlineImage("{{}}", tag, consumed));
	EXPECT_FALSE(C4TextShaping::TryParseInlineImage("{{unclosed}", tag, consumed));
	EXPECT_FALSE(C4TextShaping::TryParseInlineImage("{single}", tag, consumed));
	EXPECT_FALSE(C4TextShaping::TryParseInlineImage("{{", tag, consumed));
	EXPECT_FALSE(C4TextShaping::TryParseInlineImage("", tag, consumed));
}

TEST(TextShapingParseTest, ScanPlainTextRunRespectsDelimitersAndMarkup)
{
	const char *s1 = "Hello <c ff0000>world</c>";
	const char *e1 = C4TextShaping::ScanPlainTextRun(s1, true, true);
	EXPECT_EQ(std::string(s1, e1), "Hello ");

	// Non-markup '<' stays inside the plain-text run
	const char *s2 = "a < b and <unknown> ok";
	const char *e2 = C4TextShaping::ScanPlainTextRun(s2, true, true);
	EXPECT_EQ(std::string(s2, e2), s2);

	// Unmatched closing tag at position 0 still consumes at least 1 byte (no infinite loop)
	const char *s3 = "</i>tail";
	const char *e3 = C4TextShaping::ScanPlainTextRun(s3, true, false);
	EXPECT_EQ(std::string(s3, e3), "</i>tail");

	// Pipe breaks only when fBreakOnPipe && fCheckMarkup
	const char *s4 = "line1|line2";
	EXPECT_EQ(std::string(s4, C4TextShaping::ScanPlainTextRun(s4, true, true)), "line1");
	EXPECT_EQ(std::string(s4, C4TextShaping::ScanPlainTextRun(s4, true, false)), "line1|line2");
	EXPECT_EQ(std::string(s4, C4TextShaping::ScanPlainTextRun(s4, false, true)), "line1|line2");

	// Inline image terminates the plain-text run when markup is enabled;
	// in "{{{x}}", the first '{' is literal and the inner "{{x}}" is an inline image
	const char *s5 = "press {{KEY_A}} now";
	EXPECT_EQ(std::string(s5, C4TextShaping::ScanPlainTextRun(s5, true, true)), "press ");
	EXPECT_EQ(std::string(s5, C4TextShaping::ScanPlainTextRun(s5, false, true)), s5);
	const char *s6 = "keep {{{x}} literal";
	EXPECT_EQ(std::string(s6, C4TextShaping::ScanPlainTextRun(s6, true, true)), "keep {");

	// Control characters mid-run terminate the plain-text run
	const char *s7 = "ab\x01" "cd";
	EXPECT_EQ(std::string(s7, C4TextShaping::ScanPlainTextRun(s7, true, true)), "ab");
}

TEST(TextShapingClusterTest, BuildClustersLTRLigatureAndCombining)
{
	// Simulated "office" with "ffi" ligature at bytes [1, 4)
	std::vector<C4ShapedGlyph> glyphs = {
		{10, 0, 10.0f, 0.0f, 0.0f, 0.0f},
		{99, 1, 16.0f, 0.0f, 0.0f, 0.0f}, // ffi ligature
		{12, 4, 9.0f,  0.0f, 0.0f, 0.0f},
		{13, 5, 9.0f,  0.0f, 0.0f, 0.0f},
	};
	std::vector<C4ShapedCluster> clusters;
	C4TextShaping::BuildClusters(glyphs, 6, false, clusters);
	ASSERT_EQ(clusters.size(), 4u);
	EXPECT_EQ(clusters[0].byteStart, 0u);
	EXPECT_EQ(clusters[0].byteEnd, 1u);
	EXPECT_EQ(clusters[1].byteStart, 1u);
	EXPECT_EQ(clusters[1].byteEnd, 4u);
	EXPECT_EQ(clusters[2].byteStart, 4u);
	EXPECT_EQ(clusters[2].byteEnd, 5u);
	EXPECT_EQ(clusters[3].byteStart, 5u);
	EXPECT_EQ(clusters[3].byteEnd, 6u);

	// Simulated combining mark: 2 glyphs in cluster 0 (bytes 0..3), 1 glyph in cluster 3 (bytes 3..4)
	std::vector<C4ShapedGlyph> combined = {
		{20, 0, 10.0f, 0.0f, 0.0f, 0.0f},
		{21, 0, 0.0f,  0.0f, -4.0f, 2.0f},
		{22, 3, 8.0f,  0.0f, 0.0f, 0.0f},
	};
	C4TextShaping::BuildClusters(combined, 4, false, clusters);
	ASSERT_EQ(clusters.size(), 2u);
	EXPECT_EQ(clusters[0].byteStart, 0u);
	EXPECT_EQ(clusters[0].byteEnd, 3u);
	EXPECT_EQ(clusters[0].glyphBegin, 0u);
	EXPECT_EQ(clusters[0].glyphEnd, 2u);
	EXPECT_EQ(clusters[1].byteStart, 3u);
	EXPECT_EQ(clusters[1].byteEnd, 4u);
}

TEST(TextShapingClusterTest, BuildClustersRTL)
{
	// Visual order from HarfBuzz for a 2-character RTL string (bytes 0..2 and 2..4)
	std::vector<C4ShapedGlyph> rtlGlyphs = {
		{50, 2, 11.0f, 0.0f, 0.0f, 0.0f},
		{51, 0, 12.0f, 0.0f, 0.0f, 0.0f},
	};
	std::vector<C4ShapedCluster> clusters;
	C4TextShaping::BuildClusters(rtlGlyphs, 4, true, clusters);
	ASSERT_EQ(clusters.size(), 2u);
	// Logical byte order
	EXPECT_EQ(clusters[0].byteStart, 0u);
	EXPECT_EQ(clusters[0].byteEnd, 2u);
	EXPECT_EQ(clusters[0].glyphBegin, 1u);
	EXPECT_EQ(clusters[0].glyphEnd, 2u);
	EXPECT_EQ(clusters[1].byteStart, 2u);
	EXPECT_EQ(clusters[1].byteEnd, 4u);
	EXPECT_EQ(clusters[1].glyphBegin, 0u);
	EXPECT_EQ(clusters[1].glyphEnd, 1u);
}

TEST_F(HarfBuzzFontFixture, ShapesAsciiAndAppliesEmboldenAdvance)
{
	std::vector<C4ShapedGlyph> glyphs;
	bool isRtl = true;
	C4TextShaping::ShapeRun(font, buffer, "OpenClonk", 9, 0.0f, glyphs, isRtl);
	EXPECT_FALSE(isRtl);
	ASSERT_EQ(glyphs.size(), 9u);
	for (size_t i = 0; i < glyphs.size(); ++i)
	{
		EXPECT_NE(glyphs[i].glyphIndex, 0u);
		EXPECT_GT(glyphs[i].xAdvance, 0.0f);
		EXPECT_EQ(glyphs[i].cluster, static_cast<uint32_t>(i));
	}

	const float normalW = TotalAdvance("OpenClonk", 0.0f);
	const float boldW = TotalAdvance("OpenClonk", 1.5f);
	EXPECT_NEAR(boldW - normalW, 9.0f * 1.5f, 0.01f);
}

TEST_F(HarfBuzzFontFixture, ShapesLigaturesOnEndeavour)
{
	// Endeavour.ttf defines OpenType GSUB 'liga' substitutions such as "..." -> ellipsis
	// and "TM" -> trademark. Verify HarfBuzz collapses them and BuildClusters spans the full bytes.
	{
		std::vector<C4ShapedGlyph> glyphs;
		bool isRtl = false;
		C4TextShaping::ShapeRun(font, buffer, "...", 3, 0.0f, glyphs, isRtl);
		EXPECT_FALSE(isRtl);
		ASSERT_EQ(glyphs.size(), 1u);
		EXPECT_NE(glyphs[0].glyphIndex, 0u);
		EXPECT_EQ(glyphs[0].cluster, 0u);

		std::vector<C4ShapedCluster> clusters;
		C4TextShaping::BuildClusters(glyphs, 3, isRtl, clusters);
		ASSERT_EQ(clusters.size(), 1u);
		EXPECT_EQ(clusters[0].byteStart, 0u);
		EXPECT_EQ(clusters[0].byteEnd, 3u);
	}
	{
		std::vector<C4ShapedGlyph> glyphs;
		bool isRtl = false;
		C4TextShaping::ShapeRun(font, buffer, "TM", 2, 0.0f, glyphs, isRtl);
		EXPECT_FALSE(isRtl);
		ASSERT_EQ(glyphs.size(), 1u);
		EXPECT_NE(glyphs[0].glyphIndex, 0u);
		EXPECT_EQ(glyphs[0].cluster, 0u);

		std::vector<C4ShapedCluster> clusters;
		C4TextShaping::BuildClusters(glyphs, 2, isRtl, clusters);
		ASSERT_EQ(clusters.size(), 1u);
		EXPECT_EQ(clusters[0].byteStart, 0u);
		EXPECT_EQ(clusters[0].byteEnd, 2u);
	}
}

TEST_F(HarfBuzzFontFixture, ShapesCombiningMarkAsSingleCluster)
{
	// "e" + U+0301 COMBINING ACUTE ACCENT (3 bytes) followed by "x" (1 byte)
	const char *text = "e\xCC\x81x";
	const size_t len = 4;
	std::vector<C4ShapedGlyph> glyphs;
	bool isRtl = false;
	C4TextShaping::ShapeRun(font, buffer, text, len, 0.0f, glyphs, isRtl);
	EXPECT_FALSE(isRtl);
	ASSERT_GE(glyphs.size(), 2u);

	std::vector<C4ShapedCluster> clusters;
	C4TextShaping::BuildClusters(glyphs, len, isRtl, clusters);
	ASSERT_EQ(clusters.size(), 2u);
	EXPECT_EQ(clusters[0].byteStart, 0u);
	EXPECT_EQ(clusters[0].byteEnd, 3u);
	EXPECT_EQ(clusters[1].byteStart, 3u);
	EXPECT_EQ(clusters[1].byteEnd, 4u);
}

TEST_F(HarfBuzzFontFixture, InvalidUtf8ProducesValidClusters)
{
	const char bad[] = { 'A', static_cast<char>(0xFF), 'B' };
	std::vector<C4ShapedGlyph> glyphs;
	bool isRtl = false;
	C4TextShaping::ShapeRun(font, buffer, bad, sizeof(bad), 0.0f, glyphs, isRtl);
	ASSERT_EQ(glyphs.size(), 3u);

	std::vector<C4ShapedCluster> clusters;
	C4TextShaping::BuildClusters(glyphs, sizeof(bad), isRtl, clusters);
	ASSERT_EQ(clusters.size(), 3u);
	EXPECT_EQ(clusters.front().byteStart, 0u);
	EXPECT_EQ(clusters.back().byteEnd, sizeof(bad));
	for (size_t i = 0; i < clusters.size(); ++i)
		EXPECT_LT(clusters[i].byteStart, clusters[i].byteEnd);
}

TEST(HarfBuzzSystemFontTest, AppliesKerningAndShapesRtlOnSystemFont)
{
	hb_blob_t *blob = LoadFirstAvailableSystemFont();
	if (!blob)
		GTEST_SKIP() << "No known system font found on this machine";

	hb_face_t *face = hb_face_create(blob, 0);
	hb_blob_destroy(blob);
	hb_font_t *font = hb_font_create(face);
	hb_font_set_scale(font, 32 * 64, 32 * 64);
	hb_font_set_ppem(font, 32, 32);
	hb_buffer_t *buffer = hb_buffer_create();

	auto totalAdvance = [&](const char *text) {
		std::vector<C4ShapedGlyph> glyphs;
		bool isRtl = false;
		C4TextShaping::ShapeRun(font, buffer, text, std::strlen(text), 0.0f, glyphs, isRtl);
		float sum = 0.0f;
		for (const auto &g : glyphs) sum += g.xAdvance;
		return sum;
	};

	const char *pairs[] = { "AV", "To", "Wa", "VA", "LT", "Yo" };
	bool foundKerning = false;
	for (const char *pair : pairs)
	{
		const char first[2] = { pair[0], '\0' };
		const char second[2] = { pair[1], '\0' };
		const float unkerned = totalAdvance(first) + totalAdvance(second);
		const float shaped = totalAdvance(pair);
		if (std::fabs(shaped - unkerned) > 0.05f)
		{
			foundKerning = true;
			break;
		}
	}
	EXPECT_TRUE(foundKerning) << "Expected HarfBuzz to apply kerning to at least one common Latin pair";

	// Real RTL run: Hebrew "שלום" (4 characters, 8 UTF-8 bytes)
	const char *hebrew = "\xD7\xA9\xD7\x9C\xD7\x95\xD7\x9D";
	const size_t hebLen = std::strlen(hebrew);
	std::vector<C4ShapedGlyph> rtlGlyphs;
	bool isRtl = false;
	C4TextShaping::ShapeRun(font, buffer, hebrew, hebLen, 0.0f, rtlGlyphs, isRtl);
	EXPECT_TRUE(isRtl);
	ASSERT_EQ(rtlGlyphs.size(), 4u);
	std::vector<C4ShapedCluster> rtlClusters;
	C4TextShaping::BuildClusters(rtlGlyphs, hebLen, isRtl, rtlClusters);
	ASSERT_EQ(rtlClusters.size(), 4u);
	EXPECT_EQ(rtlClusters.front().byteStart, 0u);
	EXPECT_EQ(rtlClusters.back().byteEnd, hebLen);
	for (size_t i = 0; i < rtlClusters.size(); ++i)
	{
		EXPECT_EQ(rtlClusters[i].byteStart, i * 2);
		EXPECT_EQ(rtlClusters[i].byteEnd, (i + 1) * 2);
	}

	hb_buffer_destroy(buffer);
	hb_font_destroy(font);
	hb_face_destroy(face);
}
