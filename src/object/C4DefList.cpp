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

/* Object definition */

#include "C4Include.h"
#include "config/C4Config.h"
#include "game/C4Application.h"
#include "game/C4Game.h"
#include "config/C4Reloc.h"
#include "c4group/C4Language.h"
#include "object/C4DefList.h"

#include "c4group/C4Components.h"
#include "control/C4Record.h"
#include "game/C4GameScript.h"
#include "game/C4GameVersion.h"
#include "lib/StdMeshLoader.h"
#include "object/C4Def.h"
#include "platform/C4FileMonitor.h"

namespace
{
	class C4SkeletonManager : public StdMeshSkeletonLoader
	{
		C4DefList &defs;
	public:
		explicit C4SkeletonManager(C4DefList &defs) : defs(defs) {}
	private:
		StdMeshSkeleton* GetSkeletonByDefinition(const char* definition) const override
		{
			// find the definition
			C4Def* def = defs.ID2Def(C4ID(definition));
			if (!def)
			{
				DebugLogF("WARNING: Looking up skeleton from definition '%s' failed, because there is no such definition with that ID", definition);
				return nullptr;
			}

			// append animations, if the definition has a mesh
			if (!def->Graphics.IsMesh())
			{
				DebugLogF("WARNING: Looking up skeleton from definition '%s' failed, because the definition has no mesh", definition);
				return nullptr;
			}
			else
			{
				StdMesh* mesh = def->Graphics.Mesh.get();

				return &(mesh->GetSkeleton());
			}
		}
	};
}

C4DefList::C4DefList() : SkeletonLoader(std::make_unique<C4SkeletonManager>(*this))
{
	Default();
}

C4DefList::~C4DefList()
{
	Clear();
}

int32_t C4DefList::Load(C4Group &hGroup, uint32_t dwLoadWhat,
                        const char *szLanguage,
                        C4SoundSystem *pSoundSystem,
                        bool fOverload,
                        bool fSearchMessage, float fMinProgress, float fMaxProgress, bool fLoadSysGroups)
{
	int32_t iResult=0;
	C4Def *nDef = nullptr;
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
		auto def = std::make_unique<C4Def>();
		if (def->Load(hGroup, *SkeletonLoader, dwLoadWhat, szLanguage, pSoundSystem) && Add(def.get(), fOverload))
		{
			// the definition list owns it now
			nDef = def.release();
			iResult++;
		}
	}

	// Remember localized name for pure definition groups
	if (!nDef)
	{
		C4ComponentHost title_file;
		C4Application::Instance().Languages.LoadComponentHost(&title_file, hGroup, C4CFN_Title, C4Config::Active().General.LanguageEx.c_str());
		if (std::optional<std::string> title = title_file.GetLanguageString(C4Config::Active().General.LanguageEx.c_str()))
		{
			std::string group_path = hGroup.GetFullName();
			ReplaceChar(group_path, AltDirectorySeparator, DirectorySeparator);
			localized_group_folder_names[group_path] = std::move(*title);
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
			iResult += Load(hChild, dwLoadWhat, szLanguage, pSoundSystem, fOverload, fSearchMessage, fSubMinProgress, fSubMaxProgress);
			hChild.Close();
		}
	}

	// Load additional system scripts: Def groups (primary def), as well as real definitions
	if (fLoadSysGroups) C4Game::Active().LoadAdditionalSystemGroup(hGroup);

	if (fThisSearchMessage) { LogF(LoadResStr("IDS_PRC_DEFSLOADED"),iResult); }

	// progress
	if (fMaxProgress > fMinProgress) C4Game::Active().SetInitProgress(fMaxProgress);

	return iResult;
}

