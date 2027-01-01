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
#include "graphics/C4FontLoader.h"
#include "lib/C4LogBuf.h"

#include <gtest/gtest.h>

#include <random>
#include <string>
#include <vector>

// The log buffer only measures text with its fonts and otherwise just stores the pointers.
// The two fonts are never constructed, so that the test needs no graphics.
namespace
{
	alignas(CStdFont) char font_storage[2][sizeof(CStdFont)];
	CStdFont *const NarrowFont = reinterpret_cast<CStdFont *>(font_storage[0]);
	CStdFont *const WideFont = reinterpret_cast<CStdFont *>(font_storage[1]);

	int CharWidth(const CStdFont *font) { return font == WideFont ? 2 : 1; }

	const char *NextChar(const char *pos)
	{
		do ++pos; while ((*pos & 0xc0) == 0x80);
		return pos;
	}
}

bool CStdFont::GetTextExtent(const char *text, int32_t &width, int32_t &height, bool)
{
	width = 0;
	height = 1;
	while (*text) { text = NextChar(text); width += CharWidth(this); }
	return true;
}

int CStdFont::GetMessageBreak(const char *text, const char **next, int break_width, float, bool)
{
	const char *pos = text, *last_space = nullptr;
	for (int width = CharWidth(this); *pos; width += CharWidth(this))
	{
		if (width > break_width && pos != text)
		{
			if (last_space) pos = last_space;
			*next = last_space ? pos + 1 : pos;
			return pos - text;
		}
		if (*pos == ' ' && pos != text) last_space = pos;
		pos = NextChar(pos);
	}
	*next = pos;
	return pos - text;
}

namespace
{
	struct Line
	{
		std::string text;
		CStdFont *font;
		uint32_t color;
		bool new_paragraph;
	};

	// What the buffer should contain if it never forgot a line
	class History
	{
	public:
		std::vector<Line> lines;
		int width;
		std::string indent;
		size_t max_length; // longest text that fits into the buffer

		void Append(const std::string &message, CStdFont *font, uint32_t color, const std::string &separators, CStdFont *first_font)
		{
			size_t start = 0;
			while (start <= message.size())
			{
				size_t end = std::min(message.find_first_of(separators, start), message.size());
				if (end > start)
				{
					// The font for the first line only matters if there is a line break
					bool use_first = first_font && message.find_first_of(separators) != std::string::npos;
					AppendParagraph(message.substr(start, end - start), use_first ? first_font : font, color);
					first_font = nullptr;
				}
				start = end + 1;
			}
		}

	private:
		void AppendParagraph(const std::string &text, CStdFont *font, uint32_t color)
		{
			const char *pos = text.c_str();
			for (bool first = true; *pos; first = false)
			{
				std::string line_indent = first || !width ? "" : indent;
				const char *next = pos + strlen(pos);
				int length = next - pos;
				if (width)
				{
					int32_t indent_width, height;
					font->GetTextExtent(line_indent.c_str(), indent_width, height, false);
					length = font->GetMessageBreak(pos, &next, width - indent_width, 1.0f, false);
				}
				std::string line(pos, length);
				if (line_indent.size() + line.size() > max_length)
					line.erase(0, line_indent.size() + line.size() - max_length);
				lines.push_back({ line_indent + line, font, color, first });
				pos = next;
			}
		}
	};

	void ExpectLine(const C4LogBuffer &buffer, int index, const Line &expected)
	{
		CStdFont *font = nullptr;
		uint32_t color = 0;
		bool new_paragraph = false;
		const char *text = buffer.GetLine(index, &font, &color, &new_paragraph);
		ASSERT_NE(text, nullptr);
		EXPECT_EQ(expected.text, text);
		EXPECT_EQ(expected.font, font);
		EXPECT_EQ(expected.color, color);
		EXPECT_EQ(expected.new_paragraph, new_paragraph);
	}

	// The buffer must hold the most recent lines, whichever index they are asked for with
	void ExpectRecentLines(const C4LogBuffer &buffer, const std::vector<Line> &lines)
	{
		const int count = buffer.GetCount();
		ASSERT_LE(static_cast<size_t>(count), lines.size());
		ASSERT_EQ(count == 0, lines.empty());
		for (int i = 0; i < count; ++i)
		{
			const Line &expected = lines[lines.size() - count + i];
			ASSERT_NO_FATAL_FAILURE(ExpectLine(buffer, i, expected));
			ASSERT_NO_FATAL_FAILURE(ExpectLine(buffer, i - count, expected));
		}
		EXPECT_EQ(buffer.GetLine(count, nullptr, nullptr, nullptr), nullptr);
		EXPECT_EQ(buffer.GetLine(-count - 1, nullptr, nullptr, nullptr), nullptr);
	}

