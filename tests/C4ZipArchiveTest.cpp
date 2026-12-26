/*
 * OpenClonk, http://www.openclonk.org
 *
 * Distributed under the terms of the ISC license; see accompanying file
 * "COPYING" for details.
 */

/* Unit tests for C4ZipArchive and ZIP-backed C4Group */

#include <C4Include.h>
#include "c4group/C4Group.h"
#include "c4group/C4ZipArchive.h"
#include "platform/StdFile.h"

#include <gtest/gtest.h>
#include <zlib.h>

#include <algorithm>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace
{
	class TempDirGuard
	{
	public:
		explicit TempDirGuard(const std::string &tag)
		{
			path_ = fs::temp_directory_path() / ("oc_zip_test_" + tag);
			std::error_code ec;
			fs::remove_all(path_, ec);
			fs::create_directories(path_);
		}
		~TempDirGuard()
		{
			C4Group_SetTempPath("");
			C4ZipArchive::ClearCache();
			std::error_code ec;
			fs::remove_all(path_, ec);
		}
		const fs::path &path() const { return path_; }
		std::string str() const { return path_.string(); }
		std::string sub(const std::string &rel) const { return (path_ / rel).string(); }

	private:
		fs::path path_;
	};

	void WriteTextFile(const fs::path &p, const std::string &content)
	{
		fs::create_directories(p.parent_path());
		std::ofstream ofs(p, std::ios::binary);
		ASSERT_TRUE(ofs.good());
		ofs.write(content.data(), static_cast<std::streamsize>(content.size()));
	}

	std::vector<uint8_t> ReadBinaryFile(const fs::path &p)
	{
		std::ifstream ifs(p, std::ios::binary);
		EXPECT_TRUE(ifs.good());
		return std::vector<uint8_t>(std::istreambuf_iterator<char>(ifs), std::istreambuf_iterator<char>());
	}

	// Script-like text that no two compression levels treat the same
	std::string MakeText(size_t size, uint32_t seed)
	{
		static const char *const words[] = {"func ", "var ", "return ", "CreateObject(", "GetX()", "GetY()", ", ", ");\n", "if (", "this.", "Random(", "\t", "10", "42 "};
		std::string text;
		while (text.size() < size)
		{
			seed = seed * 1103515245u + 12345u;
			text += words[(seed >> 16) % std::size(words)];
			if ((seed >> 24) % 7 == 0) text += std::to_string(seed >> 12);
		}
		text.resize(size);
		return text;
	}

	std::vector<uint8_t> Bytes(const std::string &text) { return {text.begin(), text.end()}; }

	std::vector<uint8_t> Deflate(const std::string &text, int level)
	{
		z_stream zs{};
		EXPECT_EQ(deflateInit2(&zs, level, Z_DEFLATED, -MAX_WBITS, 8, Z_DEFAULT_STRATEGY), Z_OK);
		std::vector<uint8_t> out(deflateBound(&zs, static_cast<uLong>(text.size())));
		zs.next_in = reinterpret_cast<Bytef *>(const_cast<char *>(text.data()));
		zs.avail_in = static_cast<uInt>(text.size());
		zs.next_out = out.data();
		zs.avail_out = static_cast<uInt>(out.size());
		EXPECT_EQ(deflate(&zs, Z_FINISH), Z_STREAM_END);
		out.resize(zs.total_out);
		deflateEnd(&zs);
		return out;
	}

	using FileList = std::vector<std::pair<std::string, std::string>>;

	struct ForeignZipOptions
	{
		int level = 6; // 0 for STORE
		uint16_t flags = 0x0800;
		uint16_t dos_time = 0;
		bool extra_field = false;
		bool data_descriptor = false;
		size_t junk_after_stream = 0;
		std::string comment;
	};

	// Another tool's ZIP. The default options imitate our own layout.
	std::vector<uint8_t> MakeForeignZip(const FileList &files, const ForeignZipOptions &opt)
	{
		std::vector<uint8_t> zip, cd;
		auto put = [](std::vector<uint8_t> &out, uint32_t value, int size)
		{
			for (int i = 0; i < size; ++i) out.push_back(static_cast<uint8_t>(value >> (8 * i)));
		};
		for (const auto &[name, text] : files)
		{
			const uint32_t offset = static_cast<uint32_t>(zip.size());
			std::vector<uint8_t> payload = opt.level ? Deflate(text, opt.level) : Bytes(text);
			payload.insert(payload.end(), opt.junk_after_stream, 0);
			const uint32_t crc = static_cast<uint32_t>(crc32(0, reinterpret_cast<const Bytef *>(text.data()), static_cast<uInt>(text.size())));
			auto put_common = [&](std::vector<uint8_t> &out, bool sizes)
			{
				put(out, 20, 2);
				put(out, opt.flags | (opt.data_descriptor ? 8 : 0), 2);
				put(out, opt.level ? 8 : 0, 2);
				put(out, opt.dos_time, 2);
				put(out, 0x21, 2);
				put(out, sizes ? crc : 0, 4);
				put(out, sizes ? static_cast<uint32_t>(payload.size()) : 0, 4);
				put(out, sizes ? static_cast<uint32_t>(text.size()) : 0, 4);
				put(out, static_cast<uint32_t>(name.size()), 2);
			};
			put(zip, 0x04034b50, 4);
			put_common(zip, !opt.data_descriptor);
			put(zip, opt.extra_field ? 6 : 0, 2);
			zip.insert(zip.end(), name.begin(), name.end());
			if (opt.extra_field) { put(zip, 0x7875, 2); put(zip, 2, 2); put(zip, 1, 2); }
			zip.insert(zip.end(), payload.begin(), payload.end());
			if (opt.data_descriptor)
			{
				put(zip, 0x08074b50, 4);
				put(zip, crc, 4);
				put(zip, static_cast<uint32_t>(payload.size()), 4);
				put(zip, static_cast<uint32_t>(text.size()), 4);
			}
			put(cd, 0x02014b50, 4);
			put(cd, (3 << 8) | 20, 2);
			put_common(cd, true);
			put(cd, 0, 8); // no extra field, no comment, first disk
			put(cd, 0100644u << 16, 4);
			put(cd, offset, 4);
			cd.insert(cd.end(), name.begin(), name.end());
		}
		const uint32_t cd_offset = static_cast<uint32_t>(zip.size());
		zip.insert(zip.end(), cd.begin(), cd.end());
		put(zip, 0x06054b50, 4);
		put(zip, 0, 4);
		put(zip, static_cast<uint32_t>(files.size()), 2);
		put(zip, static_cast<uint32_t>(files.size()), 2);
		put(zip, static_cast<uint32_t>(cd.size()), 4);
		put(zip, cd_offset, 4);
		put(zip, static_cast<uint32_t>(opt.comment.size()), 2);
		zip.insert(zip.end(), opt.comment.begin(), opt.comment.end());
		return zip;
	}

	std::vector<uint8_t> WriteCanonical(const FileList &files)
	{
		C4ZipWriter w;
		for (const auto &[name, text] : files) EXPECT_TRUE(w.AddMemoryEntry(name, Bytes(text)));
		std::vector<uint8_t> zip;
		EXPECT_TRUE(w.WriteToMemory(zip));
		return zip;
	}

	std::vector<uint8_t> Rewrite(const std::shared_ptr<C4ZipArchive> &archive)
	{
		C4ZipWriter w;
		for (size_t i = 0; i < archive->Entries().size(); ++i)
			EXPECT_TRUE(w.AddArchiveEntry(archive->Entries()[i].path, archive, static_cast<int>(i), archive->Entries()[i].is_executable));
		for (const std::string &dir : archive->EmptyDirs()) EXPECT_TRUE(w.AddEmptyDir(dir));
		std::vector<uint8_t> zip;
		std::string err;
		EXPECT_TRUE(w.WriteToMemory(zip, nullptr, &err)) << err;
		return zip;
	}

	const std::string kIncompressible = [] {
		std::string out;
		uint32_t x = 1;
		for (int i = 0; i < 5000; ++i) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; out.push_back(static_cast<char>(x)); }
		return out;
	}();
}

