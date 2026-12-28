/*
 * OpenClonk, http://www.openclonk.org
 *
 * Copyright (c) 2019, The OpenClonk Team and contributors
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
#include "c4group/C4Group.h"
#include "c4group/C4PackCache.h"
#include "platform/StdFile.h"

#include <gtest/gtest.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <thread>

TEST(StdFileTest, IsWildcardStringTest)
{
	EXPECT_TRUE(IsWildcardString("ab*cde"));
	EXPECT_TRUE(IsWildcardString("abcd?e"));
	EXPECT_TRUE(IsWildcardString("[abc]de"));
	EXPECT_FALSE(IsWildcardString("foobar"));
}

TEST(StdFileTest, WildcardMatchTest)
{
	EXPECT_TRUE(WildcardMatch("abc*", "abcdefg"));
	EXPECT_FALSE(WildcardMatch("abc*", "Xabcdefg"));
	EXPECT_TRUE(WildcardMatch("a?c*g", "abcdefg"));
	EXPECT_TRUE(WildcardMatch("a[1-9]?", "a5b"));
	EXPECT_TRUE(WildcardMatch("a[abc][A-Z]", "acX"));
	EXPECT_TRUE(WildcardMatch("[[]", "["));
	EXPECT_TRUE(WildcardMatch("[[-]", "-"));
}

// In the menu the engine reads unpacked game data into memory ahead of a round.
// Reading a folder from there has to give the same files, sizes and contents.
TEST(StdFileTest, PackCacheMatchesDisk)
{
	namespace fs = std::filesystem;
	const fs::path dir = fs::temp_directory_path() / "oc_pack_cache_test";
	const fs::path sub = dir / "Sub.ocd";
	fs::remove_all(dir);
	fs::create_directories(sub);
	auto write = [](const fs::path &path, const std::string &content)
	{
		std::ofstream(path, std::ios::binary) << content;
	};
	const std::string script(5000, 'x'), image(3000, 'y');
	write(dir / "Script.c", script);   // kept in memory
	write(dir / "Graphics.png", image); // only listed
	write(dir / "Empty.txt", "");
	write(sub / "DefCore.txt", "[DefCore]");

	auto list = [](const std::string &path)
	{
		std::vector<std::pair<std::string, size_t>> files;
		for (DirectoryIterator it(path.c_str()); *it; ++it)
			files.emplace_back(*it, it.GetFileSize());
		return files;
	};
	const auto disk = list(dir.string()), disk_sub = list(sub.string());
	ASSERT_EQ(disk.size(), 4u);
	ASSERT_EQ(disk_sub.size(), 1u);

	C4PackCache::PrewarmPackAsync(dir.string().c_str());
	// The files are read after all folders are listed, all in one go
	const std::string last = (sub / "DefCore.txt").string();
	for (int i = 0; i < 1000 && !C4PackCache::TryGetFile(last.c_str()); ++i)
		std::this_thread::sleep_for(std::chrono::milliseconds(10));
	EXPECT_TRUE(C4PackCache::TryGetFile(last.c_str()));
	EXPECT_TRUE(C4PackCache::HasDirectory(dir.string().c_str()));
	EXPECT_EQ(list(dir.string()), disk);
	EXPECT_EQ(list(sub.string()), disk_sub);

	C4Group group;
	ASSERT_TRUE(group.Open(dir.string().c_str()));
	EXPECT_EQ(group.LoadEntryString("Script.c").value_or(""), script);
	EXPECT_EQ(group.LoadEntryString("Graphics.png").value_or(""), image);
	group.Close();

	C4PackCache::Shutdown();
	fs::remove_all(dir);
}
