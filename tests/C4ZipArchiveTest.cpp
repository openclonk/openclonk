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
#include "c4group/C4GroupSet.h"
#include "c4group/C4LangStringTable.h"
#include "platform/StdFile.h"

#include <gtest/gtest.h>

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
}

TEST(C4ZipArchiveTest, StringTableFallsBackPerEntry)
{
	TempDirGuard tmp("string_fallback");
	WriteTextFile(tmp.path() / "StringTblFR.txt", "Hello=Bonjour\n");
	WriteTextFile(tmp.path() / "StringTblDE.txt", "Middle=Deutsch\n");
	WriteTextFile(tmp.path() / "StringTblUS.txt", "Hello=Hello\nMissing=English\n");
	C4Group group;
	ASSERT_TRUE(group.Open(tmp.str().c_str()));
	C4GroupSet groups;
	ASSERT_TRUE(groups.RegisterGroup(group, false, 100, C4GSCnt_Component, false));
	C4LangStringTable table;
	C4ComponentHost *host = &table;
	ASSERT_TRUE(host->Load(groups, "StringTbl.txt|StringTbl%s.txt", "FR, DE, US"));
	EXPECT_EQ("Bonjour", table.Translate("Hello"));
	EXPECT_EQ("Deutsch", table.Translate("Middle"));
	EXPECT_EQ("English", table.Translate("Missing"));
	ASSERT_TRUE(host->Load(groups, "StringTbl.txt|StringTbl%s.txt", "FR"));
	EXPECT_EQ("English", table.Translate("Missing"));
	ASSERT_TRUE(host->Load(groups, "StringTbl.txt|StringTbl%s.txt", "US"));
	EXPECT_EQ("Hello", table.Translate("Hello"));
	// "Middle" exists only in the DE file, which is not a fallback here
	EXPECT_FALSE(table.HasTranslation("Middle"));
	EXPECT_THROW(table.Translate("Middle"), C4LangStringTable::NoSuchTranslation);
	WriteTextFile(tmp.path() / "common" / "StringTbl.txt", "Hello=Common\n");
	C4Group common;
	ASSERT_TRUE(common.Open(tmp.sub("common").c_str()));
	ASSERT_TRUE(groups.RegisterGroup(common, false, 200, C4GSCnt_Component, false));
	ASSERT_TRUE(host->Load(groups, "StringTbl.txt|StringTbl%s.txt", "FR,US"));
	EXPECT_EQ("Common", table.Translate("Hello"));
	EXPECT_FALSE(table.HasTranslation("Missing"));
}

TEST(C4ZipArchiveTest, SystemStringTablesRespectLanguageAndPackPriority)
{
	TempDirGuard tmp("system_string_fallback");
	WriteTextFile(tmp.path() / "system" / "LanguageFR.txt", "Hello=Bonjour\n");
	WriteTextFile(tmp.path() / "system" / "LanguageUS.txt", "Hello=Hello\nMissing=English\n");
	WriteTextFile(tmp.path() / "pack" / "LanguageFR.txt", "Hello=Autre\n");
	WriteTextFile(tmp.path() / "pack" / "LanguageDE.txt", "Missing=Deutsch\n");
	C4Group system, pack;
	ASSERT_TRUE(system.Open(tmp.sub("system").c_str()));
	ASSERT_TRUE(pack.Open(tmp.sub("pack").c_str()));
	C4GroupSet groups;
	ASSERT_TRUE(groups.RegisterGroup(system, false, 2, C4GSCnt_Language, false));
	ASSERT_TRUE(groups.RegisterGroup(pack, false, 1, C4GSCnt_Language, false));
	C4LangStringTable table;
	ASSERT_TRUE(table.Load(groups, "Language%s.txt", "FR, DE, US"));
	EXPECT_EQ("Bonjour", table.Translate("Hello"));
	EXPECT_EQ("Deutsch", table.Translate("Missing"));
	ASSERT_TRUE(table.Load(groups, "Language%s.txt", "US"));
	EXPECT_EQ("Hello", table.Translate("Hello"));
	EXPECT_EQ("English", table.Translate("Missing"));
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
