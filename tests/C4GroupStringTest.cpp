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

// String handling of C4Group helpers, file name helpers and string tables

#include <C4Include.h>
#include "c4group/C4Group.h"
#include "c4group/C4LangStringTable.h"

#include <gtest/gtest.h>

TEST(C4GroupStringTest, GetSegment)
{
	EXPECT_EQ("a", C4Group_GetSegment("a|b||c", 0, '|'));
	EXPECT_EQ("b", C4Group_GetSegment("a|b||c", 1, '|'));
	EXPECT_EQ("", C4Group_GetSegment("a|b||c", 2, '|'));
	EXPECT_EQ("c", C4Group_GetSegment("a|b||c", 3, '|'));
	EXPECT_EQ(std::nullopt, C4Group_GetSegment("a|b||c", 4, '|'));
	EXPECT_EQ("", C4Group_GetSegment("", 0, '|'));
	EXPECT_EQ(std::nullopt, C4Group_GetSegment(nullptr, 0, '|'));
}

TEST(C4GroupStringTest, Extensions)
{
	std::string name = "Test";
	DefaultExtension(&name, "ocs");
	EXPECT_EQ("Test.ocs", name);
	DefaultExtension(&name, "txt");
	EXPECT_EQ("Test.ocs", name);
	EnforceExtension(&name, "ocd");
	EXPECT_EQ("Test.ocd", name);
	RemoveExtension(&name);
	EXPECT_EQ("Test", name);
	EnforceExtension(&name, "c");
	EXPECT_EQ("Test.c", name);

	StdStrBuf buf;
	buf.Copy("Old.txt");
	EnforceExtension(&buf, "png");
	EXPECT_STREQ("Old.png", buf.getData());
	RemoveExtension(&buf);
	EXPECT_STREQ("Old", buf.getData());
}

namespace
{
	class TestStringTable : public C4LangStringTable
	{
	public:
		void SetData(const char *data) { Data = data; OnLoad(); }
	};
}

TEST(C4GroupStringTest, ReplaceStrings)
{
	TestStringTable table;
	table.SetData("Name=Clonk\nGreeting=Hello\r\nEmpty=\n# comment\n");
	EXPECT_EQ("", table.ReplaceStrings(std::string_view("")));
	EXPECT_EQ("no dollars", table.ReplaceStrings(std::string_view("no dollars")));
	EXPECT_EQ("Hello, Clonk!", table.ReplaceStrings(std::string_view("$Greeting$, $Name$!")));
	EXPECT_EQ("[]", table.ReplaceStrings(std::string_view("[$Empty$]")));
	// Unknown names, invalid names and unterminated names stay
	EXPECT_EQ("$Unknown$ Clonk", table.ReplaceStrings(std::string_view("$Unknown$ $Name$")));
	EXPECT_EQ("$not a name$ Clonk", table.ReplaceStrings(std::string_view("$not a name$ $Name$")));
	EXPECT_EQ("costs 5$", table.ReplaceStrings(std::string_view("costs 5$")));
	// The closing $ of an invalid name doesn't start a new one
	EXPECT_EQ("$a b$Name$", table.ReplaceStrings(std::string_view("$a b$Name$")));

	std::string text = "$Name$$Name$";
	table.ReplaceStrings(text);
	EXPECT_EQ("ClonkClonk", text);

	StdStrBuf buf;
	buf.Copy("<$Name$>");
	table.ReplaceStrings(buf);
	EXPECT_STREQ("<Clonk>", buf.getData());
}
