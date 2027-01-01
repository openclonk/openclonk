/*
 * OpenClonk, http://www.openclonk.org
 *
 * Copyright (c) 2011-2016, The OpenClonk Team and contributors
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
#include "game/C4Game.h"
#include "config/C4Config.h"
#include "config/C4Reloc.h"

#include "game/C4Application.h"

void C4Reloc::Init()
{
	Paths.clear();

	// The system folder (i.e. installation path) has higher priority than the user path
	// Although this is counter-intuitive (the user may want to overload system files in the user path),
	// people had trouble when they downloaded e.g. an Objects.ocd file in a network lobby and that copy permanently
	// ruined their OpenClonk installation with no obvious way to fix it.
	// Not even reinstalling would fix the problem because reinstallation does not overwrite user data.
	// We currently don't have any valid case where overloading system files would make sense so just give higher priority to the system path for now.
	// Allow dev/test runners (e.g. oc_ctl.py / oc_run.py on macOS) to override the
	// system data path with an unpacked planet/ checkout so hot-reload reads live edits.
	if (const char *env_data = std::getenv("OC_SYSTEM_DATA_PATH"); env_data && *env_data)
	{
		if (IsGlobalPath(env_data) && DirectoryExists(env_data))
			AddPath(env_data);
		else
			LogF("WARNING: Ignoring invalid OC_SYSTEM_DATA_PATH '%s' (must be an existing absolute directory)", env_data);
	}
#ifndef __APPLE__
	// Add planet subfolder with highest priority because it's used when starting directly from the repository with binaries in the root folder
	if (Paths.empty())
	{
		std::string planet(C4Config::Active().General.ExePath);
		AppendBackslash(planet);
		planet += "planet";
		if (DirectoryExists(planet.c_str()))
		{
			// Only add planet if it's a valid contents folder.
			// Because users may create a folder "planet" in their source repos.
			std::string planet_system_check(planet);
			AppendBackslash(planet_system_check);
			planet_system_check += C4CFN_System;
			if (ItemExists(planet_system_check.c_str()))
			{
				AddPath(planet.c_str());
			}
		}
	}
#endif
	// Add main system path (unless it's using planet/ anyway, in which we would just slow down scenario enumeration by looking throug hthe whole source folder)
	if (!Paths.size())
	{
		AddPath(C4Config::Active().General.SystemDataPath.c_str());
	}
	// Add mods directory before the user path.
	AddPath(C4Config::Active().General.ModsDataPath.c_str(), PATH_IncludingSubdirectories);
	// Add user path for additional data (player files, user scenarios, etc.)
	AddPath(C4Config::Active().General.UserDataPath.c_str(), PATH_PreferredInstallationLocation);
}

bool C4Reloc::AddPath(const char* path, PathType pathType)
{
	if (!IsGlobalPath(path))
	{
		return false;
	}

	// FIXME: This never finds a duplicate. Comparing a PathInfo with a
	// const char * converts the PathInfo to const char * (its conversion
	// operator), so this compares pointers, not path text. Fixing it changes
	// which paths end up in the search list, e.g. when the user path and the
	// installation path are the same.
	if (std::find(Paths.begin(), Paths.end(), path) != Paths.end())
	{
		return false;
	}

	Paths.emplace_back(path, pathType);
	return true;
}


C4Reloc::const_iterator& C4Reloc::const_iterator::operator++()
{
	if (subdirIters.empty())
	{
		if ((*pathListIter).pathType == C4Reloc::PathType::PATH_IncludingSubdirectories)
		{
			DirectoryIterator subdir((*pathListIter).strBuf.c_str());
			if (*subdir)
				subdirIters.emplace(subdir);
			else
				++pathListIter;
		}
		else
		{
			++pathListIter;
		}
	}
	else // Currently in a subdir?
	{
		DirectoryIterator &currentSubdir = subdirIters.top();

		if ((!*currentSubdir) || !*(++currentSubdir))
		{
			subdirIters.pop();
			if (subdirIters.empty())
				++pathListIter;
		}
		else
		{
			// Go deeper?
			if (DirectoryExists(*currentSubdir))
			{
				DirectoryIterator subdir(*currentSubdir);
				if (*subdir) // Make sure there is at least one file/subdir.
					subdirIters.emplace(subdir);
			}
		}
	}
	return *this;
}
const C4Reloc::PathInfo & C4Reloc::const_iterator::operator*() const
{
	if (!subdirIters.empty())
	{
		const DirectoryIterator &currentSubdir = subdirIters.top();
		temporaryPathInfo = std::make_unique<C4Reloc::PathInfo>(*currentSubdir, PathType::PATH_Regular);
		return *temporaryPathInfo;
	}
	return *pathListIter;
}

bool operator==(const C4Reloc::const_iterator& a, const C4Reloc::const_iterator& b)
{
	if (!a.subdirIters.empty()) return false;
	if (!b.subdirIters.empty()) return false;
	return a.pathListIter == b.pathListIter;
}

bool operator!=(const C4Reloc::const_iterator& a, const C4Reloc::const_iterator& b)
{
	return !(a == b);
}

C4Reloc::iterator C4Reloc::begin() const
{
	C4Reloc::iterator iter;
	iter.pathListIter = Paths.begin();
	return iter;
}

C4Reloc::iterator C4Reloc::end() const
{
	C4Reloc::iterator iter;
	iter.pathListIter = Paths.end();
	return iter;
}

bool C4Reloc::Open(C4Group& group, const char* filename) const
{
	if (IsGlobalPath(filename))
	{
		return group.Open(filename);
	}

	for (const auto & iter : *this)
	{
		if (group.Open((iter.strBuf + DirSep + filename).c_str()))
		{
			return true;
		}
	}

	return false;
}

// Saves contain the scenario itself, but may still need definitions and other
// resources from its parent folder. Resolve that folder before registering it.
std::string C4Reloc::ResolveScenarioOrigin(const std::string &filename) const
{
	// On save, keep the complete path within a data root (including --data).
	// A scenario launched from outside may still have a link under user data.
	std::string origin = filename;
	if (IsGlobalPath(filename.c_str()))
	{
		for (const auto &path : Paths)
		{
			std::string root = path.strBuf;
			AppendBackslash(root);
			const char *relative = GetRelativePathS(filename.c_str(), root.c_str());
			if (relative != filename.c_str()) return relative;
		}
		C4Config::Active().ForceRelativePath(&origin);
	}

	auto parent = origin;
	if (!TruncatePath(&parent) || !SEqualNoCase(GetExtension(parent.c_str()), "ocf")) return origin;

	// Try the longest path first. Use group lookup so packed folders work too.
	for (size_t start = 0; start < parent.size(); )
	{
		C4Group group;
		if (Open(group, parent.c_str() + start)) return origin.substr(start);
		const auto separator = parent.find(DirectorySeparator, start);
		if (separator == std::string::npos) break;
		start = parent.find_first_not_of(DirectorySeparator, separator);
	}

	// Older saves omitted plain directories above the first .ocf. Only restore
	// a missing prefix if a single user subdirectory has the original scenario.
	if (GetC4Filename(origin.c_str()) != origin.c_str()) return origin;
	std::string match;
	const auto &user = C4Config::Active().General.UserDataPath;
	for (DirectoryIterator dir(user.c_str()); *dir; ++dir)
	{
		if (*GetExtension(*dir) || !DirectoryExists(*dir)) continue;
		C4Group scenario;
		if (!scenario.Open((std::string(*dir) + DirSep + origin).c_str())) continue;
		if (!match.empty()) return origin;
		match = std::string(GetFilename(*dir)) + DirSep + origin;
	}
	return match.empty() ? origin : match;
}

std::optional<std::string> C4Reloc::LocateItem(const char* filename) const
{
	if (IsGlobalPath(filename))
	{
		return std::string(filename);
	}

	for(const auto & iter : *this)
	{
		std::string str = iter.strBuf + DirSep + filename;
		if (ItemExists(str.c_str()))
		{
			return str;
		}
	}

	return std::nullopt;
}

