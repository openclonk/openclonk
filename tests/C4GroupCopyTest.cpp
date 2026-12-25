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

// Copying of entries when a packed group is written, and of the bitmaps added to it

#include <C4Include.h>
#include "c4group/C4Group.h"
#include "c4group/CStdFile.h"
#include "graphics/CSurface8.h"
#include "lib/StdColors.h"

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>

#ifndef _WIN32
#include <csignal>
#include <sys/resource.h>
#endif

namespace fs = std::filesystem;

namespace
{
	class C4GroupCopyTest : public ::testing::Test
	{
	protected:
		fs::path dir;

		void SetUp() override
		{
			dir = fs::temp_directory_path() / "oc_group_copy_test";
			fs::remove_all(dir);
			fs::create_directories(dir);
		}
		void TearDown() override
		{
			std::error_code ec;
			fs::remove_all(dir, ec);
		}
		std::string Path(const std::string &name) const { return (dir / name).string(); }
		void WriteFile(const std::string &name, const std::string &data) const
		{
			std::ofstream(dir / name, std::ios::binary) << data;
		}
		std::string ReadFile(const std::string &name) const
		{
			std::ifstream file(dir / name, std::ios::binary);
			return std::string(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
		}
		size_t FileCount() const { return std::distance(fs::directory_iterator(dir), fs::directory_iterator()); }
	};

	// Reproducible data that does not repeat and hardly compresses
	std::string MakeData(size_t size)
	{
		std::string data(size, '\0');
		uint32_t state = static_cast<uint32_t>(size) + 1;
		for (char &c : data)
		{
			state = state * 1664525 + 1013904223;
			c = static_cast<char>(state >> 24);
		}
		return data;
	}

	std::string LoadEntry(C4Group &group, const std::string &name)
	{
		StdBuf buf;
		if (!group.LoadEntry(name.c_str(), &buf)) return "(cannot load entry)";
		return std::string(static_cast<const char *>(buf.getData()), buf.getSize());
	}

	// Around the block size, and several blocks
	const std::vector<int> Sizes = { 1, 2, CStdFileBufSize - 1, CStdFileBufSize, CStdFileBufSize + 1, 2 * CStdFileBufSize, 50000 };