TEST(C4ZipArchiveTest, PathNormalizationAndJunkFiltering)
{
	std::string norm;
	bool is_dir = false;

	EXPECT_TRUE(C4ZipArchive::NormalizePath("Sub\\Dir\\File.txt", norm, is_dir));
	EXPECT_EQ(norm, "Sub/Dir/File.txt");
	EXPECT_FALSE(is_dir);

	EXPECT_TRUE(C4ZipArchive::NormalizePath("Sub/Dir/", norm, is_dir));
	EXPECT_EQ(norm, "Sub/Dir");
	EXPECT_TRUE(is_dir);

	EXPECT_TRUE(C4ZipArchive::NormalizePath("./a/./b.c", norm, is_dir));
	EXPECT_EQ(norm, "a/b.c");
	EXPECT_FALSE(is_dir);

	// Unsafe paths must be rejected
	EXPECT_FALSE(C4ZipArchive::NormalizePath("../escape.txt", norm, is_dir));
	EXPECT_FALSE(C4ZipArchive::NormalizePath("a/../../escape.txt", norm, is_dir));
	EXPECT_FALSE(C4ZipArchive::NormalizePath("/etc/passwd", norm, is_dir));
	EXPECT_FALSE(C4ZipArchive::NormalizePath("C:/Windows/System32", norm, is_dir));
	EXPECT_FALSE(C4ZipArchive::NormalizePath(std::string_view("a\0b", 3), norm, is_dir));

	// OS junk filtering
	EXPECT_TRUE(C4ZipArchive::IsJunkPath("__MACOSX/foo.txt"));
	EXPECT_TRUE(C4ZipArchive::IsJunkPath("sub/.DS_Store"));
	EXPECT_TRUE(C4ZipArchive::IsJunkPath("Thumbs.db"));
	EXPECT_FALSE(C4ZipArchive::IsJunkPath("Scenario.txt"));
}

