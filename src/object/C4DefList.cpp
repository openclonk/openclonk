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
#include "game/C4Game.h"
#include "c4group/C4Language.h"
#include "object/C4DefList.h"

#include "c4group/C4Components.h"
#include "control/C4Record.h"
#include "game/C4GameScript.h"
#include "game/C4GameVersion.h"
#include "lib/StdMeshLoader.h"
#include "object/C4Def.h"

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

bool C4DefList::Add(C4Def *pDef, bool fOverload)
{
	if (!pDef) return false;

	// Check old def to overload
	C4Def *pLastDef = ID2Def(pDef->id);
	if (pLastDef && !fOverload) return false;

	// Log overloaded def
	if (C4Config::HasActive() && C4Config::Active().Graphics.VerboseObjectLoading>=1)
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
	const bool indexed = !table.empty();
	if (pLastDef) Remove(pLastDef);

	// Add new def
	pDef->Next=FirstDef;
	FirstDef=pDef;
	if (indexed) table[pDef->id] = pDef;

	return true;
}

void C4DefList::Remove(C4Def *def)
{
	for (auto **link = &FirstDef; *link; link = &(*link)->Next)
		if (*link == def)
		{
			*link = def->Next;
			// A failed reload may already have changed the definition's ID.
			if (!table.empty()) BuildTable();
			delete def;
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
	// clear quick access table
	table.clear();
	// clear localized group names table
	localized_group_folder_names.clear();
	// clear loaded skeletons
	SkeletonLoader->Clear();
}

C4Def* C4DefList::ID2Def(C4ID id)
{
	if (id==C4ID::None) return nullptr;
	if (table.empty())
	{
		// table not yet built: search list
		C4Def *cdef;
		for (cdef=FirstDef; cdef; cdef=cdef->Next)
			if (cdef->id==id) return cdef;
	}
	else
	{
		Table::const_iterator it = table.find(id);
		if (it != table.end())
			return it->second;
	}
	// none found
	return nullptr;
}

C4Def * C4DefList::GetByName(const std::string & name)
{
	return ID2Def(C4ID(name));
}

int32_t C4DefList::GetDefCount()
{
	C4Def *cdef; int32_t ccount=0;
	for (cdef=FirstDef; cdef; cdef=cdef->Next)
		ccount++;
	return ccount;
}

C4Def* C4DefList::GetDef(int32_t iIndex)
{
	C4Def *pDef; int32_t iCurrentIndex;
	if (iIndex<0) return nullptr;
	for (pDef=FirstDef,iCurrentIndex=-1; pDef; pDef=pDef->Next)
	{
		iCurrentIndex++;
		if (iCurrentIndex==iIndex) return pDef;
	}
	return nullptr;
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

int32_t C4DefList::CheckEngineVersion(int32_t ver1, int32_t ver2)
{
	int32_t removed = 0;
	for (auto *def = FirstDef; def; )
	{
		auto *next = def->Next;
		if (CompareVersion(def->rC4XVer[0], def->rC4XVer[1], ver1, ver2) > 0)
		{
			Remove(def);
			++removed;
		}
		def = next;
	}
	return removed;
}

int32_t C4DefList::CheckRequireDef()
{
	int32_t removed = 0, before;
	do
	{
		before = removed;
		for (auto *def = FirstDef; def; )
		{
			auto *next = def->Next;
			for (int32_t i = 0; i < def->RequireDef.GetNumberOfIDs(); ++i)
				if (!ID2Def(def->RequireDef.GetID(i)))
				{
					Remove(def);
					++removed;
					break;
				}
			def = next;
		}
	} while (removed != before);
	return removed;
}

void C4DefList::Draw(C4ID id, C4Facet &cgo, bool fSelected, int32_t iColor)
{
	C4Def *cdef = ID2Def(id);
	if (cdef) cdef->Draw(cgo,fSelected,iColor);
}

void C4DefList::Default()
{
	FirstDef=nullptr;
	table.clear();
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
	int32_t n = GetDefCount();
	if (!n) return;
	std::vector<C4Def *> def_vec;
	def_vec.reserve(n);
	for (C4Def *def = FirstDef; def; def = def->Next)
		def_vec.push_back(def);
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
}

void C4DefList::CallEveryDefinition()
{
	for (C4Def *def = FirstDef; def; def = def->Next)
	{
		if (C4Config::HasActive() && C4Config::Active().General.DebugRec)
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
	for (C4Def *def = FirstDef; def; def = def->Next)
		table.insert(std::make_pair(def->id, def));
}

void C4DefList::AppendAndIncludeSkeletons()
{
	SkeletonLoader->ResolveIncompleteSkeletons();
}

StdMeshSkeletonLoader& C4DefList::GetSkeletonLoader()
{
	return *SkeletonLoader;
}

void C4DefList::SetLocalizedGroupFolderName(const std::string &path, std::string name)
{
	localized_group_folder_names[path] = std::move(name);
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
