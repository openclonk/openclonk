/*
 * OpenClonk, http://www.openclonk.org
 *
 * Copyright (c) 1998-2000, Matthes Bender
 * Copyright (c) 2001-2009, RedWolf Design GmbH, http://www.clonk.de/
 * Copyright (c) 2009-2016, The OpenClonk Team and contributors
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
#include "C4Version.h"
#include "C4ForbidLibraryCompilation.h"
#include "game/C4DefLoader.h"

#include "c4group/C4Components.h"
#include "c4group/C4Language.h"
#include "config/C4Reloc.h"
#include "control/C4GameParameters.h"
#include "lib/StdMeshLoader.h"
#include "object/C4Def.h"
#include "object/C4DefList.h"

#include <algorithm>
#include <vector>

bool C4DefLoader::LoadScenario(C4GameResList &resources, C4Group &scenario)
{
	int32_t def_count = 0;
	Log(LoadResStr("IDS_PRC_INITDEFS"));
	// Weight progress across definition packs by their top-level .ocd entry count
	// (e.g. Objects.ocd gets ~44% instead of the same slice as a 1-def overload).
	struct WeightedDefRes
	{
		C4GameRes *res;
		int weight;
	};
	std::vector<WeightedDefRes> def_packs;
	int total_weight = 0;
	for (C4GameRes *def = resources.iterRes(nullptr, NRT_Definitions); def; def = resources.iterRes(def, NRT_Definitions))
	{
		int w = 1;
		C4Group probe;
		if (services.reloc.Open(probe, def->getFile()))
		{
			w = std::max<int>(1, static_cast<int>(probe.EntryCount(C4CFN_DefFiles)));
		}
		def_packs.push_back({def, w});
		total_weight += w;
	}
	int scen_weight = std::max<int>(1, static_cast<int>(scenario.EntryCount(C4CFN_DefFiles)));
	total_weight += scen_weight;

	constexpr float kDefsStart = 12.0f;
	constexpr float kDefsSpan = 46.0f; // 12% -> 58%
	int acc_weight = 0;
	// Load specified defs
	for (const auto &pack : def_packs)
	{
		float min_progress = kDefsStart + (kDefsSpan * static_cast<float>(acc_weight)) / static_cast<float>(total_weight);
		acc_weight += pack.weight;
		float max_progress = kDefsStart + (kDefsSpan * static_cast<float>(acc_weight)) / static_cast<float>(total_weight);
		const auto loaded = LoadPack(pack.res->getFile(), true, min_progress, max_progress);
		if (!loaded) return false;
		def_count += *loaded;
	}

	// Load for scenario file - ignore sys group here, because it has been loaded already
	float scen_min = kDefsStart + (kDefsSpan * static_cast<float>(acc_weight)) / static_cast<float>(total_weight);
	def_count += LoadGroup(scenario, true, true, scen_min, kDefsStart + kDefsSpan, false);

	if (!def_count)
	{
		LogFatal(LoadResStr("IDS_PRC_NODEFS"));
		return false;
	}

	const auto incompatible = definitions.CheckEngineVersion(C4XVER1, C4XVER2);
	if (incompatible > 0)
	{
		LogF(LoadResStr("IDS_PRC_DEFSINVC4X"), incompatible);
	}

	// Check for unmet requirements
	definitions.CheckRequireDef();

	// build quick access table
	definitions.BuildTable();

	// handle skeleton appends and includes
	definitions.AppendAndIncludeSkeletons();

	// Done
	return true;
}

std::optional<int32_t> C4DefLoader::LoadPack(const char *filename, bool overload, float from, float to)
{
	C4Group group;
	if (!services.reloc.Open(group, filename))
	{
		LogFatal(FormatString(LoadResStr("IDS_PRC_DEFNOTFOUND"), filename).c_str());
		return std::nullopt;
	}
	const auto count = LoadGroup(group, overload, true, from, to);
	group.Close();
	if (to > from) services.progress(to);
	return count;
}

bool C4DefLoader::LoadDropped(const char *filename)
{
	return LoadPack(filename, false, 0, 0).value_or(0) != 0;
}

int32_t C4DefLoader::LoadGroup(C4Group &hGroup, bool fOverload, bool fSearchMessage,
                                float fMinProgress, float fMaxProgress, bool fLoadSysGroups)
{
	int32_t iResult=0;
	bool loaded_primary = false;
	std::string szEntryname;
	C4Group hChild;
	bool fThisSearchMessage=false;
	bool can_be_primary_def = SEqualNoCase(GetExtension(hGroup.GetName()), "ocd");

	// This search message
	if (fSearchMessage)
		if (can_be_primary_def
		    || SEqualNoCase(GetExtension(hGroup.GetName()),"ocs")
		    || SEqualNoCase(GetExtension(hGroup.GetName()),"ocf"))
		{
			fThisSearchMessage=true;
			fSearchMessage=false;
		}

	if (fThisSearchMessage) { LogF("%s...",GetFilename(hGroup.GetName())); }

	// Load primary definition
	if (can_be_primary_def)
	{
		auto def = std::make_unique<C4Def>(services.context.scripts);
		if (def->Load(hGroup, definitions.GetSkeletonLoader(), C4D_Load_RX, services.context) && definitions.Add(def.get(), fOverload))
		{
			// the definition list owns it now
			def.release();
			loaded_primary = true;
			iResult++;
		}
	}

	// Remember localized name for pure definition groups
	if (!loaded_primary)
	{
		C4ComponentHost title_file;
		services.context.languages.LoadComponentHost(&title_file, hGroup, C4CFN_Title, services.context.language.c_str());
		if (std::optional<std::string> title = title_file.GetLanguageString(services.context.language.c_str()))
		{
			std::string group_path = hGroup.GetFullName();
			ReplaceChar(group_path, AltDirectorySeparator, DirectorySeparator);
			definitions.SetLocalizedGroupFolderName(group_path, std::move(*title));
		}
	}

	// Load sub definitions (collect names from already-loaded C4Group entry list so progress distributes evenly)
	std::vector<std::string> sub_entries;
	hGroup.ResetSearch();
	while (hGroup.FindNextEntry(C4CFN_DefFiles, &szEntryname))
		sub_entries.push_back(szEntryname);
	const size_t sub_count = sub_entries.size();
	for (size_t i = 0; i < sub_count; ++i)
	{
		if (hChild.OpenAsChild(&hGroup, sub_entries[i].c_str()))
		{
			float fSubMinProgress = fMinProgress + ((fMaxProgress - fMinProgress) * static_cast<float>(i)) / static_cast<float>(sub_count);
			float fSubMaxProgress = fMinProgress + ((fMaxProgress - fMinProgress) * static_cast<float>(i + 1)) / static_cast<float>(sub_count);
			iResult += LoadGroup(hChild, fOverload, fSearchMessage, fSubMinProgress, fSubMaxProgress);
			hChild.Close();
		}
	}

	// Load additional system scripts: Def groups (primary def), as well as real definitions
	if (fLoadSysGroups) services.load_system(hGroup);

	if (fThisSearchMessage) { LogF(LoadResStr("IDS_PRC_DEFSLOADED"),iResult); }

	// progress
	if (fMaxProgress > fMinProgress) services.progress(fMaxProgress);

	return iResult;
}

bool C4DefLoader::Reload(C4Def &def)
{
	// backup graphics names and pointers
	// GfxBackup-dtor will ensure that upon loading-failure all graphics are reset to default
	C4DefGraphicsPtrBackup GfxBackup(services.context.materials, definitions.GetSkeletonLoader());
	GfxBackup.Add(&def.Graphics);
	// Clear def
	def.Clear(); // Assume filename is being kept
	// Reload def
	C4Group hGroup;
	if (!hGroup.Open(def.Filename.c_str())) return false;
	// clear all skeletons in that group, so that deleted skeletons are also deleted in the engine
	definitions.GetSkeletonLoader().RemoveSkeletonsInGroup(hGroup.GetName());
	// load the definition
	if (!def.Load(hGroup, definitions.GetSkeletonLoader(), C4D_Load_RX, services.context, &GfxBackup)) return false;
	hGroup.Close();
	// rebuild quick access table
	definitions.BuildTable();
	// handle skeleton appends and includes
	definitions.AppendAndIncludeSkeletons();
	// restore graphics
	GfxBackup.AssignUpdate();
	// Success
	return true;
}