TEST(C4ZipArchiveTest, CanonicalWriterDeterminismAndStoreVsDeflate)
{
	const std::string compressible(4096, 'A');
	const std::vector<uint8_t> text_bytes(compressible.begin(), compressible.end());
	const std::vector<uint8_t> fake_png(256, 0x42);

	C4ZipWriter w1;
	ASSERT_TRUE(w1.AddMemoryEntry("b/Script.c", text_bytes));
	ASSERT_TRUE(w1.AddMemoryEntry("a/Icon.png", fake_png));
	ASSERT_TRUE(w1.AddMemoryEntry("Empty.txt", {}));

	C4ZipWriter w2;
	ASSERT_TRUE(w2.AddMemoryEntry("Empty.txt", {}));
	ASSERT_TRUE(w2.AddMemoryEntry("a/Icon.png", fake_png));
	ASSERT_TRUE(w2.AddMemoryEntry("b/Script.c", text_bytes));

	std::vector<uint8_t> z1, z2;
	ASSERT_TRUE(w1.WriteToMemory(z1));
	ASSERT_TRUE(w2.WriteToMemory(z2));
	EXPECT_EQ(z1, z2);

	auto archive = C4ZipArchive::OpenFromMemory(z1);
	ASSERT_NE(archive, nullptr);
	ASSERT_EQ(archive->Entries().size(), 3u);

	// Entries are canonically sorted by hot-first tier, then UTF-8 path:
	// tier 2 (Icon.png) -> tier 3 (Script.c) -> tier 4 (Empty.txt)
	EXPECT_EQ(archive->Entries()[0].path, "a/Icon.png");
	EXPECT_EQ(archive->Entries()[0].compression_method, 0u); // STORE (.png)
	EXPECT_EQ(archive->Entries()[1].path, "b/Script.c");
	EXPECT_EQ(archive->Entries()[1].compression_method, 8u); // DEFLATE (.c)
	EXPECT_LT(archive->Entries()[1].compressed_size, archive->Entries()[1].uncompressed_size);
	EXPECT_EQ(archive->Entries()[2].path, "Empty.txt");
	EXPECT_EQ(archive->Entries()[2].compression_method, 0u); // STORE (empty)

	// Verify STORE entry is 4-byte aligned in memory and zero-copy readable
	size_t view_size = 0;
	const uint8_t *view = archive->GetStoredEntryView(0, view_size);
	ASSERT_NE(view, nullptr);
	EXPECT_EQ(view_size, fake_png.size());
	EXPECT_EQ(reinterpret_cast<uintptr_t>(view) % 4u, 0u);
	EXPECT_EQ(std::memcmp(view, fake_png.data(), fake_png.size()), 0);

	std::vector<uint8_t> out;
	ASSERT_TRUE(archive->ReadEntry(1, out));
	EXPECT_EQ(out, text_bytes);
}

TEST(C4ZipArchiveTest, CrcMismatchIsRejected)
{
	const std::vector<uint8_t> payload = {'h', 'e', 'l', 'l', 'o', ' ', 'z', 'i', 'p', '!'};
	C4ZipWriter w;
	ASSERT_TRUE(w.AddMemoryEntry("test.png", payload)); // stored uncompressed for easy bit flip
	std::vector<uint8_t> zip_bytes;
	ASSERT_TRUE(w.WriteToMemory(zip_bytes));

	// Locate payload in the ZIP bytes and flip one bit
	auto it = std::search(zip_bytes.begin(), zip_bytes.end(), payload.begin(), payload.end());
	ASSERT_NE(it, zip_bytes.end());
	*it ^= 0x01;

	auto archive = C4ZipArchive::OpenFromMemory(zip_bytes);
	ASSERT_NE(archive, nullptr);
	std::vector<uint8_t> out;
	std::string err;
	EXPECT_FALSE(archive->ReadEntry(0, out, &err));
	EXPECT_NE(err.find("CRC"), std::string::npos);
}

