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
#include "lib/StdString.h"

#include <gtest/gtest.h>

TEST(StdStringTest, FormatString)
{
	EXPECT_EQ("", FormatString("%s", ""));
	EXPECT_EQ("a 1 b", FormatString("%s %d %c", "a", 1, 'b'));
	std::string long_text(1000, 'x');
	EXPECT_EQ(long_text + "!", FormatString("%s!", long_text.c_str()));
}

TEST(StdStringTest, Comparison)
{
	EXPECT_TRUE(StartsWith("foobar", "foo"));
	EXPECT_TRUE(StartsWith("foo", ""));
	EXPECT_FALSE(StartsWith("fo", "foo"));
	EXPECT_TRUE(EndsWith("foobar", "bar"));
	EXPECT_FALSE(EndsWith("ar", "bar"));
	EXPECT_TRUE(EqualsNoCase("Hello", "hELLO"));
	EXPECT_FALSE(EqualsNoCase("Hello", "Hell"));
	EXPECT_TRUE(StartsWithNoCase("Hello", "HE"));
}

TEST(StdStringTest, ReplaceAll)
{
	std::string text = "aaab";
	EXPECT_EQ(1, ReplaceAll(text, "aab", "x"));
	EXPECT_EQ("ax", text);

	text = "a.b.c";
	EXPECT_EQ(2, ReplaceAll(text, ".", "::"));
	EXPECT_EQ("a::b::c", text);

	text = "aaa";
	EXPECT_EQ(3, ReplaceAll(text, "a", "aa")); // replacement is not searched again
	EXPECT_EQ("aaaaaa", text);

	text = "a.b.c";
	EXPECT_EQ(1, ReplaceAll(text, ".", "-", 2));
	EXPECT_EQ("a.b-c", text);

	EXPECT_EQ(0, ReplaceAll(text, "", "x"));
	EXPECT_EQ(2, ReplaceChar(text, 'b', 'B') + ReplaceChar(text, 'c', 'C'));
	EXPECT_EQ("a.B-C", text);
}

TEST(StdStringTest, Sections)
{
	EXPECT_EQ("a", GetSection("a;b;;c", 0).value());
	EXPECT_EQ("b", GetSection("a;b;;c", 1).value());
	EXPECT_EQ("", GetSection("a;b;;c", 2).value());
	EXPECT_EQ("c", GetSection("a;b;;c", 3).value());
	EXPECT_FALSE(GetSection("a;b;;c", 4));
	EXPECT_EQ("", GetSection("", 0).value());
	EXPECT_EQ("y", GetSection("x,y", 1, ',').value());

	std::string text = "key=value=more";
	EXPECT_EQ("value=more", SplitAtChar(text, '=').value());
	EXPECT_EQ("key", text);
	EXPECT_FALSE(SplitAtChar(text, '='));
	EXPECT_EQ("key", text);

	EXPECT_EQ("ab", TextUntil("ab|c", '|'));
	EXPECT_EQ("abc", TextUntil("abc", '|'));
}

TEST(StdStringTest, Trim)
{
	std::string text = "  a b \n";
	EXPECT_TRUE(TrimSpaces(text));
	EXPECT_EQ("a b", text);
	EXPECT_FALSE(TrimSpaces(text));
	text = "   ";
	EXPECT_TRUE(TrimSpaces(text));
	EXPECT_EQ("", text);
	EXPECT_EQ("x", TrimSpaces(std::string_view(" x ")));
}

TEST(StdStringTest, Characters)
{
	std::string text = "MiXed";
	ToLowerCase(text);
	EXPECT_EQ("mixed", text);
	ToUpperCase(text);
	EXPECT_EQ("MIXED", text);

	EXPECT_TRUE(ValidateChars("a12", "abc", "0123456789"));
	EXPECT_FALSE(ValidateChars("1a2", "abc", "0123456789"));
	EXPECT_TRUE(ValidateChars("", "abc", "0123456789"));

	EXPECT_EQ(R"(say \"hi\" \\ bye)", EscapeString(R"(say "hi" \ bye)"));

	text.clear();
	AppendCharacter(text, 'A');
	AppendCharacter(text, 0xE4);    // ä
	AppendCharacter(text, 0x20AC);  // €
	AppendCharacter(text, 0x1F600); // 😀
	EXPECT_EQ("A\xc3\xa4\xe2\x82\xac\xf0\x9f\x98\x80", text);

	text = "dir";
	AppendBackslash(text);
	AppendBackslash(text);
	EXPECT_EQ(std::string("dir") + DirectorySeparator, text);
}