int32_t C4DefList::Load(const char *szFilename,
                        uint32_t dwLoadWhat, const char *szLanguage,
                        C4SoundSystem *pSoundSystem,
                        bool fOverload, float fMinProgress, float fMaxProgress)
{
	// Load from specified file
	C4Group hGroup;
	if (!C4Application::Instance().Reloc.Open(hGroup, szFilename))
	{
		// Specified file not found (failure)
		LogFatal(FormatString(LoadResStr("IDS_PRC_DEFNOTFOUND"), szFilename).c_str());
		LoadFailure=true;
		return 0; // 0 definitions loaded
	}
	int32_t nDefs = Load(hGroup,dwLoadWhat,szLanguage,pSoundSystem,fOverload,true,fMinProgress,fMaxProgress);
	hGroup.Close();

	// progress
	if (fMaxProgress > fMinProgress) C4Game::Active().SetInitProgress(fMaxProgress);

	return nDefs;
}

bool C4DefList::Add(C4Def *pDef, bool fOverload)
{
	if (!pDef) return false;

	// Check old def to overload
	C4Def *pLastDef = ID2Def(pDef->id);
	if (pLastDef && !fOverload) return false;

	// Log overloaded def
	if (C4Config::Active().Graphics.VerboseObjectLoading>=1)
		if (pLastDef)
		{
			LogF(LoadResStr("IDS_PRC_DEFOVERLOAD"),pDef->GetName(),pLastDef->id.ToString());
			if (C4Config::Active().Graphics.VerboseObjectLoading >= 2)
			{
				LogF("      Old def at %s",pLastDef->Filename.c_str());
				LogF("     Overload by %s",pDef->Filename.c_str());
			}
		}

	// Remove old def
	Remove(pDef->id);

	// Add new def
	pDef->Next=FirstDef;
	FirstDef=pDef;
	if (!table_complete) table[pDef->id] = pDef;
	def_index.clear();

	return true;
}

bool C4DefList::Remove(C4ID id)
{
	// Not ID2Def: this must also find a definition without an ID
	C4Def *def = nullptr;
	Table::const_iterator it = table.find(id);
	if (it != table.end())
		def = it->second;
	else if (table_complete)
		// may have been added after the table was built: search list
		for (def = FirstDef; def && def->id != id; def = def->Next) {}
	if (!def) return false;
	Remove(def);
	return true;
}

void C4DefList::Remove(C4Def *def)
{
	C4Def *cdef,*prev;
	for (cdef=FirstDef,prev=nullptr; cdef; prev=cdef,cdef=cdef->Next)
		if (cdef==def)
		{
			if (prev) prev->Next=cdef->Next;
			else FirstDef=cdef->Next;
			def_index.clear();
			// A failed reload may have changed the ID
			Table::iterator it = table.find(def->id);
			if (it == table.end() || it->second != def)
				it = std::find_if(table.begin(), table.end(), [def](const Table::value_type &entry) { return entry.second == def; });
			if (it != table.end()) table.erase(it);
			delete cdef;
			return;
		}
}

void C4DefList::Clear()
{
	C4Def *cdef,*next;
	for (cdef=FirstDef; cdef; cdef=next)
	{
		next=cdef->Next;
		delete cdef;
	}
	FirstDef=nullptr;
	// clear quick access tables
	table.clear();
	table_complete = false;
	def_index.clear();
	// clear localized group names table
	localized_group_folder_names.clear();
	// clear loaded skeletons
	SkeletonLoader->Clear();
}

C4Def* C4DefList::ID2Def(C4ID id)
{
	if (id==C4ID::None) return nullptr;
	Table::const_iterator it = table.find(id);
	return it != table.end() ? it->second : nullptr;
}

C4Def * C4DefList::GetByName(const std::string & name)
{
	return ID2Def(C4ID(name));
}

int32_t C4DefList::GetIndex(C4ID id)
{
	C4Def *cdef;
	int32_t cindex;
	for (cdef=FirstDef,cindex=0; cdef; cdef=cdef->Next,cindex++)
		if (cdef->id==id) return cindex;
	return -1;
}

const std::vector<C4Def *> &C4DefList::GetDefIndex()
{
	if (def_index.empty())
		for (C4Def *def = FirstDef; def; def = def->Next)
			def_index.push_back(def);
	return def_index;
}

