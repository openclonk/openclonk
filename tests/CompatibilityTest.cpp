// The maintenance release must still join 8.1 games and accept their saves.
#include "C4Include.h"
#include "game/C4GameVersion.h"
#include "network/C4NetworkRevision.h"

#include <gtest/gtest.h>

TEST(Compatibility, OpenClonk81)
{
	EXPECT_EQ(801, C4XVER1 * 100 + C4XVER2);
	EXPECT_EQ(0, CompareVersion(8, 1));
	EXPECT_EQ(C4GameVersion(C4ENGINENAME, 8, 1), C4GameVersion());
}

TEST(Compatibility, MultiplayerRevision)
{
	const char *build = "0123456789ab";
	EXPECT_STREQ("5c6fadfb266d", C4NetworkRevision(build));
	EXPECT_TRUE(C4CompatibleRevision("5c6fadfb266d", build));
	EXPECT_TRUE(C4CompatibleRevision(build, build));
	EXPECT_FALSE(C4CompatibleRevision("abcdef012345", build));
	EXPECT_FALSE(C4CompatibleRevision("5c6fadfb266d+", build));
	EXPECT_FALSE(C4CompatibleRevision("", build));
}
