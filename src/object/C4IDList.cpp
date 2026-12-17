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

/* A dynamic list of C4IDs */

#include "C4Include.h"
#include "lib/StdAdaptors.h"
#include "game/C4Application.h"
#include "object/C4IDList.h"

#include "graphics/C4Draw.h"
#include "graphics/C4GraphicsResource.h"
#include "object/C4Def.h"
#include "object/C4DefList.h"

C4ID C4IDList::GetID(size_t index, int32_t *ipCount) const
{
	if (index >= Entries.size())
		return C4ID::None;
	if (ipCount)
		*ipCount = Entries[index].second;
	return Entries[index].first;
}

int32_t C4IDList::GetCount(size_t index) const
{
	if (index >= Entries.size())
		return 0;
	return Entries[index].second;
}

bool C4IDList::SetCount(size_t index, int32_t iCount)
{
	if (index >= Entries.size())
		return false;
	Entries[index].second = iCount;
	return true;
}

int32_t C4IDList::GetIDCount(C4ID c_id, int32_t iZeroDefVal) const
{
	for (const auto &entry : Entries)
	{
		if (entry.first == c_id)
			return entry.second ? entry.second : iZeroDefVal;
	}
	return 0;
}

bool C4IDList::SetIDCount(C4ID c_id, int32_t iCount, bool fAddNewID)
{
	for (auto &entry : Entries)
	{
		if (entry.first == c_id)
		{
			entry.second = iCount;
			return true;
		}
	}
	if (fAddNewID)
	{
		Entries.emplace_back(c_id, iCount);
		return true;
	}
	return false;
}

int32_t C4IDList::GetIndex(C4ID c_id) const
{
	for (size_t i = 0; i < Entries.size(); ++i)
	{
		if (Entries[i].first == c_id)
			return static_cast<int32_t>(i);
	}
	return -1;
}

bool C4IDList::IncreaseIDCount(C4ID c_id, bool fAddNewID, int32_t IncreaseBy, bool fRemoveEmpty)
{
	for (size_t i = 0; i < Entries.size(); ++i)
	{
		if (Entries[i].first == c_id)
		{
			Entries[i].second += IncreaseBy;
			if (fRemoveEmpty && !Entries[i].second)
				DeleteItem(i);
			return true;
		}
	}
	if (!fAddNewID)
		return true;
	Entries.emplace_back(c_id, IncreaseBy);
	return true;
}

// Access by category-sorted index
C4ID C4IDList::GetID(C4DefList &rDefs, int32_t dwCategory, int32_t index, int32_t *ipCount) const
{
	int32_t cindex = -1;
	if (ipCount)
		*ipCount = 0;
	for (const auto &entry : Entries)
	{
		C4Def *cDef;
		if ((dwCategory == C4D_All) || ((cDef = rDefs.ID2Def(entry.first)) && (cDef->Category & dwCategory)))
		{
			if (++cindex == index)
			{
				if (ipCount)
					*ipCount = entry.second;
				return entry.first;
			}
		}
	}
	return C4ID::None;
}

int32_t C4IDList::GetCount(C4DefList &rDefs, int32_t dwCategory, int32_t index) const
{
	int32_t cindex = -1;
	for (const auto &entry : Entries)
	{
		C4Def *cDef;
		if ((dwCategory == C4D_All) || ((cDef = rDefs.ID2Def(entry.first)) && (cDef->Category & dwCategory)))
		{
			if (++cindex == index)
				return entry.second;
		}
	}
	return 0;
}

bool C4IDList::SetCount(C4DefList &rDefs, int32_t dwCategory, int32_t index, int32_t iCount)
{
	int32_t cindex = -1;
	for (auto &entry : Entries)
	{
		C4Def *cDef;
		if ((dwCategory == C4D_All) || ((cDef = rDefs.ID2Def(entry.first)) && (cDef->Category & dwCategory)))
		{
			if (++cindex == index)
			{
				entry.second = iCount;
				return true;
			}
		}
	}
	return false;
}