int32_t C4DefList::GetDefCount()
{
	return GetDefIndex().size();
}

C4Def* C4DefList::GetDef(int32_t iIndex)
{
	const std::vector<C4Def *> &defs = GetDefIndex();
	if (iIndex < 0 || static_cast<size_t>(iIndex) >= defs.size()) return nullptr;
	return defs[iIndex];
}

std::vector<C4Def*> C4DefList::GetAllDefs(C4String *filter_property) const
{
	// Collect vector of all definitions
	// Filter for those where property evaluates to true if filter_property!=nullptr
	std::vector<C4Def*> result;
	result.reserve(filter_property ? 32 : table.size());
	C4Value prop_val;
	for (C4Def *def = FirstDef; def; def = def->Next)
	{
		if (filter_property)
		{
			if (!def->GetPropertyByS(filter_property, &prop_val)) continue;
			if (!prop_val) continue;
		}
		result.push_back(def);
	}
	return result;
}

C4Def *C4DefList::GetByPath(const char *szPath)
{
	// search defs
	const char *szDefPath;
	for (C4Def *pDef = FirstDef; pDef; pDef = pDef->Next)
		if ((szDefPath = C4Config::Active().AtRelativePath(pDef->Filename.c_str())))
			if (SEqual2NoCase(szPath, szDefPath))
			{
				// the definition itself?
				if (!szPath[SLen(szDefPath)])
					return pDef;
				// or a component?
				else if (szPath[SLen(szDefPath)] == '\\')
					if (!strchr(szPath + SLen(szDefPath) + 1, '\\'))
						return pDef;
			}
	// not found
	return nullptr;
}

int32_t C4DefList::RemoveTemporary()
{
	C4Def *cdef,*prev,*next;
	int32_t removed=0;
	for (cdef=FirstDef,prev=nullptr; cdef; cdef=next)
	{
		next=cdef->Next;
		if (cdef->Temporary)
		{
			if (prev) prev->Next=next;
			else FirstDef=next;
			delete cdef;
			removed++;
		}
		else
			prev=cdef;
	}
	// rebuild quick access table
	BuildTable();
	return removed;
}

int32_t C4DefList::CheckEngineVersion(int32_t ver1, int32_t ver2)
{
	int32_t rcount=0;
	C4Def *cdef,*prev,*next;
	for (cdef=FirstDef,prev=nullptr; cdef; cdef=next)
	{
		next=cdef->Next;
		if (CompareVersion(cdef->rC4XVer[0],cdef->rC4XVer[1],ver1,ver2) > 0)
		{
			if (prev) prev->Next=cdef->Next;
			else FirstDef=cdef->Next;
			delete cdef;
			rcount++;
		}
		else prev=cdef;
	}
	if (rcount) BuildTable();
	return rcount;
}

int32_t C4DefList::CheckRequireDef()
{
	int32_t rcount=0, rcount2;
	C4Def *cdef,*prev,*next;
	do
	{
		rcount2 = rcount;
		for (cdef=FirstDef,prev=nullptr; cdef; cdef=next)
		{
			next=cdef->Next;
			for (int32_t i = 0; i < cdef->RequireDef.GetNumberOfIDs(); i++)
				if (GetIndex(cdef->RequireDef.GetID(i)) < 0)
				{
					(prev ? prev->Next : FirstDef) = cdef->Next;
					delete cdef;
					rcount++;
				}
		}
	}
	while (rcount != rcount2);
	if (rcount) BuildTable();
	return rcount;
}

void C4DefList::Draw(C4ID id, C4Facet &cgo, bool fSelected, int32_t iColor)
{
	C4Def *cdef = ID2Def(id);
	if (cdef) cdef->Draw(cgo,fSelected,iColor);
}

void C4DefList::Default()
{
	FirstDef=nullptr;
	LoadFailure=false;
	table.clear();
	table_complete = false;
	def_index.clear();
}