TEST(C4ZipArchiveTest, C4GroupNestedPrefixViewsAndCrcParityWithLegacy)
{
	TempDirGuard tmp("nested_parity");
	C4Group_SetSortList(C4CFN_FLS);
	C4Group_SetTempPath(tmp.str().c_str());
	fs::path src = tmp.path() / "Folder.ocf";
	WriteTextFile(src / "Title.txt", "DE:Ordner\nUS:Folder\n");
	WriteTextFile(src / "Alpha.ocs" / "Scenario.txt", "[Head]\nTitle=Alpha\n");
	WriteTextFile(src / "Alpha.ocs" / "Script.c", "func Initialize() { return true; }\n");
	WriteTextFile(src / "Alpha.ocs" / "Local.ocd" / "DefCore.txt", "[DefCore]\nid=LDEF\n");
	WriteTextFile(src / "Beta.ocs" / "Scenario.txt", "[Head]\nTitle=Beta\n");

	std::string legacy_path = tmp.sub("Legacy.ocf");
	std::string zip_path = tmp.sub("Zip.ocf");

	ASSERT_TRUE(C4Group_PackDirectoryToZip(src.string().c_str(), zip_path.c_str()));
	ASSERT_TRUE(C4Group_PackDirectoryTo(src.string().c_str(), legacy_path.c_str())) << "src=" << src.string() << " dst=" << legacy_path;

	EXPECT_TRUE(C4Group_IsGroup(legacy_path.c_str()));
	EXPECT_TRUE(C4Group_IsGroup(zip_path.c_str()));
	EXPECT_FALSE(C4ZipArchive::IsZipFile(legacy_path.c_str()));
	EXPECT_TRUE(C4ZipArchive::IsZipFile(zip_path.c_str()));

	C4Group g_dir, g_legacy, g_zip;
	ASSERT_TRUE(g_dir.Open(src.string().c_str()));
	ASSERT_TRUE(g_legacy.Open(legacy_path.c_str()));
	ASSERT_TRUE(g_zip.Open(zip_path.c_str()));

	EXPECT_FALSE(g_legacy.IsZip());
	EXPECT_TRUE(g_zip.IsPacked());
	EXPECT_TRUE(g_zip.IsZip());

	// EntryCRC32 must match across unpacked dir, legacy C4Group, and ZIP!
	EXPECT_EQ(g_zip.EntryCRC32(), g_legacy.EntryCRC32());
	EXPECT_EQ(g_zip.EntryCRC32(), g_dir.EntryCRC32());

	// Read top-level file
	auto title = g_zip.LoadEntryString("Title.txt");
	ASSERT_TRUE(title.has_value());
	EXPECT_EQ(*title, "DE:Ordner\nUS:Folder\n");

	// OpenAsChild prefix view (depth 1 & depth 2)
	C4Group alpha;
	ASSERT_TRUE(alpha.OpenAsChild(&g_zip, "Alpha.ocs"));
	EXPECT_TRUE(alpha.IsZip());
	auto script = alpha.LoadEntryString("Script.c");
	ASSERT_TRUE(script.has_value());
	EXPECT_EQ(*script, "func Initialize() { return true; }\n");

	C4Group local_def;
	ASSERT_TRUE(local_def.OpenAsChild(&alpha, "Local.ocd"));
	EXPECT_TRUE(local_def.IsZip());
	auto defcore = local_def.LoadEntryString("DefCore.txt");
	ASSERT_TRUE(defcore.has_value());
	EXPECT_EQ(*defcore, "[DefCore]\nid=LDEF\n");

	// Direct nested path Open(".../Zip.ocf/Alpha.ocs/Local.ocd")
	C4Group direct;
	std::string direct_path = zip_path + DirectorySeparator + "Alpha.ocs" + DirectorySeparator + "Local.ocd";
	ASSERT_TRUE(direct.Open(direct_path.c_str()));
	EXPECT_TRUE(direct.IsZip());
	EXPECT_EQ(direct.LoadEntryString("DefCore.txt"), std::optional<std::string>("[DefCore]\nid=LDEF\n"));
}

TEST(C4ZipArchiveTest, C4GroupModifyChildAndExtractRoundTrip)
{
	TempDirGuard tmp("modify_extract");
	fs::path src = tmp.path() / "Pack.ocf";
	WriteTextFile(src / "Keep.txt", "keep-me");
	WriteTextFile(src / "Remove.txt", "delete-me");
	WriteTextFile(src / "RenameMe.txt", "renamed-content");
	WriteTextFile(src / "Sub.ocs" / "Scenario.txt", "v1");

	std::string zip_path = tmp.sub("Pack.ocf.zip");
	ASSERT_TRUE(C4Group_PackDirectoryToZip(src.string().c_str(), zip_path.c_str()));

	// Modify top-level and nested child group
	{
		C4Group grp;
		ASSERT_TRUE(grp.Open(zip_path.c_str()));
		ASSERT_TRUE(grp.DeleteEntry("Remove.txt"));
		ASSERT_TRUE(grp.Rename("RenameMe.txt", "Renamed.txt"));
		ASSERT_TRUE(grp.Add("Added.txt", std::string_view("hello-added")));

		C4Group sub;
		ASSERT_TRUE(sub.OpenAsChild(&grp, "Sub.ocs"));
		ASSERT_TRUE(sub.Add("Scenario.txt", std::string_view("v2")));
		ASSERT_TRUE(sub.Add("Extra.txt", std::string_view("extra-in-sub")));
		ASSERT_TRUE(sub.Close());

		ASSERT_TRUE(grp.Close()) << "grp.Close() error: " << grp.GetError();
	}

	// Verify persisted changes and that Sub.ocs stayed flattened (no ZIP-inside-ZIP)
	{
		auto raw_zip = C4ZipArchive::Open(zip_path.c_str());
		ASSERT_NE(raw_zip, nullptr);
		EXPECT_TRUE(raw_zip->HasDirectory("Sub.ocs/"));

		C4Group grp;
		ASSERT_TRUE(grp.Open(zip_path.c_str()));
		EXPECT_TRUE(grp.IsZip());
		EXPECT_FALSE(grp.FindEntry("Remove.txt"));
		EXPECT_FALSE(grp.FindEntry("RenameMe.txt"));
		EXPECT_EQ(grp.LoadEntryString("Keep.txt"), std::optional<std::string>("keep-me"));
		EXPECT_EQ(grp.LoadEntryString("Renamed.txt"), std::optional<std::string>("renamed-content"));
		EXPECT_EQ(grp.LoadEntryString("Added.txt"), std::optional<std::string>("hello-added"));

		C4Group sub;
		ASSERT_TRUE(sub.OpenAsChild(&grp, "Sub.ocs"));
		EXPECT_EQ(sub.LoadEntryString("Scenario.txt"), std::optional<std::string>("v2"));
		EXPECT_EQ(sub.LoadEntryString("Extra.txt"), std::optional<std::string>("extra-in-sub"));

		// Extract everything to a fresh directory and verify files
		fs::path extracted = tmp.path() / "Extracted";
		fs::create_directories(extracted);
		ASSERT_TRUE(grp.Extract("*", extracted.string().c_str()));
		EXPECT_EQ(ReadBinaryFile(extracted / "Keep.txt"), std::vector<uint8_t>({'k','e','e','p','-','m','e'}));
		EXPECT_EQ(ReadBinaryFile(extracted / "Sub.ocs" / "Scenario.txt"), std::vector<uint8_t>({'v','2'}));
		EXPECT_EQ(ReadBinaryFile(extracted / "Sub.ocs" / "Extra.txt"), std::vector<uint8_t>({'e','x','t','r','a','-','i','n','-','s','u','b'}));
	}
}

