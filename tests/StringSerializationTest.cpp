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

// Strings must keep serializing exactly as they did when they were StdStrBuf,
// so that savegames, configuration files and network packets stay compatible.

#include <C4Include.h>
#include "lib/StdAdaptors.h"
#include "lib/StdCompiler.h"

#include <gtest/gtest.h>

namespace
{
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

TEST(StringSerializationTest, BinaryFormat)
{
	// A string is written with its terminator
	std::string written = "some text";
	StdBuf buf = DecompileToBuf<StdCompilerBinWrite>(written);
	ASSERT_EQ(written.size() + 1, buf.getSize());
	EXPECT_EQ(0, std::memcmp("some text", buf.getData(), buf.getSize()));

	// and read back without it
	std::string read = "old";
	CompileFromBuf<StdCompilerBinRead>(read, buf);
	EXPECT_EQ(written, read);
	EXPECT_EQ(written.size(), read.size());
}

TEST(StringSerializationTest, IniFormat)
{
	StringHolder written; written.Text = "quoted \"text\" with \\ backslash";
	std::string ini = DecompileToBuf<StdCompilerINIWrite>(written);
	EXPECT_EQ("Text=\"quoted \\\"text\\\" with \\\\ backslash\"\n", ini);

	StringHolder read;
	CompileFromBuf<StdCompilerINIRead>(read, ini);
	EXPECT_EQ(written.Text, read.Text);
}

TEST(StringSerializationTest, IniRawParameter)
{
	RawStringHolder written; written.Text = "a;b c";
	std::string ini = DecompileToBuf<StdCompilerINIWrite>(written);
	EXPECT_EQ("Text=a;b c\n", ini);
	RawStringHolder read;
	CompileFromBuf<StdCompilerINIRead>(read, ini);
	EXPECT_EQ(written.Text, read.Text);
}

TEST(StringSerializationTest, IniDefaultIsOmitted)
{
	StringHolder written;
	EXPECT_EQ("", DecompileToBuf<StdCompilerINIWrite>(written));
}

TEST(StringSerializationTest, CharArrayMatchesString)
{
	// Configuration settings moved from char arrays to std::string
	struct CharArrayHolder
	{
		char Text[64];
		void CompileFunc(StdCompiler *comp) { comp->Value(mkNamingAdapt(mkStringAdaptM(Text), "Text", "")); }
	};
	const char *values[] = { "plain", "with space", "quote \" and \\ backslash", "semi;colon", "umlaut \xc3\xa4" };
	for (const char *value : values)
	{
		CharArrayHolder old_holder{}; std::strncpy(old_holder.Text, value, sizeof(old_holder.Text) - 1);
		StringHolder new_holder; new_holder.Text = value;
		std::string old_ini = DecompileToBuf<StdCompilerINIWrite>(old_holder);
		EXPECT_EQ(old_ini, DecompileToBuf<StdCompilerINIWrite>(new_holder));
		StringHolder read;
		CompileFromBuf<StdCompilerINIRead>(read, old_ini);
		EXPECT_EQ(value, read.Text);
	}
}

TEST(StringSerializationTest, CharArrayStaysInBounds)
{
	// Reading into a char array leaves room for the terminating zero
	struct Guarded
	{
		char Text[8];
		char Guard[4];
		void CompileFunc(StdCompiler *comp) { comp->Value(mkNamingAdapt(mkStringAdaptM(Text), "Text", "")); }
	};
	Guarded holder;
	std::memset(&holder, 'x', sizeof(holder));
	CompileFromBuf<StdCompilerINIRead>(holder, std::string("Text=\"0123456789\"\n"));
	EXPECT_STREQ("0123456", holder.Text);
	EXPECT_EQ(0, std::memcmp("xxxx", holder.Guard, sizeof(holder.Guard)));

	// Binary data with a string that doesn't fit is rejected
	auto adapt = mkStringAdaptM(holder.Text);
	CompileFromBuf<StdCompilerBinRead>(adapt, DecompileToBuf<StdCompilerBinWrite>(std::string("abcdefg")));
	EXPECT_STREQ("abcdefg", holder.Text);
	bool rejected = false;
	try
	{
		CompileFromBuf<StdCompilerBinRead>(adapt, DecompileToBuf<StdCompilerBinWrite>(std::string("abcdefgh")));
	}
	catch (StdCompiler::Exception *exc)
	{
		rejected = true;
		delete exc;
	}
	EXPECT_TRUE(rejected);
	EXPECT_EQ(0, std::memcmp("xxxx", holder.Guard, sizeof(holder.Guard)));
}
