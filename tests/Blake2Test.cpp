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

#include "C4Include.h"
#include "blake2.h"

#include <gtest/gtest.h>

#include <cstdio>
#include <string>

static std::string Blake2bHex(const std::string &input, size_t output_length)
{
	unsigned char out[BLAKE2B_OUTBYTES];
	EXPECT_EQ(0, blake2b(out, output_length, input.data(), input.size(), nullptr, 0));
	std::string hex;
	char byte[3];
	for (size_t i = 0; i < output_length; ++i)
	{
		std::snprintf(byte, sizeof(byte), "%02x", out[i]);
		hex += byte;
	}
	return hex;
}

TEST(Blake2Test, KnownDigests)
{
	// Test vector from RFC 7693, appendix A
	EXPECT_EQ("ba80a53f981c4d0d6a2797b69f12f6e94c212f14685ac4b74b12bb6fdbffa2d1"
	          "7d87c5392aab792dc252d5de4533cc9518d38aa8dbf1925ab92386edd4009923",
	          Blake2bHex("abc", 64));
	// Shorter outputs, as used by the script function _ComputeHash
	EXPECT_EQ("384264f676f39536840523f284921cdc68b6846b", Blake2bHex("abc", 20));
	EXPECT_EQ("3345524abf6bbe1809449224b5972c41790b6cf2", Blake2bHex("", 20));
}