	std::string EntryName(int size) { return "Entry" + std::to_string(size) + ".bin"; }
}

TEST_F(C4GroupCopyTest, EntriesSurviveRewriting)
{
	// From disk to a child group, and from there to its mother
	{
		C4Group child;
		ASSERT_TRUE(child.Open(Path("Child.ocd").c_str(), true));
		for (int size : Sizes)
		{
			WriteFile(EntryName(size), MakeData(size));
			ASSERT_TRUE(child.Add(Path(EntryName(size)).c_str(), nullptr));
		}
		ASSERT_TRUE(child.Close());
		C4Group group;
		ASSERT_TRUE(group.Open(Path("Group.ocs").c_str(), true));
		for (int size : Sizes) ASSERT_TRUE(group.Add(Path(EntryName(size)).c_str(), nullptr));
		ASSERT_TRUE(group.Add(Path("Child.ocd").c_str(), nullptr));
		ASSERT_TRUE(group.Close());
	}
	// From the old to the new version of each group
	for (int pass = 0; pass < 2; ++pass)
	{
		C4Group group;
		ASSERT_TRUE(group.Open(Path("Group.ocs").c_str()));
		C4Group child;
		ASSERT_TRUE(child.OpenAsChild(&group, "Child.ocd"));
		ASSERT_TRUE(child.Add("New.txt", std::string_view("new")));
		ASSERT_TRUE(child.Close());
		ASSERT_TRUE(group.Add("New.txt", std::string_view("new")));
		ASSERT_TRUE(group.Close());
	}
	C4Group group;
	ASSERT_TRUE(group.Open(Path("Group.ocs").c_str()));
	C4Group child;
	ASSERT_TRUE(child.OpenAsChild(&group, "Child.ocd"));
	for (int size : Sizes)
	{
		EXPECT_TRUE(LoadEntry(child, EntryName(size)) == MakeData(size)) << size;
		// Extracting uses the same copying
		ASSERT_TRUE(child.ExtractEntry(EntryName(size).c_str(), Path("Extracted.bin").c_str()));
		EXPECT_TRUE(ReadFile("Extracted.bin") == MakeData(size)) << size;
	}
	for (int size : Sizes) EXPECT_TRUE(LoadEntry(group, EntryName(size)) == MakeData(size)) << size;
	EXPECT_EQ("new", LoadEntry(child, "New.txt"));
}

TEST_F(C4GroupCopyTest, SourceFileChangesSizeAfterAdding)
{
	const std::string data = MakeData(10000);
	WriteFile("Source.bin", data);
	// A longer file: The size at the time of adding counts
	{
		C4Group group;
		ASSERT_TRUE(group.Open(Path("Group.ocs").c_str(), true));
		ASSERT_TRUE(group.Add(Path("Source.bin").c_str(), "A.bin"));
		ASSERT_TRUE(group.Add("B.bin", std::string_view("next")));
		WriteFile("Source.bin", data + data);
		ASSERT_TRUE(group.Close());
	}
	{
		C4Group group;
		ASSERT_TRUE(group.Open(Path("Group.ocs").c_str()));
		EXPECT_TRUE(LoadEntry(group, "A.bin") == data);
		EXPECT_EQ("next", LoadEntry(group, "B.bin"));
	}
	// A shorter file: Error, the old group stays
	const std::string packed = ReadFile("Group.ocs");
	const size_t files = FileCount();
	{
		C4Group group;
		ASSERT_TRUE(group.Open(Path("Group.ocs").c_str()));
		ASSERT_TRUE(group.Add(Path("Source.bin").c_str(), "C.bin"));
		WriteFile("Source.bin", data.substr(0, 9999));
		EXPECT_FALSE(group.Close());
	}
	EXPECT_TRUE(ReadFile("Group.ocs") == packed);
	EXPECT_EQ(files, FileCount());
}

TEST_F(C4GroupCopyTest, TruncatedGroup)
{
	{
		C4Group group;
		ASSERT_TRUE(group.Open(Path("Group.ocs").c_str(), true));
		ASSERT_TRUE(group.Add("A.bin", std::string_view(MakeData(50000))));
		ASSERT_TRUE(group.Close());
	}
	fs::resize_file(dir / "Group.ocs", 30000);
	C4Group group;
	ASSERT_TRUE(group.Open(Path("Group.ocs").c_str()));
	ASSERT_TRUE(group.Add("New.txt", std::string_view("new")));
	EXPECT_FALSE(group.Close());
	EXPECT_EQ(30000u, fs::file_size(dir / "Group.ocs"));
	EXPECT_EQ(1u, FileCount());
}

#ifndef _WIN32
TEST_F(C4GroupCopyTest, DiskFull)
{
	{
		C4Group group;
		ASSERT_TRUE(group.Open(Path("Group.ocs").c_str(), true));
		ASSERT_TRUE(group.Add("A.bin", std::string_view(MakeData(1000))));
		ASSERT_TRUE(group.Close());
	}
	const std::string packed = ReadFile("Group.ocs");
	// A file size limit makes writing fail like a full disk does
	rlimit old_limit;
	ASSERT_EQ(0, getrlimit(RLIMIT_FSIZE, &old_limit));
	const auto old_handler = signal(SIGXFSZ, SIG_IGN);
	const rlimit limit = { 20000, old_limit.rlim_max };
	ASSERT_EQ(0, setrlimit(RLIMIT_FSIZE, &limit));
	std::vector<bool> closed;
	// With the smaller size, the write only fails when the file is closed
	for (int size : { 19500, 200000 })
	{
		C4Group group;
		EXPECT_TRUE(group.Open(Path("Group.ocs").c_str()));
		EXPECT_TRUE(group.Add("B.bin", std::string_view(MakeData(size))));
		closed.push_back(group.Close());
	}
	CSurface8 surface(140, 140);
	const bool bitmap_saved = surface.Save(Path("Bitmap.bmp").c_str());
	setrlimit(RLIMIT_FSIZE, &old_limit);
	signal(SIGXFSZ, old_handler);
	EXPECT_FALSE(closed[0]);
	EXPECT_FALSE(closed[1]);
	EXPECT_FALSE(bitmap_saved);
	EXPECT_TRUE(ReadFile("Group.ocs") == packed);
	fs::remove(dir / "Bitmap.bmp");
	EXPECT_EQ(1u, FileCount());
}
#endif

TEST_F(C4GroupCopyTest, BitmapInMemoryEqualsBitmapFile)
{
	// All paddings, and a pitch that differs from the width
	for (int width : { 1, 2, 3, 4, 5, 101 })
	{
		const int height = 7, pitch = width + 3;
		CSurface8 surface(width, height);
		auto *bits = new uint8_t[pitch * height];
		const std::string data = MakeData(pitch * height);
		std::copy(data.begin(), data.end(), bits);
		surface.Bits.reset(bits);
		surface.Pitch = pitch;
		surface.pPal->Colors[5] = C4RGB(1, 2, 3);
		// Every other pixel is unchanged
		std::vector<uint8_t> base(width * height);
		for (int i = 0; i < width * height; ++i)
			base[i] = surface.GetPix(i % width, i / width) + i % 2;

		for (const uint8_t *diff_base : { static_cast<const uint8_t *>(nullptr), static_cast<const uint8_t *>(base.data()) })
		{
			ASSERT_TRUE(surface.Save(Path("Bitmap.bmp").c_str(), nullptr, diff_base, 255));
			StdBuf buf;
			ASSERT_TRUE(surface.SaveToBuf(buf, nullptr, diff_base, 255));
			EXPECT_EQ(surface.BitmapSize(), buf.getSize());
			EXPECT_TRUE(ReadFile("Bitmap.bmp") == std::string(static_cast<const char *>(buf.getData()), buf.getSize()));

			CStdFile file;
			ASSERT_TRUE(file.Open(Path("Bitmap.bmp").c_str()));
			CSurface8 loaded;
			ASSERT_TRUE(loaded.Read(file));
			ASSERT_EQ(width, loaded.Wdt);
			ASSERT_EQ(height, loaded.Hgt);
			EXPECT_EQ(C4RGB(1, 2, 3), loaded.pPal->Colors[5]);
			for (int i = 0; i < width * height; ++i)
			{
				const uint8_t pix = surface.GetPix(i % width, i / width);
				EXPECT_EQ(diff_base && i % 2 == 0 ? 255 : pix, loaded.GetPix(i % width, i / width));
			}
		}
	}
}
