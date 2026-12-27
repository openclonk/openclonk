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

#ifndef INC_C4DefList
#define INC_C4DefList

#include "graphics/C4FontLoaderCustomImages.h"
#include "object/C4Id.h"

class C4DefList: public CStdFontCustomImages
{
public:
	C4DefList();
	~C4DefList() override;
public:
	bool LoadFailure;
	typedef std::map<C4ID, C4Def*> Table;
	Table table; // quick access by ID
protected:
	C4Def *FirstDef;
	// Set by BuildTable after loading. Definitions added later get into the table
	// with the next BuildTable, as their scripts are not linked before.
	bool table_complete{false};
	// Definitions by position in the list. Built by the first GetDef or GetDefCount
	// after a change; every change of the list has to clear it.
	std::vector<C4Def *> def_index;
	// Localized names of definition parent groups that do not contain a definition themselves
	// Loaded for editor definition list
	std::map<std::string, std::string> localized_group_folder_names;
public:
	void Default();
	void Clear();
	int32_t Load(C4Group &hGroup,
	             uint32_t dwLoadWhat, const char *szLanguage,
	             C4SoundSystem *pSoundSystem = nullptr,
	             bool fOverload = false,
	             bool fSearchMessage = false, float fMinProgress=0.0f, float fMaxProgress=0.0f, bool fLoadSysGroups = true);
	int32_t Load(const char *szFilename,
	             uint32_t dwLoadWhat, const char *szLanguage,
	             C4SoundSystem *pSoundSystem = nullptr,
	             bool fOverload = false, float fMinProgress=0.0f, float fMaxProgress=0.0f);
	C4Def *ID2Def(C4ID id);
	C4Def *GetDef(int32_t Index);
	std::vector<C4Def*> GetAllDefs(C4String *filter_property=nullptr) const;
	C4Def *GetByPath(const char *szPath);
	C4Def *GetByName(const std::string &);
	int32_t GetDefCount();
	int32_t GetIndex(C4ID id);
	int32_t RemoveTemporary();
	int32_t CheckEngineVersion(int32_t ver1, int32_t ver2);
	int32_t CheckRequireDef();
	void Draw(C4ID id, C4Facet &cgo, bool fSelected, int32_t iColor);
	void Remove(C4Def *def);
	bool Remove(C4ID id);
	bool Reload(C4Def *pDef, uint32_t dwLoadWhat, const char *szLanguage, C4SoundSystem *pSoundSystem = nullptr);
	bool Add(C4Def *ndef, bool fOverload);
	void BuildTable();
	void ResetIncludeDependencies(); // resets all pointers into foreign definitions caused by include chains
	void CallEveryDefinition();
	void SortByPriority();
	void Synchronize();
	void AppendAndIncludeSkeletons();
	StdMeshSkeletonLoader& GetSkeletonLoader();
	const char *GetLocalizedGroupFolderName(const char *folder_path) const;

	// callback from font renderer: get ID image
	bool DrawFontImage(const char* szImageTag, C4Facet& rTarget, C4DrawTransform* pTransform) override;
	float GetFontImageAspect(const char* szImageTag) override;
private:
	std::unique_ptr<StdMeshSkeletonLoader> SkeletonLoader;

	const std::vector<C4Def *> &GetDefIndex();
};

C4Def *C4Id2Def(C4ID id);

#endif