	std::string RandomMessage(std::mt19937 &rng, bool with_breaks)
	{
		static const char *const pieces[] = { "a", "b", "7", " ", "word", "\xc3\xa4", "\xe2\x82\xac", "\xf0\x9f\x98\x80" };
		static const char *const breaks[] = { "\n", "\r\n", "|", "||" };
		std::string message;
		for (int n = rng() % (rng() % 8 ? 12 : 60); n > 0; --n)
			message += with_breaks && rng() % 8 == 0 ? breaks[rng() % 4] : pieces[rng() % 8];
		return message;
	}

	void TestRandomMessages(int size, int max_lines, bool grow, bool markup, uint32_t seed)
	{
		SCOPED_TRACE(testing::Message() << "size " << size << ", lines " << max_lines << ", seed " << seed);
		std::mt19937 rng(seed);
		History history;
		history.width = rng() % 3 ? rng() % 20 + 5 : 0;
		history.indent = seed % 2 ? "  " : "";
		history.max_length = grow ? std::string::npos : size - 1;
		C4LogBuffer buffer(size, max_lines, history.width, history.indent.c_str(), grow, markup);
		for (int i = 0; i < 300; ++i)
		{
			if (rng() % 100 == 0)
			{
				buffer.Clear();
				history.lines.clear();
			}
			if (rng() % 30 == 0)
			{
				history.width = rng() % 3 ? rng() % 20 + 5 : 0;
				buffer.SetLBWidth(history.width);
			}
			std::string message = RandomMessage(rng, true);
			CStdFont *font = rng() % 2 ? NarrowFont : WideFont;
			CStdFont *first_font = rng() % 4 ? nullptr : WideFont;
			buffer.AppendLines(message.c_str(), font, i, first_font);
			history.Append(message, font, i, markup ? "\r\n|" : "\r\n", first_font);
			ASSERT_NO_FATAL_FAILURE(ExpectRecentLines(buffer, history.lines));
			if (!grow) ASSERT_LE(buffer.GetCount(), max_lines);
			else ASSERT_EQ(static_cast<size_t>(buffer.GetCount()), history.lines.size());
		}
	}
}

TEST(C4LogBufTest, RingBufferKeepsMostRecentLines)
{
	for (uint32_t seed = 0; seed < 100; ++seed)
	{
		// Limited by text size, by line count, and by both
		ASSERT_NO_FATAL_FAILURE(TestRandomMessages(64, 1000, false, seed % 3, seed));
		ASSERT_NO_FATAL_FAILURE(TestRandomMessages(30000, 7, false, seed % 3, seed));
		ASSERT_NO_FATAL_FAILURE(TestRandomMessages(200, 10, false, seed % 3, seed));
	}
}

TEST(C4LogBufTest, GrowingBufferKeepsAllLines)
{
	for (uint32_t seed = 0; seed < 50; ++seed)
	{
		ASSERT_NO_FATAL_FAILURE(TestRandomMessages(0, 0, true, seed % 3, seed));
		ASSERT_NO_FATAL_FAILURE(TestRandomMessages(4096, 100, true, seed % 3, seed));
	}
}

TEST(C4LogBufTest, LineEndingExactlyAtBufferEnd)
{
	// Two lines of seven characters fill the buffer without a gap
	C4LogBuffer buffer(16, 10, 0);
	std::vector<Line> lines;
	for (const char *text : { "line001", "line002", "line003", "line004", "line005" })
	{
		buffer.AppendLines(text, NarrowFont, 0);
		lines.push_back({ text, NarrowFont, 0, true });
		ExpectRecentLines(buffer, lines);
	}
	EXPECT_EQ(buffer.GetCount(), 2);
}

TEST(C4LogBufTest, EmptyMessagesAddNoLines)
{
	C4LogBuffer buffer(64, 10, 0);
	EXPECT_EQ(buffer.GetLine(0, nullptr, nullptr, nullptr), nullptr);
	EXPECT_EQ(buffer.GetLine(-1, nullptr, nullptr, nullptr), nullptr);
	buffer.AppendLines("", NarrowFont, 0);
	buffer.AppendLines(nullptr, NarrowFont, 0);
	buffer.AppendLines("\n||\r\n", NarrowFont, 0);
	EXPECT_EQ(buffer.GetCount(), 0);
	buffer.AppendLines("text", NarrowFont, 0);
	buffer.Clear();
	EXPECT_EQ(buffer.GetCount(), 0);
	EXPECT_EQ(buffer.GetLine(0, nullptr, nullptr, nullptr), nullptr);
}