TEST(C4ZipArchiveTest, LegacyGroupContainingZipChild)
{
	TempDirGuard tmp("legacy_with_zip_child");
	C4Group_SetSortList(C4CFN_FLS);
	C4Group_SetTempPath(tmp.str().c_str());

	// Pack a ZIP child .ocd
	fs::path child_src = tmp.path() / "ChildSrc.ocd";
	WriteTextFile(child_src / "DefCore.txt", "[DefCore]\nid=ZCHD\n");
	fs::path outer_dir = tmp.path() / "Outer.ocf";
	fs::create_directories(outer_dir);
	WriteTextFile(outer_dir / "Title.txt", "US:Outer\n");
	ASSERT_TRUE(C4Group_PackDirectoryToZip(child_src.string().c_str(), (outer_dir / "Child.ocd").string().c_str()));

	// Pack outer_dir as a LEGACY C4Group containing the ZIP child
	std::string legacy_outer = tmp.sub("OuterLegacy.ocf");
	ASSERT_TRUE(C4Group_PackDirectoryTo(outer_dir.string().c_str(), legacy_outer.c_str()));

	// Open legacy outer group and access the nested ZIP child
	C4Group outer;
	ASSERT_TRUE(outer.Open(legacy_outer.c_str()));
	EXPECT_FALSE(outer.IsZip());
	C4Group child;
	ASSERT_TRUE(child.OpenAsChild(&outer, "Child.ocd"));
	EXPECT_TRUE(child.IsZip());
	EXPECT_EQ(child.LoadEntryString("DefCore.txt"), std::optional<std::string>("[DefCore]\nid=ZCHD\n"));
}

TEST(C4ZipArchiveTest, ModifyZipChildOfUnpackedFolder)
{
	TempDirGuard tmp("zip_child_of_unpacked");
	fs::path folder = tmp.path() / "RootFolder";
	fs::path scen_src = tmp.path() / "ScenSrc.ocs";
	WriteTextFile(scen_src / "Scenario.txt", "v1");
	fs::create_directories(folder);
	std::string child_zip_path = (folder / "Test.ocs").string();
	ASSERT_TRUE(C4Group_PackDirectoryToZip(scen_src.string().c_str(), child_zip_path.c_str()));

	// Open parent folder (unpacked), open Test.ocs as child, modify and close
	{
		C4Group parent;
		ASSERT_TRUE(parent.Open(folder.string().c_str()));
		EXPECT_FALSE(parent.IsPacked());

		C4Group child;
		ASSERT_TRUE(child.OpenAsChild(&parent, "Test.ocs"));
		EXPECT_TRUE(child.IsZip());
		ASSERT_TRUE(child.Add("Scenario.txt", std::string_view("v2")));
		ASSERT_TRUE(child.Add("New.txt", std::string_view("hello")));
		ASSERT_TRUE(child.Close()) << child.GetError();
		ASSERT_TRUE(parent.Close());
	}

	// File on disk must remain a valid uncompressed ZIP (not double-gzipped) with updated contents
	EXPECT_TRUE(C4ZipArchive::IsZipFile(child_zip_path.c_str()));
	C4Group reopened;
	ASSERT_TRUE(reopened.Open(child_zip_path.c_str()));
	EXPECT_TRUE(reopened.IsZip());
	EXPECT_EQ(reopened.LoadEntryString("Scenario.txt"), std::optional<std::string>("v2"));
	EXPECT_EQ(reopened.LoadEntryString("New.txt"), std::optional<std::string>("hello"));
}

