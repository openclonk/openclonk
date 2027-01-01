/*
 * OpenClonk, http://www.openclonk.org
 *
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
#include "lib/StdAdaptors.h"
#include "lib/StdCompiler.h"
#include "script/C4ValueMap.h"

#include "script/C4Value.h"

// *** C4ValueMapData ***

C4ValueMapData::C4ValueMapData() = default;

C4ValueMapData::C4ValueMapData(const C4ValueMapData &DataToCopy)
{
	SetNameList(DataToCopy.pNames);
	if (pNames) for (int32_t i = 0; i < pNames->iSize; i++)
			pData[i].Set(DataToCopy.pData[i]);
}

C4ValueMapData &C4ValueMapData::operator = (const C4ValueMapData &DataToCopy)
{
	SetNameList(DataToCopy.pNames);
	if (pNames) for (int32_t i = 0; i < pNames->iSize; i++)
			pData[i].Set(DataToCopy.pData[i]);
	return *this;
}

bool C4ValueMapData::operator == (const C4ValueMapData &Data) const
{
	if (pNames != Data.pNames) return false;
	if (pNames)
		for (int i = 0; i < pNames->iSize; i++)
			if (pData[i] != Data.pData[i])
				return false;
	return true;
}

C4ValueMapData::~C4ValueMapData()
{
	Reset();
}

void C4ValueMapData::Reset()
{
	// unreg from name list (if using one)
	if (pNames) UnRegister();
	pNames = nullptr;
	// free data
	pData.clear();
}

void C4ValueMapData::ResetContent()
{
	if (pNames)
		// Realloc list (will destroy all data)
		ReAllocList();
	else
	{
		pData.clear();
	}
}

void C4ValueMapData::SetNameList(C4ValueMapNames *pnNames)
{
	if (pNames == pnNames) return;
	if (pNames)
	{
		// save name array from old name list
		const std::vector<std::string> &OldNames = pNames->pNames;

		// unreg from old name list
		// (manually, because Data::UnRegister() would destroy content)
		C4ValueMapNames *pNames = this->pNames;

		pNames->UnRegister(this);

		// register at new name list
		pnNames->Register(this);

		// call OnNameListChanged to copy data and realloc data array
		OnNameListChanged(OldNames);

		// delete old names list, if it is temporary
		if (bTempNameList)
			delete pNames;
		bTempNameList = false;

		// ok
	}
	else
	{
		// simply register...
		Register(pnNames);
	}
}

void C4ValueMapData::Register(C4ValueMapNames *pnNames)
{
	// UnReg from old?
	if (pNames) UnRegister();

	if (pnNames) pnNames->Register(this);
	pNames = pnNames;

	// alloc data array
	ReAllocList();
}


void C4ValueMapData::UnRegister()
{
	if (!pNames) return;

	// safe pointer
	C4ValueMapNames *pNames = this->pNames;

	// unreg
	pNames->UnRegister(this);

	// delete name list (if it is temporary)
	if (bTempNameList)
		delete pNames;
	bTempNameList = false;

	// delete data array
	pData.clear();
}

C4ValueMapNames *C4ValueMapData::CreateTempNameList()
{
	// create new list
	auto pTempNames = std::make_unique<C4ValueMapNames>();

	// register (this func will unreg if necessary, too)
	Register(pTempNames.get());

	// error?
	if (pNames != pTempNames.get())
	{
		return nullptr;
	}

	// set flag
	bTempNameList = true;

	return pTempNames.release();
}

void C4ValueMapData::ReAllocList()
{
	if (!pNames)
	{
		Reset();
		return;
	}

	// create new one (deletes old array)
	pData = std::vector<C4Value>(pNames->iSize);

	// ok...
}

void C4ValueMapData::OnNameListChanged(const std::vector<std::string> &OldNames)
{
	if (!pNames)
	{
		Reset();
		return;
	}

	// this function does not use ReAllocList because the old values
	// have to be hold.

	// save old data
	std::vector<C4Value> pOldData = std::move(pData);

	// create new data list
	pData = std::vector<C4Value>(pNames->iSize);

	// (try to) copy data
	int32_t i, j;
	int32_t iOldSize = OldNames.size();
	for (i = 0; i < iOldSize; i++)
	{
		if (i < pNames->iSize && pNames->pNames[i] == OldNames[i])
		{
			pData[i] = pOldData[i];
		}
		else for (j = 0; j < pNames->iSize; j++)
		{
			if (pNames->pNames[j] == OldNames[i])
			{
				pData[j] = pOldData[i];
				break;
			}
		}
	}
}

C4Value *C4ValueMapData::GetItem(int32_t iNr)
{
	assert(pNames);
	assert(iNr < pNames->iSize);
	assert(iNr >= 0);
	// the list is nothing without name list...
	if (!pNames) return nullptr;

	if (iNr >= pNames->iSize) return nullptr;

	return &pData[iNr];
}

C4Value *C4ValueMapData::GetItem(const char *strName)
{
	assert(pNames);
	if (!pNames) return nullptr;

	int32_t iNr = pNames->GetItemNr(strName);
	assert(iNr != -1);

	if (iNr == -1) return nullptr;

	return &pData[iNr];
}

int32_t C4ValueMapData::GetAnzItems()
{
	if (!pNames) return 0;
	return pNames->iSize;
}

void C4ValueMapData::Denumerate(C4ValueNumbers * numbers)
{
	if (!pNames) return;
	for (int32_t i = 0; i < pNames->iSize; i++)
		pData[i].Denumerate(numbers);
}

void C4ValueMapData::CompileFunc(StdCompiler *pComp, C4ValueNumbers * numbers)
{
	bool deserializing = pComp->isDeserializer();
	C4ValueMapNames *pOldNames = pNames;
	if (deserializing) Reset();
	// Compile item count
	int32_t iValueCnt;
	if (!deserializing) iValueCnt = pNames ? pNames->iSize : 0;
	pComp->Value(mkDefaultAdapt(iValueCnt, 0));
	// nuthing 2do for no items
	if (!iValueCnt) return;
	// Separator (';')
	pComp->Separator(StdCompiler::SEP_SEP2);
	// Data
	std::vector<std::string> Names;
	std::vector<C4Value> pNewValues;
	if (deserializing)
	{
		Names.resize(iValueCnt);
		pNewValues.resize(iValueCnt);
	}
	std::vector<std::string> &rNames = !deserializing ? pNames->pNames : Names;
	C4Value *pValues = !deserializing ? pData.data() : pNewValues.data();
	// Compile
	for (int32_t i = 0; i < iValueCnt; i++)
	{
		// Separate
		if (i) pComp->Separator();
		// Name
		pComp->Value(mkParAdapt(rNames[i], StdCompiler::RCT_Idtf));
		// Separator ('=')
		pComp->Separator(StdCompiler::SEP_SET);
		// Value
		pComp->Value(mkParAdapt(pValues[i], numbers));
	}
	// Set
	if (deserializing)
	{
		// Set
		CreateTempNameList();
		pNames->SetNameArray(std::move(Names));
		pData = std::move(pNewValues);
		// Assign old name list
		if (pOldNames) SetNameList(pOldNames);
	}
}

// *** C4ValueMapNames ***

// Lists up to this size are searched directly
static const int32_t MaxUnindexedNames = 16;

C4ValueMapNames::C4ValueMapNames() = default;

C4ValueMapNames::C4ValueMapNames(const C4ValueMapNames& NamesToCopy)
{
	ChangeNameList(NamesToCopy.pNames);
}

C4ValueMapNames& C4ValueMapNames::operator = (const C4ValueMapNames &NamesToCopy)
{
	ChangeNameList(NamesToCopy.pNames);
	return *this;
}

C4ValueMapNames::~C4ValueMapNames()
{
	Reset();
}

void C4ValueMapNames::Reset()
{
	// unreg all data lists
	while (pFirst) UnRegister(pFirst);
	// free name list
	pNames.clear();
	iSize = 0;
	pIndex.reset();
}

void C4ValueMapNames::Register(C4ValueMapData *pData)
{
	// add to begin of list
	pData->pNext = pFirst;
	pFirst = pData;
	// set name list
	pData->pNames = this;
}

void C4ValueMapNames::UnRegister(C4ValueMapData *pData)
{
	// find in list
	C4ValueMapData *pAktData = pFirst, *pLastData = nullptr;
	while (pAktData && pAktData != pData)
	{
		pLastData = pAktData;
		pAktData = pAktData->pNext;
	}

	if (!pAktData)
		// isn't registred here...
		return;

	// unreg
	if (pLastData)
		pLastData->pNext = pData->pNext;
	else
		pFirst = pData->pNext;
	pData->pNext = nullptr;

	pData->pNames = nullptr;
}

void C4ValueMapNames::ChangeNameList(std::vector<std::string> NewNames)
{
	// safe old name list
	std::vector<std::string> OldNames = std::move(pNames);

	// set new list and size
	pNames = std::move(NewNames);
	iSize = pNames.size();
	pIndex.reset();
	IndexNames(0);

	// call OnNameListChanged list for all "child" lists
	C4ValueMapData *pAktData = pFirst;
	while (pAktData)
	{
		pAktData->OnNameListChanged(OldNames);
		pAktData = pAktData->pNext;
	}
}

void C4ValueMapNames::SetNameArray(std::vector<std::string> NewNames)
{
	// simply pass it through...
	ChangeNameList(std::move(NewNames));
}

int32_t C4ValueMapNames::AddName(const char *pnName)
{
	// name already existing?
	int32_t iNr;
	if ((iNr=GetItemNr(pnName)) != -1)
		return iNr;

	// append to list; all other names keep their index, so the data lists only have to grow
	pNames.emplace_back(pnName ? pnName : "");
	++iSize;
	IndexNames(iSize - 1);
	for (C4ValueMapData *pAktData = pFirst; pAktData; pAktData = pAktData->pNext)
		pAktData->pData.resize(iSize);

	// return index to new element (simply last element)
	return iSize-1;
}

int32_t C4ValueMapNames::GetItemNr(const char *strName) const
{
	if (!strName) return -1;
	if (pIndex)
	{
		NameIndex::const_iterator it = pIndex->find(std::string_view(strName));
		return it != pIndex->end() ? it->second : -1;
	}
	for (int32_t i = 0; i < iSize; i++)
		if (pNames[i] == strName)
			return i;
	return -1;
}

void C4ValueMapNames::IndexNames(int32_t iFirst)
{
	// The index is maintained here and not in GetItemNr, so that lookups stay free of side effects
	if (iSize <= MaxUnindexedNames) return;
	if (!pIndex)
	{
		pIndex = std::make_unique<NameIndex>();
		iFirst = 0;
	}
	// for duplicate names, the first one counts
	for (int32_t i = iFirst; i < iSize; i++)
		pIndex->emplace(pNames[i], i);
}