bool C4DefList::Reload(C4Def *pDef, uint32_t dwLoadWhat, const char *szLanguage, C4SoundSystem *pSoundSystem)
{
	// Safety
	if (!pDef) return false;
	// backup graphics names and pointers
	// GfxBackup-dtor will ensure that upon loading-failure all graphics are reset to default
	C4DefGraphicsPtrBackup GfxBackup;
	GfxBackup.Add(&pDef->Graphics);
	// Clear def
	pDef->Clear(); // Assume filename is being kept
	// Reload def
	C4Group hGroup;
	if (!hGroup.Open(pDef->Filename.c_str())) return false;
	// clear all skeletons in that group, so that deleted skeletons are also deleted in the engine
	SkeletonLoader->RemoveSkeletonsInGroup(hGroup.GetName());
	// load the definition
	if (!pDef->Load(hGroup, *SkeletonLoader, dwLoadWhat, szLanguage, pSoundSystem, &GfxBackup)) return false;
	hGroup.Close();
	// rebuild quick access table
	BuildTable();
	// handle skeleton appends and includes
	AppendAndIncludeSkeletons();
	// restore graphics
	GfxBackup.AssignUpdate();
	// Success
	return true;
}

bool C4DefList::DrawFontImage(const char* szImageTag, C4Facet& cgo, C4DrawTransform* pTransform)
{
	return C4Game::Active().DrawTextSpecImage(cgo, szImageTag, pTransform);
}

float C4DefList::GetFontImageAspect(const char* szImageTag)
{
	return C4Game::Active().GetTextSpecImageAspect(szImageTag);
}

void C4DefList::Synchronize()
{
	for (auto & it : table)
		it.second->Synchronize();
}

void C4DefList::ResetIncludeDependencies()
{
	for (auto & it : table)
		it.second->ResetIncludeDependencies();
}

void C4DefList::SortByPriority()
{
	// Sort all definitions by DefinitionPriority property (descending)
	// Build vector of definitions
	std::vector<C4Def *> def_vec = GetDefIndex();
	if (def_vec.empty()) return;
	// Sort it
	std::stable_sort(def_vec.begin(), def_vec.end(), [](C4Def *a, C4Def *b) {
		return b->GetPropertyInt(P_DefinitionPriority) < a->GetPropertyInt(P_DefinitionPriority);
	});
	// Restore linked list in new definition order
	C4Def *prev_def = nullptr;
	for (C4Def *def : def_vec)
	{
		if (prev_def)
			prev_def->Next = def;
		else
			FirstDef = def;
		prev_def = def;
	}
	if (prev_def) prev_def->Next = nullptr;
	def_index = std::move(def_vec);
}

void C4DefList::CallEveryDefinition()
{
	for (C4Def *def = FirstDef; def; def = def->Next)
	{
		if (C4Config::Active().General.DebugRec)
		{
			// TODO: Might not be synchronous on runtime join since is run by joining
			// client but not by host. Might need to go to Synchronize().
			// 32 bytes, padded with zeros
			std::string id(def->id.ToString());
			id.resize(32, '\0');
			AddDbgRec(RCT_Definition, id.data(), 32);
		}
		C4AulParSet Pars(def);
		def->Call(PSF_Definition, &Pars);
	}
}

void C4DefList::BuildTable()
{
	table.clear();
	def_index.clear();
	for (C4Def *def = FirstDef; def; def = def->Next)
		table.insert(std::make_pair(def->id, def));
	table_complete = !table.empty();
}

void C4DefList::AppendAndIncludeSkeletons()
{
	SkeletonLoader->ResolveIncompleteSkeletons();
}

StdMeshSkeletonLoader& C4DefList::GetSkeletonLoader()
{
	return *SkeletonLoader;
}

const char *C4DefList::GetLocalizedGroupFolderName(const char *folder_path) const
{
	// lookup in map
	auto iter = localized_group_folder_names.find(folder_path);
	if (iter == localized_group_folder_names.end()) return nullptr;
	return iter->second.c_str();
}

C4Def *C4Id2Def(C4ID id)
{
	return C4Game::Active().Definitions.ID2Def(id);
}