TEST(C4ZipArchiveTest, NestedPackedGroupsInsideZip)
{
	TempDirGuard tmp("nested_packed_in_zip");
	C4Group_SetSortList(C4CFN_FLS);
	C4Group_SetTempPath(tmp.str().c_str());

	fs::path zchild_src = tmp.path() / "ZipChildSrc.ocd";
	WriteTextFile(zchild_src / "DefCore.txt", "zip-child");
	fs::path lchild_src = tmp.path() / "LegacyChildSrc.ocd";
	WriteTextFile(lchild_src / "DefCore.txt", "legacy-child");

	fs::path outer_src = tmp.path() / "OuterSrc.ocf";
	fs::create_directories(outer_src);
	ASSERT_TRUE(C4Group_PackDirectoryToZip(zchild_src.string().c_str(), (outer_src / "ZipChild.ocd").string().c_str()));
	ASSERT_TRUE(C4Group_PackDirectoryTo(lchild_src.string().c_str(), (outer_src / "LegacyChild.ocd").string().c_str()));

	std::string outer_zip = tmp.sub("Outer.ocf");
	ASSERT_TRUE(C4Group_PackDirectoryToZip(outer_src.string().c_str(), outer_zip.c_str()));

	C4Group outer;
	ASSERT_TRUE(outer.Open(outer_zip.c_str()));
	EXPECT_TRUE(outer.IsZip());

	C4Group zchild;
	ASSERT_TRUE(zchild.OpenAsChild(&outer, "ZipChild.ocd"));
	EXPECT_TRUE(zchild.IsZip());
	EXPECT_EQ(zchild.LoadEntryString("DefCore.txt"), std::optional<std::string>("zip-child"));

	C4Group lchild;
	ASSERT_TRUE(lchild.OpenAsChild(&outer, "LegacyChild.ocd"));
	EXPECT_FALSE(lchild.IsZip());
	EXPECT_EQ(lchild.LoadEntryString("DefCore.txt"), std::optional<std::string>("legacy-child"));
}

TEST(C4ZipArchiveTest, MalformedAndHostileZipsRejected)
{
	// Create a valid baseline ZIP
	C4ZipWriter w;
	const std::string text(128, 'Z');
	ASSERT_TRUE(w.AddMemoryEntry("data.txt", std::vector<uint8_t>(text.begin(), text.end())));
	std::vector<uint8_t> valid;
	ASSERT_TRUE(w.WriteToMemory(valid));

	// Locate Central Directory header signature PK\x01\x02
	const std::vector<uint8_t> cd_sig = {0x50, 0x4b, 0x01, 0x02};
	auto cd_it = std::search(valid.begin(), valid.end(), cd_sig.begin(), cd_sig.end());
	ASSERT_NE(cd_it, valid.end());
	const size_t cd_pos = static_cast<size_t>(cd_it - valid.begin());

	// 1. Encrypted entry flag (bit 0 of GP flags at cd_pos + 8)
	{
		std::vector<uint8_t> bad = valid;
		bad[cd_pos + 8] |= 0x01u;
		std::string err;
		EXPECT_EQ(C4ZipArchive::OpenFromMemory(std::move(bad), &err), nullptr);
	}

	// 2. Huge declared uncompressed size (exceeds deflate ratio / max cap)
	{
		std::vector<uint8_t> bad = valid;
		bad[cd_pos + 24] = 0xffu;
		bad[cd_pos + 25] = 0xffu;
		bad[cd_pos + 26] = 0xffu;
		bad[cd_pos + 27] = 0x7fu;
		std::string err;
		EXPECT_EQ(C4ZipArchive::OpenFromMemory(std::move(bad), &err), nullptr);
	}

	// 3. Out-of-bounds local header offset
	{
		std::vector<uint8_t> bad = valid;
		bad[cd_pos + 42] = 0xfeu;
		bad[cd_pos + 43] = 0xffu;
		bad[cd_pos + 44] = 0xffu;
		bad[cd_pos + 45] = 0x7fu;
		std::string err;
		EXPECT_EQ(C4ZipArchive::OpenFromMemory(std::move(bad), &err), nullptr);
	}

	// 4. Multi-disk EOCD
	{
		std::vector<uint8_t> bad = valid;
		const size_t eocd_pos = bad.size() - 22;
		bad[eocd_pos + 4] = 1;
		std::string err;
		EXPECT_EQ(C4ZipArchive::OpenFromMemory(std::move(bad), &err), nullptr);
	}

	// 5. Truncated archive
	{
		std::vector<uint8_t> bad(valid.begin(), valid.begin() + 24);
		std::string err;
		EXPECT_EQ(C4ZipArchive::OpenFromMemory(std::move(bad), &err), nullptr);
	}
}

TEST(C4ZipArchiveTest, OverwriteZipAfterCloseReleasesHandles)
{
	TempDirGuard tmp("overwrite_after_close");
	fs::path src = tmp.path() / "PackSrc.ocd";
	WriteTextFile(src / "A.txt", "first");
	std::string zip_path = tmp.sub("Pack.ocd");
	ASSERT_TRUE(C4Group_PackDirectoryToZip(src.string().c_str(), zip_path.c_str()));

	// Open and close via C4Group (goes through OpenCached)
	{
		C4Group g;
		ASSERT_TRUE(g.Open(zip_path.c_str()));
		EXPECT_EQ(g.LoadEntryString("A.txt"), std::optional<std::string>("first"));
		ASSERT_TRUE(g.Close());
	}

	// External erase/overwrite must succeed immediately on Windows without calling InvalidateCache
	ASSERT_TRUE(EraseFile(zip_path.c_str()));
	WriteTextFile(src / "A.txt", "second");
	ASSERT_TRUE(C4Group_PackDirectoryToZip(src.string().c_str(), zip_path.c_str()));

	C4Group g2;
	ASSERT_TRUE(g2.Open(zip_path.c_str()));
	EXPECT_EQ(g2.LoadEntryString("A.txt"), std::optional<std::string>("second"));
}

