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
#include "lib/C4InputValidation.h"

#include <gtest/gtest.h>

namespace
{
	// The validated text, or the text unchanged if it was valid
	std::string Validated(std::string text, C4InVal::ValidationOption option, bool *changed = nullptr)
	{
		bool invalid = C4InVal::ValidateString(text, option);
		if (changed) *changed = invalid;
		return text;
	}
}

TEST(C4InputValidationTest, Filenames)
{
	bool changed;
	EXPECT_EQ("Player.ocp", Validated("Player.ocp", C4InVal::VAL_Filename, &changed));
	EXPECT_FALSE(changed);
	EXPECT_EQ("__/__/x", Validated("../../x", C4InVal::VAL_SubPathFilename, &changed));
	EXPECT_TRUE(changed);
	EXPECT_EQ("______x", Validated("../..\\x", C4InVal::VAL_Filename));
	EXPECT_EQ("a_b_c", Validated("a*b?c", C4InVal::VAL_FullPath));
	// Colons are always replaced, so drive letters don't survive either
	EXPECT_EQ("C_\\Clonk", Validated("C:\\Clonk", C4InVal::VAL_FullPath, &changed));
	EXPECT_TRUE(changed);
	EXPECT_EQ("C_", Validated("C:", C4InVal::VAL_FullPath));
	EXPECT_EQ("empty", Validated("", C4InVal::VAL_Filename));
}

TEST(C4InputValidationTest, Names)
{
	bool changed;
	EXPECT_EQ("Sven", Validated("  Sven ", C4InVal::VAL_NameNoEmpty, &changed));
	EXPECT_TRUE(changed);
	EXPECT_EQ("Sven", Validated("<c ff0000>Sven</c>", C4InVal::VAL_NameNoEmpty));
	EXPECT_EQ("Unknown", Validated("   ", C4InVal::VAL_NameNoEmpty));
	EXPECT_EQ("", Validated("", C4InVal::VAL_NameAllowEmpty, &changed));
	EXPECT_FALSE(changed);
	EXPECT_EQ(std::string(C4MaxName, 'x'), Validated(std::string(C4MaxName + 5, 'x'), C4InVal::VAL_NameAllowEmpty));
	EXPECT_EQ("<c ff0000>Joki</c>", Validated("<c ff0000>Joki</c>", C4InVal::VAL_NameExNoEmpty));
}

TEST(C4InputValidationTest, Irc)
{
	EXPECT_EQ("Nick_name", Validated("Nick_name", C4InVal::VAL_IRCName));
	EXPECT_EQ("Guest", Validated("1nick", C4InVal::VAL_IRCName));
	EXPECT_EQ("Guest", Validated("nickserv", C4InVal::VAL_IRCName));
	EXPECT_EQ("my_pass", Validated("my pass", C4InVal::VAL_IRCPass));
	EXPECT_EQ("secret", Validated("x", C4InVal::VAL_IRCPass));

	EXPECT_EQ("#openclonk", Validated("#openclonk", C4InVal::VAL_IRCChannel));
	EXPECT_EQ("#ab,#cd", Validated("ab,#cd", C4InVal::VAL_IRCChannel));
	EXPECT_EQ("#ab,#cd", Validated("#ab,x,#cd", C4InVal::VAL_IRCChannel));
	EXPECT_EQ("#ab,", Validated("#ab,x", C4InVal::VAL_IRCChannel));
	EXPECT_EQ("#ab", Validated("x,#ab", C4InVal::VAL_IRCChannel));
	EXPECT_EQ("#a_b", Validated("#a b", C4InVal::VAL_IRCChannel));
	EXPECT_EQ("#openclonk", Validated("x", C4InVal::VAL_IRCChannel));
}

TEST(C4InputValidationTest, CharArrayAndStdStrBuf)
{
	char buf[10] = "a/b";
	EXPECT_TRUE(C4InVal::ValidateFilename(buf, sizeof(buf) - 1));
	EXPECT_STREQ("a_b", buf);

	StdStrBuf text("  Sven ", true);
	EXPECT_TRUE(C4InVal::ValidateString(text, C4InVal::VAL_NameNoEmpty));
	EXPECT_STREQ("Sven", text.getData());
}
