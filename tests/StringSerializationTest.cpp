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
	// INI values must be inside a section (StdCompilerINIWrite asserts that)
	template <class T> std::string WriteIni(T &obj) { return DecompileToBuf<StdCompilerINIWrite>(mkNamingAdapt(obj, "Test")); }
	template <class T> void ReadIni(T &obj, const std::string &ini) { CompileFromBuf<StdCompilerINIRead>(mkNamingAdapt(obj, "Test"), ini); }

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

// Reading an empty buffer must not call memcpy with a null pointer.
// Only the sanitizer build notices that.
TEST(StringSerializationTest, EmptyBufferBinaryFormat)
{
	StdBuf written, read;
	StdBuf buf = DecompileToBuf<StdCompilerBinWrite>(written);
	CompileFromBuf<StdCompilerBinRead>(read, buf);
	EXPECT_EQ(0u, read.getSize());
}

TEST(StringSerializationTest, IniFormat)
{
	StringHolder written; written.Text = "quoted \"text\" with \\ backslash";
	std::string ini = WriteIni(written);
	EXPECT_EQ("[Test]\nText=\"quoted \\\"text\\\" with \\\\ backslash\"\n", ini);

	StringHolder read;
	ReadIni(read, ini);
	EXPECT_EQ(written.Text, read.Text);
}

TEST(StringSerializationTest, IniRawParameter)
{
	RawStringHolder written; written.Text = "a;b c";
	std::string ini = WriteIni(written);
	EXPECT_EQ("[Test]\nText=a;b c\n", ini);
	RawStringHolder read;
	ReadIni(read, ini);
	EXPECT_EQ(written.Text, read.Text);
}

TEST(StringSerializationTest, IniDefaultIsOmitted)
{
	StringHolder written;
	EXPECT_EQ("", WriteIni(written));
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
		std::string old_ini = WriteIni(old_holder);
		EXPECT_EQ(old_ini, WriteIni(new_holder));
		StringHolder read;
		ReadIni(read, old_ini);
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
	ReadIni(holder, std::string("[Test]\nText=\"0123456789\"\n"));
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
	catch (const StdCompiler::Exception &)
	{
		rejected = true;
	}
	EXPECT_TRUE(rejected);
	EXPECT_EQ(0, std::memcmp("xxxx", holder.Guard, sizeof(holder.Guard)));
}

TEST(StringSerializationTest, HexAdaptRoundTrip)
{
	struct ShaHolder
	{
		uint8_t Sha[20]{};
		void CompileFunc(StdCompiler *comp) { comp->Value(mkNamingAdapt(mkHexAdapt(Sha), "FileSHA")); }
	};
	ShaHolder written;
	for (size_t i = 0; i < sizeof(written.Sha); ++i)
		written.Sha[i] = static_cast<uint8_t>((i * 13 + 7) & 0xff);

	// INI text round-trip
	std::string ini = WriteIni(written);
	EXPECT_NE(ini.find("FileSHA=0714212e3b4855626f7c8996a3b0bdcad7e4f1fe"), std::string::npos);
	ShaHolder read_ini;
	ReadIni(read_ini, ini);
	EXPECT_EQ(0, std::memcmp(written.Sha, read_ini.Sha, sizeof(written.Sha)));

	// Binary round-trip
	StdCopyBuf bin = DecompileToBuf<StdCompilerBinWrite>(written);
	ShaHolder read_bin;
	CompileFromBuf<StdCompilerBinRead>(read_bin, bin);
	EXPECT_EQ(0, std::memcmp(written.Sha, read_bin.Sha, sizeof(written.Sha)));
}