TEST(C4ZipArchiveTest, CopiedEntriesGiveSameBytesAsCompressing)
{
	const FileList files = {
		{"Sub.ocd/DefCore.txt", MakeText(300, 1)}, {"Sub.ocd/Script.c", MakeText(40000, 2)},
		{"Big.txt", MakeText(700000, 3)}, {"Medium.txt", MakeText(60000, 4)}, {"Rename.txt", MakeText(30000, 5)},
		{"Image.png", MakeText(20001, 6)}, {"Noise.bin", kIncompressible}, {"Empty.txt", ""}, {"Tiny.txt", "a"},
	};
	C4ZipWriter w;
	for (const auto &[name, text] : files) ASSERT_TRUE(w.AddMemoryEntry(name, Bytes(text), name == "Medium.txt"));
	ASSERT_TRUE(w.AddEmptyDir("Another.ocd"));
	ASSERT_TRUE(w.AddEmptyDir("Zero.ocd/Nested"));
	std::vector<uint8_t> original;
	ASSERT_TRUE(w.WriteToMemory(original));
	auto archive = C4ZipArchive::OpenFromMemory(original);
	ASSERT_NE(archive, nullptr);
	EXPECT_TRUE(archive->CanCopyDeflated());
	EXPECT_EQ(Rewrite(archive), original);

	// One entry replaced, one deleted, one added, and names that change between STORE and DEFLATE
	C4ZipWriter changed, full;
	for (size_t i = 0; i < archive->Entries().size(); ++i)
	{
		const auto &ent = archive->Entries()[i];
		if (ent.path == "Tiny.txt") continue;
		std::string name = ent.path;
		if (name == "Rename.txt") name = "Renamed.ogg";
		if (name == "Image.png") name = "Image.bmp";
		if (name == "Big.txt") name = "Sub.ocd/Big.c";
		std::vector<uint8_t> data;
		ASSERT_TRUE(archive->ReadEntry(static_cast<int>(i), data));
		ASSERT_TRUE(changed.AddArchiveEntry(name, archive, static_cast<int>(i), ent.is_executable));
		ASSERT_TRUE(full.AddMemoryEntry(name, std::move(data), ent.is_executable));
	}
	for (C4ZipWriter *writer : {&changed, &full})
	{
		ASSERT_TRUE(writer->AddMemoryEntry("Sub.ocd/Script.c", Bytes(MakeText(41000, 7))));
		ASSERT_TRUE(writer->AddMemoryEntry("New.txt", Bytes(MakeText(5000, 8))));
	}
	std::vector<uint8_t> changed_zip, full_zip;
	ASSERT_TRUE(changed.WriteToMemory(changed_zip));
	ASSERT_TRUE(full.WriteToMemory(full_zip));
	EXPECT_EQ(changed_zip, full_zip);
	// The result can be the source of the next save
	EXPECT_TRUE(C4ZipArchive::OpenFromMemory(changed_zip)->CanCopyDeflated());
}

TEST(C4ZipArchiveTest, ForeignArchivesAreCompressedAgain)
{
	const FileList files = {{"A.txt", MakeText(50000, 1)}, {"B.txt", MakeText(600000, 2)}, {"C.txt", MakeText(30, 3)}, {"D.txt", MakeText(40000, 4)}};
	const std::vector<uint8_t> canonical = WriteCanonical(files);
	// The imitation must be perfect, or the cases below would not test what they say
	ASSERT_EQ(MakeForeignZip({files[0], files[1], files[3]}, {}), WriteCanonical({files[0], files[1], files[3]}));

	std::vector<std::pair<std::string, ForeignZipOptions>> cases;
	for (int level : {0, 1, 2, 3, 4, 5, 7, 8, 9})
	{
		cases.emplace_back("level " + std::to_string(level), ForeignZipOptions{});
		cases.back().second.level = level;
	}
	auto add = [&](const char *name) -> ForeignZipOptions & { cases.emplace_back(name, ForeignZipOptions{}); return cases.back().second; };
	add("flags").flags = 0;
	add("time").dos_time = 0x6000;
	add("extra field").extra_field = true;
	add("data descriptor").data_descriptor = true;
	add("junk after stream").junk_after_stream = 5;
	add("comment").comment = "made elsewhere";
	for (const auto &[name, options] : cases)
	{
		SCOPED_TRACE(name);
		auto archive = C4ZipArchive::OpenFromMemory(MakeForeignZip(files, options));
		ASSERT_NE(archive, nullptr);
		EXPECT_FALSE(archive->CanCopyDeflated());
		EXPECT_EQ(Rewrite(archive), canonical);
	}

	// Different order, and small entries only
	FileList reversed(files.rbegin(), files.rend());
	auto archive = C4ZipArchive::OpenFromMemory(MakeForeignZip(reversed, {}));
	ASSERT_NE(archive, nullptr);
	EXPECT_FALSE(archive->CanCopyDeflated());
	EXPECT_EQ(Rewrite(archive), canonical);
	FileList small;
	for (int i = 100; i < 700; ++i) small.emplace_back("S" + std::to_string(i) + ".txt", MakeText(1500, i));
	ForeignZipOptions best;
	best.level = 9;
	archive = C4ZipArchive::OpenFromMemory(MakeForeignZip(small, best));
	ASSERT_NE(archive, nullptr);
	EXPECT_FALSE(archive->CanCopyDeflated());
	EXPECT_EQ(Rewrite(archive), WriteCanonical(small));
}