TEST(StdStringTest, EnsureUnicode)
{
	std::string text = "already \xc3\xa4";
	EXPECT_FALSE(EnsureUnicode(text));
	EXPECT_EQ("already \xc3\xa4", text);

	text = "windows \xe4 \x80"; // ä and € in windows-1252
	EXPECT_TRUE(EnsureUnicode(text));
	EXPECT_EQ("windows \xc3\xa4 \xe2\x82\xac", text);
}

TEST(StdStringTest, Modules)
{
	// Behaves like the char-buffer functions SGetModule, SIsModule, SAddModule...
	EXPECT_EQ("a", GetModule(" a ;b", 0).value());
	EXPECT_EQ("b", GetModule(" a ;b", 1).value());
	EXPECT_FALSE(GetModule(" a ;b", 2));

	EXPECT_EQ(1u, FindModule("Objects.ocd; Arena.ocd", "arena.OCD").value());
	EXPECT_FALSE(FindModule("Objects.ocd;Arena.ocd", "arena.OCD", true));
	EXPECT_TRUE(IsModule("x;y", "y"));
	EXPECT_FALSE(IsModule("x;y", "z"));

	std::string list;
	EXPECT_TRUE(AddModule(list, "a"));
	EXPECT_FALSE(AddModule(list, "A"));
	EXPECT_FALSE(AddModule(list, ""));
	EXPECT_TRUE(AddModule(list, "b"));
	EXPECT_EQ("a;b", list);
	AddModules(list, "b;c; d");
	EXPECT_EQ("a;b;c;d", list);
	EXPECT_EQ(4u, ModuleCount(list));
	EXPECT_EQ(2u, ModuleCount(" ;x; ;y;"));

	EXPECT_TRUE(RemoveModule(list, "b"));
	EXPECT_EQ("a;c;d", list);
	EXPECT_TRUE(RemoveModule(list, "a"));
	EXPECT_EQ("c;d", list);
	EXPECT_TRUE(RemoveModule(list, "d"));
	EXPECT_EQ("c", list);
	EXPECT_FALSE(RemoveModule(list, "x"));
	RemoveModules(list, "c");
	EXPECT_EQ("", list);
}

TEST(StdStringTest, ModulesMatchCharBufferVersions)
{
	const char *lists[] = { "", "a", "a;b", " a ; b ;c", "a;;b", "Objects.ocd;Arena.ocd" };
	const char *modules[] = { "a", "B", "c", "Arena.ocd", "x" };
	for (const char *list : lists)
	{
		EXPECT_EQ((int) SModuleCount(list), (int) ModuleCount(list)) << list;
		for (const char *module : modules)
		{
			int index = -1;
			bool found = SIsModule(list, module, &index);
			std::optional<size_t> found_new = FindModule(list, module);
			EXPECT_EQ(found, found_new.has_value()) << list << " / " << module;
			if (found && found_new) EXPECT_EQ((size_t) index, *found_new);

			char buf[256]; SCopy(list, buf, 255);
			std::string text = list;
			EXPECT_EQ(SAddModule(buf, module), AddModule(text, module));
			EXPECT_EQ(std::string(buf), text) << "add " << module << " to " << list;

			// SRemoveModule reads past the end of the string when it removes
			// the last module, so only compare the others.
			if (found && GetModule(list, index + 1))
			{
				SCopy(list, buf, 255); text = list;
				EXPECT_EQ(SRemoveModule(buf, module), RemoveModule(text, module));
				EXPECT_EQ(std::string(buf), text) << "remove " << module << " from " << list;
			}
		}
	}
}