int32_t C4IDList::GetNumberOfIDs(C4DefList &rDefs, int32_t dwCategory) const
{
	int32_t idnum = 0;
	for (const auto &entry : Entries)
	{
		C4Def *cDef;
		if ((dwCategory == C4D_All) || ((cDef = rDefs.ID2Def(entry.first)) && (cDef->Category & dwCategory)))
			idnum++;
	}
	return idnum;
}

// IDList merge
bool C4IDList::Add(C4IDList &rList)
{
	for (const auto &entry : rList.Entries)
		IncreaseIDCount(entry.first, true, entry.second);
	return true;
}

bool C4IDList::ConsolidateValids(C4DefList &rDefs, int32_t dwCategory)
{
	const size_t oldSize = Entries.size();
	Entries.erase(
		std::remove_if(Entries.begin(), Entries.end(), [&](const auto &entry) {
			C4Def *pDef = rDefs.ID2Def(entry.first);
			return !pDef || (dwCategory && !(pDef->Category & dwCategory));
		}),
		Entries.end());
	return Entries.size() != oldSize;
}

void C4IDList::Draw(C4Facet &cgo, int32_t iSelection,
                    C4DefList &rDefs, uint32_t dwCategory,
                    bool fCounts, int32_t iAlign) const
{
	int32_t sections = cgo.GetSectionCount();
	int32_t idnum = GetNumberOfIDs(rDefs, dwCategory);
	int32_t firstid = Clamp<int32_t>(iSelection - sections / 2, 0, std::max<int32_t>(idnum - sections, 0));
	int32_t idcount;
	C4ID c_id;
	C4Facet cgo2;
	std::string buf;
	for (int32_t cnt = 0; (cnt < sections) && (c_id = GetID(rDefs, dwCategory, firstid + cnt, &idcount)); cnt++)
	{
		cgo2 = cgo.TruncateSection(iAlign);
		rDefs.Draw(c_id, cgo2, (firstid + cnt == iSelection), 0);
		buf = FormatString("%dx", idcount);
		if (fCounts)
		{
			C4Application::Instance().pDraw->TextOut(buf.c_str(), C4Application::Instance().GraphicsResource.FontRegular, 1.0, cgo2.Surface, cgo2.X + cgo2.Wdt - 1, cgo2.Y + cgo2.Hgt - 1 - C4Application::Instance().GraphicsResource.FontRegular.GetFontHeight(), C4Draw::DEFAULT_MESSAGE_COLOR, ARight);
		}
	}
}

bool C4IDList::DeleteItem(size_t iIndex)
{
	if (iIndex >= Entries.size())
		return false;
	Entries.erase(Entries.begin() + iIndex);
	return true;
}

void C4IDList::CompileFunc(StdCompiler *pComp, bool fValues)
{
	bool deserializing = pComp->isDeserializer();
	bool fNaming = pComp->hasNaming();
	if (deserializing)
		Clear();

	int32_t iCount = static_cast<int32_t>(Entries.size());
	if (!fNaming)
		pComp->Value(iCount);

	size_t iNr = 0;
	for (;;)
	{
		if (!deserializing)
		{
			if (iNr >= Entries.size())
				break;
		}
		else
		{
			if (!fNaming && iNr >= static_cast<size_t>(iCount))
				break;
		}
		// Separator (';')
		if (iNr > 0 && !pComp->Separator(StdCompiler::SEP_SEP2))
			break;

		C4ID id = deserializing ? C4ID::None : Entries[iNr].first;
		int32_t count = deserializing ? 0 : Entries[iNr].second;

		// ID
		pComp->Value(mkDefaultAdapt(id, C4ID::None));
		if (id == C4ID::None)
			break;

		// Value: Skip this part if requested
		if (fValues)
		{
			if (pComp->Separator(StdCompiler::SEP_SET))
				pComp->Value(mkDefaultAdapt(count, 0));
		}
		else if (deserializing)
		{
			count = 0;
		}

		if (deserializing)
			Entries.emplace_back(id, count);

		iNr++;
	}
}