TEST(C4ZipArchiveTest, CorruptUnchangedEntryFailsSaveAndKeepsArchive)
{
	TempDirGuard tmp("corrupt_unchanged");
	const FileList files = {{"Big.txt", MakeText(700000, 1)}, {"Probe.txt", MakeText(60000, 2)}, {"Probe2.txt", MakeText(60000, 3)}};
	const std::vector<uint8_t> good = WriteCanonical(files);
	auto archive = C4ZipArchive::OpenFromMemory(good);
	ASSERT_NE(archive, nullptr);
	ASSERT_EQ(archive->Entries()[0].path, "Big.txt");
	const size_t payload = 30 + std::strlen("Big.txt");

	// Damage a payload byte, or give a wrong CRC in both headers so that only unpacking can tell
	std::vector<uint8_t> bad_data = good, bad_crc = good;
	bad_data[payload + archive->Entries()[0].compressed_size / 2] ^= 0x10;
	const std::vector<uint8_t> crc(good.begin() + 14, good.begin() + 18);
	const auto cd_crc = std::find_end(bad_crc.begin(), bad_crc.end(), crc.begin(), crc.end());
	ASSERT_GT(cd_crc - bad_crc.begin(), 100);
	*cd_crc ^= 1;
	bad_crc[14] ^= 1;

	for (const std::vector<uint8_t> &bad : {bad_data, bad_crc})
	{
		const fs::path dir = tmp.path() / "Dir";
		fs::remove_all(dir);
		const fs::path path = dir / "Pack.ocd";
		WriteTextFile(path, std::string(bad.begin(), bad.end()));
		{
			auto damaged = C4ZipArchive::Open(path.string().c_str());
			ASSERT_NE(damaged, nullptr);
			// The sample does not cover the damaged entry: it would be copied
			ASSERT_TRUE(damaged->CanCopyDeflated());
		}
		{
			C4Group grp;
			ASSERT_TRUE(grp.Open(path.string().c_str()));
			ASSERT_TRUE(grp.Add("New.txt", std::string_view("new")));
			EXPECT_FALSE(grp.Close());
		}
		EXPECT_EQ(ReadBinaryFile(path), bad);
		EXPECT_EQ(std::distance(fs::directory_iterator(dir), fs::directory_iterator()), 1);

		// Replacing the damaged entry repairs the archive
		{
			C4Group grp;
			ASSERT_TRUE(grp.Open(path.string().c_str()));
			ASSERT_TRUE(grp.Add("Big.txt", files[0].second));
			EXPECT_TRUE(grp.Close()) << grp.GetError();
		}
		EXPECT_EQ(ReadBinaryFile(path), good);
	}
}

TEST(C4ZipArchiveTest, EditedGroupEqualsFreshlyPackedDirectory)
{
	TempDirGuard tmp("edit_equals_pack");
	C4Group_SetTempPath(tmp.str().c_str());
	const fs::path src = tmp.path() / "Pack.ocf";
	WriteTextFile(src / "Big.txt", MakeText(700000, 1));
	WriteTextFile(src / "Old.txt", MakeText(30000, 2));
	WriteTextFile(src / "Gone.txt", MakeText(30000, 3));
	for (const char *sub : {"A.ocs", "B.ocs"})
	{
		WriteTextFile(src / sub / "Script.c", MakeText(400000, 4));
		WriteTextFile(src / sub / "Inner.ocd" / "Script.c", MakeText(350000, 5));
		WriteTextFile(src / sub / "Inner.ocd" / "DefCore.txt", MakeText(200, 6));
	}
	const std::string packed = tmp.sub("Packed.ocf");
	ASSERT_TRUE(C4Group_PackDirectoryToZip(src.string().c_str(), packed.c_str()));

	// Two saves in a row: the second one starts from copied entries
	const std::string second = MakeText(2000, 8);
	for (const std::string &def_core : {std::string("first"), second})
	{
		C4Group grp;
		ASSERT_TRUE(grp.Open(packed.c_str()));
		if (def_core != second)
		{
			ASSERT_TRUE(grp.Rename("Old.txt", "New.txt"));
			ASSERT_TRUE(grp.DeleteEntry("Gone.txt"));
		}
		C4Group sub, inner;
		ASSERT_TRUE(sub.OpenAsChild(&grp, "A.ocs"));
		ASSERT_TRUE(inner.OpenAsChild(&sub, "Inner.ocd"));
		ASSERT_TRUE(inner.Add("DefCore.txt", def_core));
		ASSERT_TRUE(inner.Close());
		ASSERT_TRUE(sub.Close());
		ASSERT_TRUE(grp.Close()) << grp.GetError();
	}

	fs::rename(src / "Old.txt", src / "New.txt");
	fs::remove(src / "Gone.txt");
	WriteTextFile(src / "A.ocs" / "Inner.ocd" / "DefCore.txt", second);
	const std::string fresh = tmp.sub("Fresh.ocf");
	ASSERT_TRUE(C4Group_PackDirectoryToZip(src.string().c_str(), fresh.c_str()));
	EXPECT_EQ(ReadBinaryFile(packed), ReadBinaryFile(fresh));
}
