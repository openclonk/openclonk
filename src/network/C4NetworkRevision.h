// The 8.1 client compares this field literally before joining a game.
// Keep the build revision for diagnostics and send the simulation baseline
// only on the compatible maintenance line. Remove this mapping if it diverges.
#pragma once

#include "C4Version.h"
#include "lib/Standard.h"

constexpr const char *C4NetworkRevision(const char *buildRevision)
{
	if (C4RELEASE1 == 8 && C4RELEASE2 == 2 && C4XVER1 == 8 && C4XVER2 == 1)
		return "5c6fadfb266d"; // v8.1
	return buildRevision;
}

inline bool C4CompatibleRevision(const char *peer, const char *buildRevision)
{
	return SEqualNoCase(peer, C4NetworkRevision(buildRevision)) || SEqualNoCase(peer, buildRevision);
}
