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

// std::string must serialize exactly like StdStrBuf did, so that savegames,
// configuration files and network packets stay compatible while fields move
// from StdStrBuf to std::string.

#include <C4Include.h>
#include "lib/StdAdaptors.h"
#include "lib/StdCompiler.h"

#include <gtest/gtest.h>

namespace
{
	struct StdStrBufHolder
	{
		StdCopyStrBuf Text;
		void CompileFunc(StdCompiler *comp) { comp->Value(mkNamingAdapt(Text, "Text", "")); }
	};
	struct StringHolder
	{
		std::string Text;
		void CompileFunc(StdCompiler *comp) { comp->Value(mkNamingAdapt(Text, "Text", "")); }
	};
	struct RawStringHolder
	{
		std::string Text;
		void CompileFunc(StdCompiler *comp) { comp->Value(mkNamingAdapt(mkParAdapt(Text, StdCompiler::RCT_All), "Text", "")); }
	};
}

TEST(StringSerializationTest, BinaryRoundTrip)
{
	std::string written = "hello world", read = "old";
	StdBuf buf = DecompileToBuf<StdCompilerBinWrite>(written);
	EXPECT_EQ(written.size() + 1, buf.getSize());
	CompileFromBuf<StdCompilerBinRead>(read, buf);
	EXPECT_EQ(written, read);
	EXPECT_EQ(written.size(), read.size()); // no terminator inside the string
}

TEST(StringSerializationTest, BinaryMatchesStdStrBuf)
{
	StdCopyStrBuf old_text("some text");
	std::string new_text = "some text";
	StdBuf old_buf = DecompileToBuf<StdCompilerBinWrite>(old_text);
	StdBuf new_buf = DecompileToBuf<StdCompilerBinWrite>(new_text);
	ASSERT_EQ(old_buf.getSize(), new_buf.getSize());
	EXPECT_EQ(0, std::memcmp(old_buf.getData(), new_buf.getData(), old_buf.getSize()));

	std::string read;
	CompileFromBuf<StdCompilerBinRead>(read, old_buf);
	EXPECT_EQ("some text", read);
}

TEST(StringSerializationTest, IniMatchesStdStrBuf)
{
	StdStrBufHolder old_holder; old_holder.Text = "quoted \"text\" with \\ backslash";
	StringHolder new_holder; new_holder.Text = "quoted \"text\" with \\ backslash";
	StdStrBuf old_ini = DecompileToBuf<StdCompilerINIWrite>(old_holder);
	StdStrBuf new_ini = DecompileToBuf<StdCompilerINIWrite>(new_holder);
	EXPECT_STREQ(old_ini.getData(), new_ini.getData());

	StringHolder read;
	CompileFromBuf<StdCompilerINIRead>(read, old_ini);
	EXPECT_EQ(new_holder.Text, read.Text);
}

TEST(StringSerializationTest, IniRawParameter)
{
	RawStringHolder written; written.Text = "a;b c";
	StdStrBuf ini = DecompileToBuf<StdCompilerINIWrite>(written);
	RawStringHolder read;
	CompileFromBuf<StdCompilerINIRead>(read, ini);
	EXPECT_EQ(written.Text, read.Text);
}

TEST(StringSerializationTest, StdStrBufInterop)
{
	StdStrBuf null_buf;
	EXPECT_EQ(std::string_view(), std::string_view(null_buf));
	EXPECT_EQ(std::string(), std::string(null_buf));

	StdCopyStrBuf buf("text");
	std::string_view view = buf;
	EXPECT_EQ("text", view);
	std::string copy = buf;
	EXPECT_EQ("text", copy);

	StdStrBuf from_string = std::string("other");
	EXPECT_STREQ("other", from_string.getData());
}
