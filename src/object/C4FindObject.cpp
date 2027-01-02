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
#include "landscape/C4Landscape.h"
#include "game/C4Game.h"
#include "object/C4FindObject.h"

#include "lib/C4Random.h"
#include "object/C4Def.h"
#include "object/C4DefList.h"
#include "object/C4GameObjects.h"
#include "object/C4Object.h"
#include "player/C4PlayerList.h"

#include <algorithm>

namespace
{
class C4FindObjectPathFree final : public C4FindObject
{
public:
	explicit C4FindObjectPathFree(const C4Value &target) : target(target) {}

private:
	// Other predicates can move or remove the target during traversal.
	C4Value target;
	bool Check(C4Object *obj) override
	{
		auto *to = target.getObj();
		return to && PathFree(obj->GetX(), obj->GetY(), to->GetX(), to->GetY());
	}
};
}

// *** C4FindObject

C4FindObject::~C4FindObject() = default;

std::unique_ptr<C4FindObject> C4FindObject::CreateByValue(const C4Value &DataVal, std::unique_ptr<C4SortObject> *ppSortObj, const C4Object *context, bool *has_layer_check)
{
	// Must be an array
	C4ValueArray *pArray = C4Value(DataVal).getArray();
	if (!pArray) return nullptr;

	const C4ValueArray &Data = *pArray;
	int32_t iType = Data[0].getInt();
	if (Inside<int32_t>(iType, C4SO_First, C4SO_Last))
	{
		// this is not a FindObject but a sort condition!
		// sort condition not desired here?
		if (!ppSortObj) return nullptr;
		// otherwise, create it!
		*ppSortObj = C4SortObject::CreateByValue(iType, Data, context);
		// done
		return nullptr;
	}

	switch (iType)
	{
	case C4FO_Not:
	{
		// Create child condition
		std::unique_ptr<C4FindObject> pCond = C4FindObject::CreateByValue(Data[1], nullptr, context, has_layer_check);
		if (!pCond) return nullptr;
		// wrap
		return std::make_unique<C4FindObjectNot>(std::move(pCond));
	}

	case C4FO_And: case C4FO_Or:
	{
		// Trivial case (one condition)
		if (Data.GetSize() == 2)
			return C4FindObject::CreateByValue(Data[1], nullptr, context, has_layer_check);
		// Create all childs, keeping only real entries
		std::vector<std::unique_ptr<C4FindObject>> ppConds;
		for (int32_t i = 0; i < Data.GetSize() - 1; i++)
			if (std::unique_ptr<C4FindObject> pCond = C4FindObject::CreateByValue(Data[i + 1], nullptr, context, has_layer_check))
				ppConds.push_back(std::move(pCond));
		// Create
		if (iType == C4FO_And)
			return std::make_unique<C4FindObjectAnd>(std::move(ppConds));
		else
			return std::make_unique<C4FindObjectOr>(std::move(ppConds));
	}

	case C4FO_Exclude:
	{
		C4Object *obj = Data[1].getObj();
		if (!obj) return nullptr;

		return std::make_unique<C4FindObjectExclude>(obj);
	}

	case C4FO_ID:
		return std::make_unique<C4FindObjectDef>(Data[1].getPropList());


	// #973: For all criteria using coordinates: If FindObject et al. are called in object context, offset by object center
	case C4FO_InRect:
	{
		int32_t x = Data[1].getInt();
		int32_t y = Data[2].getInt();
		int32_t w = Data[3].getInt();
		int32_t h = Data[4].getInt();
		if (context)
		{
			x += context->GetX();
			y += context->GetY();
		}
		return std::make_unique<C4FindObjectInRect>(C4Rect(x, y, w, h));
	}

	case C4FO_AtPoint:
	{
		int32_t x = Data[1].getInt();
		int32_t y = Data[2].getInt();
		if (context)
		{
			x += context->GetX();
			y += context->GetY();
		}
		return std::make_unique<C4FindObjectAtPoint>(x, y);
	}

	case C4FO_AtRect:
	{
		int32_t x = Data[1].getInt();
		int32_t y = Data[2].getInt();
		int32_t w = Data[3].getInt();
		int32_t h = Data[4].getInt();
		if (context)
		{
			x += context->GetX();
			y += context->GetY();
		}
		return std::make_unique<C4FindObjectAtRect>(x, y, w, h);
	}

	case C4FO_OnLine:
	{
		int32_t x1 = Data[1].getInt();
		int32_t y1 = Data[2].getInt();
		int32_t x2 = Data[3].getInt();
		int32_t y2 = Data[4].getInt();
		if (context)
		{
			x1 += context->GetX();
			x2 += context->GetX();
			y1 += context->GetY();
			y2 += context->GetY();
		}
		C4Landscape::Active().Nearest(x1, y1, x2, y2);
		return std::make_unique<C4FindObjectOnLine>(x1, y1, x2, y2);
	}

	case C4FO_Distance:
	{
		int32_t x = Data[1].getInt();
		int32_t y = Data[2].getInt();
		if (context)
		{
			x += context->GetX();
			y += context->GetY();
		}
		return std::make_unique<C4FindObjectDistance>(x, y, Data[3].getInt());
	}
	
	case C4FO_Cone:
	{
		int32_t x = Data[1].getInt();
		int32_t y = Data[2].getInt();
		if (context)
		{
			x += context->GetX();
			y += context->GetY();
		}
		return std::make_unique<C4FindObjectCone>(x, y, Data[3].getInt(), Data[4].getInt(), Data[5].getInt(), Data[6].getInt());
	}

	case C4FO_OCF:
		return std::make_unique<C4FindObjectOCF>(Data[1].getInt());

	case C4FO_Category:
		return std::make_unique<C4FindObjectCategory>(Data[1].getInt());

	case C4FO_Action:
	{
		C4String *pStr = Data[1].getStr();
		if (!pStr) return nullptr;
		// Don't copy, it should be safe
		return std::make_unique<C4FindObjectAction>(pStr->GetCStr());
	}

	case C4FO_PathFree:
		return std::make_unique<C4FindObjectPathFree>(Data[1]);

	case C4FO_Func:
	{
		// Get function name
		C4String *pStr = Data[1].getStr();
		if (!pStr) return nullptr;
		// Construct
		auto pFO = std::make_unique<C4FindObjectFunc>(pStr);
		// Add parameters
		for (int i = 2; i < Data.GetSize(); i++)
			pFO->SetPar(i - 2, Data[i]);
		// Done
		return pFO;
	}

	case C4FO_ActionTarget:
	{
		int index = 0;
		if (Data.GetSize() >= 3)
			index = Clamp(Data[2].getInt(), 0, 1);
		return std::make_unique<C4FindObjectActionTarget>(Data[1].getObj(), index);
	}

	case C4FO_Procedure:
		return std::make_unique<C4FindObjectProcedure>(Data[1].getStr());

	case C4FO_Container:
		return std::make_unique<C4FindObjectContainer>(Data[1].getObj());

	case C4FO_AnyContainer:
		return std::make_unique<C4FindObjectAnyContainer>();

	case C4FO_Owner:
		return std::make_unique<C4FindObjectOwner>(Data[1].getInt());

	case C4FO_Controller:
		return std::make_unique<C4FindObjectController>(Data[1].getInt());

	case C4FO_Layer:
		// explicit layer check given. do not add implicit layer check
		if (has_layer_check) *has_layer_check = true;
		return std::make_unique<C4FindObjectLayer>(Data[1].getObj());

	case C4FO_InArray:
		return std::make_unique<C4FindObjectInArray>(Data[1].getArray());

	case C4FO_Property:
	{
		// Get property name
		C4String *pStr = Data[1].getStr();
		if (!pStr) return nullptr;
		// Construct
		auto pFO = Data.GetSize() >= 3
			? std::make_unique<C4FindObjectProperty>(pStr, Data[2])
			: std::make_unique<C4FindObjectProperty>(pStr);
		// Done
		return pFO;
	}

	case C4FO_AnyLayer:
		// do not add implicit layer check
		if (has_layer_check) *has_layer_check = true;
		return nullptr;

	}
	return nullptr;
}

// Callers that cannot run script do not need an iterator registered for
// object removal. Keep the same traversal order for ties and random sorting.
template<typename Visit>
static void VisitObjects(const C4ObjectList &list, bool mayModify, Visit visit)
{
	if (mayModify)
	{
		for (C4Object *obj : list)
			if (!visit(obj)) break;
	}
	else
	{
		for (const auto *link = list.First; link; link = link->Next)
			if (!visit(link->Obj)) break;
	}
}

// Only narrow a global scan. Sector searches have their own traversal order.
// Returning false from visit stops the search at the first accepted match.
template<typename Visit>
void C4FindObject::ForEachMatch(const C4ObjectList &objs, bool ordered, bool compareDuringVisit, Visit visit)
{
	auto *container = GetContainer();
	if (!container || &objs != &C4Game::Active().Objects)
	{
		// Find can invoke a comparator during traversal. Only use the
		// untracked path for comparators known to be free of callbacks.
		const bool safeSort = !compareDuringVisit || !pSort || dynamic_cast<C4SortObjectRandom *>(pSort.get())
		                             || dynamic_cast<C4SortObjectDistance *>(pSort.get());
		const bool mayModify = !safeSort || CallsScript();
		auto &objects = C4Game::Active().Objects;
		const auto *lists = !mayModify && &objs == &objects ? objects.GetSearchLists(RequiredOwner(), RequiredDefinition(), RequiresCrew()) : nullptr;
		if (lists)
		{
			for (auto *obj : lists->global)
				if (obj->Status && Check(obj) && !visit(obj)) break;
			return;
		}
		VisitObjects(objs, mayModify, [&](C4Object *obj)
		{
			if (obj->Status && Check(obj)) return visit(obj);
			return true;
		});
		return;
	}

	// Pure counts don't depend on order. Otherwise restore main-list order
	// before running callbacks, comparing matches or breaking on a first hit.
	if (!ordered && !CallsScript())
	{
		for (C4Object *obj : container->Contents)
			if (obj->Status == C4OS_NORMAL && Check(obj))
				visit(obj);
		return;
	}

	// Snapshot the candidates, since a predicate can reorder the inventory.
	// Recheck membership through Check() before calling any script predicate.
	// Objects entering during the search are not part of this snapshot.
	std::vector<C4Object *> candidates;
	for (C4Object *obj : container->Contents)
		if (obj->Status == C4OS_NORMAL)
			candidates.push_back(obj);
	if (candidates.size() > 1)
	{
		C4Game::Active().Objects.EnsureObjectOrder();
		std::sort(candidates.begin(), candidates.end(), [](C4Object *a, C4Object *b)
		{
			return a->ObjectListOrder < b->ObjectListOrder;
		});
	}
	// A script can load a new scenario section and synchronously delete every
	// candidate. C4Value references are cleared automatically on removal.
	if (CallsScript() || pSort)
	{
		std::vector<C4Value> refs(candidates.begin(), candidates.end());
		for (const auto &ref : refs)
		{
			auto *obj = ref.getObj();
			if (obj && obj->Status == C4OS_NORMAL && Check(obj) && ref.getObj() && !visit(obj))
				break;
		}
		return;
	}
	for (C4Object *obj : candidates)
		if (Check(obj) && !visit(obj))
			break;
}

int32_t C4FindObject::Count(const C4ObjectList &Objs)
{
	if (IsImpossible()) return 0;
	if (IsEnsured()) return Objs.ObjectCount();
	int32_t count = 0;
	ForEachMatch(Objs, false, false, [&](C4Object *) { ++count; return true; });
	return count;
}

C4Object *C4FindObject::Find(const C4ObjectList &Objs)
{
	if (IsImpossible()) return nullptr;
	C4Value best;
	ForEachMatch(Objs, true, true, [&](C4Object *obj)
	{
		// Both Check and Compare can remove the object.
		if (!obj->Status) return true;
		if (!pSort)
		{
			best = C4VObj(obj);
			return false;
		}
		C4Value current(obj);
		if ((!best.getObj() || pSort->Compare(obj, best.getObj()) > 0) && current.getObj() && obj->Status)
			best = current;
		return true;
	});
	return best.getObj();
}

C4ValueArray *C4FindObject::FindMany(const C4ObjectList &Objs)
{
	if (IsImpossible()) return new C4ValueArray();
	auto result = std::make_unique<C4ValueArray>(32);
	int32_t size = 0;
	ForEachMatch(Objs, true, false, [&](C4Object *obj)
	{
		if (size >= result->GetSize())
			result->SetSize(size * 2);
		(*result)[size++] = C4VObj(obj);
		return true;
	});
	result->SetSize(size);
	CheckObjectStatus(result.get());
	if (pSort) pSort->SortObjects(result.get());
	return result.release();
}

// Never walk more occupied sectors than the search area covers. Shape
// searches have their own ordering and deduplication and do not use this.
template<typename Visit>
static bool VisitIndexedArea(const C4LArea &area, const C4GameObjects::SearchLists *lists, Visit visit)
{
	if (!lists) return false;
	const auto width = area.xL - area.pFirst->x + 1 - (area.gapX.end - area.gapX.first);
	const auto height = area.yL - area.pFirst->y + 1 - (area.gapY.end - area.gapY.first);
	auto &grid = C4Game::Active().Objects.Sectors;
	if (area.pFirst == &grid.SectorOut || lists->sectors.size() > uint64_t(width) * height)
	{
		// A small area can still contain many unrelated objects. Look up
		// only its sectors, in the same order as the ordinary traversal.
		for (auto *sector = area.First(); sector; sector = area.Next(sector))
		{
			const int number = sector == &grid.SectorOut ? grid.Size : sector->y * grid.Wdt + sector->x;
			auto it = lists->sectors.find(number);
			if (it != lists->sectors.end())
				for (auto *obj : it->second) visit(obj);
		}
		return true;
	}
	for (const auto &[number, bucket] : lists->sectors)
	{
		auto *sector = number == grid.Size ? &grid.SectorOut : &grid.Sectors[number];
		if (!area.Contains(sector)) continue;
		for (auto *obj : bucket) visit(obj);
	}
	return true;
}

int32_t C4FindObject::Count(const C4ObjectList &Objs, const C4LSectors &Sct)
{
	// Trivial cases
	if (IsImpossible())
		return 0;
	if (IsEnsured())
		return Objs.ObjectCount();
	// Check bounds
	C4Rect *pBounds = GetBounds();
	if (!pBounds)
		return Count(Objs);
	else if (UseShapes())
	{
		// Get area
		C4LArea Area(&C4Game::Active().Objects.Sectors, *pBounds); C4LSector *pSct;
		C4ObjectList *pLst = Area.FirstObjectShapes(&pSct);
		// Check if a single-sector check is enough
		if (!Area.Next(pSct))
			return Count(pSct->ObjectShapes);
		// Create marker, count over all areas
		uint32_t iMarker = C4Game::Active().Objects.GetNextMarker();
		int32_t iCount = 0;
		for (; pLst; pLst=Area.NextObjectShapes(pLst, &pSct))
			for (C4Object *obj : *pLst)
				if (obj->Status)
					if (obj->Marker != iMarker)
					{
						obj->Marker = iMarker;
						if (Check(obj))
							iCount++;
					}
		return iCount;
	}
	else
	{
		// Count objects per area
		C4LArea Area(&C4Game::Active().Objects.Sectors, *pBounds); C4LSector *pSct;
		int32_t iCount = 0;
		if (!CallsScript())
		{
			auto *lists = C4Game::Active().Objects.GetSearchLists(RequiredOwner(), RequiredDefinition(), RequiresCrew());
			if (VisitIndexedArea(Area, lists, [&](C4Object *obj) { if (obj->Status && Check(obj)) ++iCount; }))
				return iCount;
		}
		for (C4ObjectList *pLst=Area.FirstObjects(&pSct); pLst; pLst=Area.NextObjects(pLst, &pSct))
			iCount += Count(*pLst);
		return iCount;
	}
}

C4Object *C4FindObject::Find(const C4ObjectList &Objs, const C4LSectors &Sct)
{
	// Trivial case
	if (IsImpossible())
		return nullptr;
	C4Object *pBestResult = nullptr;
	// Check bounds
	C4Rect *pBounds = GetBounds();
	if (!pBounds)
		return Find(Objs);
	// Traverse areas, return first matching object w/o sort or best with sort
	else if (UseShapes())
	{
		C4LArea Area(&C4Game::Active().Objects.Sectors, *pBounds); C4LSector *pSct;
		auto *list = Area.FirstObjectShapes(&pSct);
		if (!Area.Next(pSct)) return Find(*list);
		// A shape can occupy several sectors, including opposite corners.
		// Evaluate script predicates and sorting only once per candidate.
		const auto marker = C4Game::Active().Objects.GetNextMarker();
		for (; list; list = Area.NextObjectShapes(list, &pSct))
			for (C4Object *obj : *list)
			{
				if (!obj->Status || obj->Marker == marker) continue;
				obj->Marker = marker;
				if (!Check(obj) || !obj->Status) continue;
				if (!pSort) return obj;
				if ((!pBestResult || pSort->Compare(obj, pBestResult) > 0) && obj->Status)
					pBestResult = obj;
			}
	}
	else
	{
		C4LArea Area(&C4Game::Active().Objects.Sectors, *pBounds); C4LSector *pSct;
		C4Object *pObj;
		for (C4ObjectList *pLst=Area.FirstObjects(&pSct); pLst; pLst=Area.NextObjects(pLst, &pSct))
		{
			if ((pObj = Find(*pLst)))
			{
				if (!pSort)
					return pObj;
				else if (!pBestResult || pSort->Compare(pObj, pBestResult) > 0)
					if (pObj->Status)
						pBestResult = pObj;
			}
		}
	}
	return pBestResult;
}

// return is to be freed by the caller
C4ValueArray *C4FindObject::FindMany(const C4ObjectList &Objs, const C4LSectors &Sct)
{
	// Trivial case
	if (IsImpossible())
		return new C4ValueArray();
	C4Rect *pBounds = GetBounds();
	if (!pBounds)
		return FindMany(Objs);
	// Prepare for array that may be generated
	C4ValueArray *pArray; int32_t iSize;
	// Check shape lists?
	if (UseShapes())
	{
		// Get area
		C4LArea Area(&C4Game::Active().Objects.Sectors, *pBounds); C4LSector *pSct;
		C4ObjectList *pLst = Area.FirstObjectShapes(&pSct);
		// Check if a single-sector check is enough
		if (!Area.Next(pSct))
			return FindMany(pSct->ObjectShapes);
		// Set up array
		pArray = new C4ValueArray(32); iSize = 0;
		// Create marker, search all areas
		uint32_t iMarker = C4Game::Active().Objects.GetNextMarker();
		for (; pLst; pLst=Area.NextObjectShapes(pLst, &pSct))
			for (C4Object *obj : *pLst)
				if (obj->Status)
					if (obj->Marker != iMarker)
					{
						obj->Marker = iMarker;
						if (Check(obj))
						{
							// Grow the array, if neccessary
							if (iSize >= pArray->GetSize())
								pArray->SetSize(iSize * 2);
							// Add object
							(*pArray)[iSize++] = C4VObj(obj);
						}
					}
	}
	else
	{
		// Set up array
		pArray = new C4ValueArray(32); iSize = 0;
		// Search
		C4LArea Area(&C4Game::Active().Objects.Sectors, *pBounds); C4LSector *pSct;
		// Sorting happens after collection, so only predicates can mutate the list.
		const bool mayModify = CallsScript();
		auto collect = [&](C4Object *obj)
		{
			if (obj->Status && Check(obj))
			{
				if (iSize >= pArray->GetSize())
					pArray->SetSize(iSize * 2);
				(*pArray)[iSize++] = C4VObj(obj);
			}
			return true;
		};
		const auto *lists = mayModify ? nullptr : C4Game::Active().Objects.GetSearchLists(RequiredOwner(), RequiredDefinition(), RequiresCrew());
		if (!VisitIndexedArea(Area, lists, collect))
			for (C4ObjectList *pLst=Area.FirstObjects(&pSct); pLst; pLst=Area.NextObjects(pLst, &pSct))
				VisitObjects(*pLst, mayModify, collect);
	}
	// Shrink array
	pArray->SetSize(iSize);
	// Recheck object status (may shrink array again)
	CheckObjectStatus(pArray);
	// Apply sorting
	if (pSort) pSort->SortObjects(pArray);
	return pArray;
}

void C4FindObject::CheckObjectStatus(C4ValueArray *pArray)
{
	// A later predicate can remove an earlier match, clearing its reference.
	int32_t kept = 0;
	for (int32_t i = 0; i < pArray->GetSize(); ++i)
	{
		auto *obj = pArray->GetItem(i).getObj();
		if (!obj || !obj->Status) continue;
		if (kept != i) (*pArray)[kept] = pArray->GetItem(i);
		++kept;
	}
	if (kept != pArray->GetSize()) pArray->SetSize(kept);
}

void C4FindObject::SetSort(std::unique_ptr<C4SortObject> pToSort)
{
	pSort = std::move(pToSort);
}


// *** C4FindObjectNot

bool C4FindObjectNot::Check(C4Object *pObj)
{
	return !pCond->Check(pObj);
}

// *** C4FindObjectAnd

C4FindObjectAnd::C4FindObjectAnd(std::vector<std::unique_ptr<C4FindObject>> conds)
		: iCnt(conds.size()), ppConds(std::move(conds)), fUseShapes(false), fHasBounds(false)
{
	// Filter ensured entries
	int32_t i;
	for (i = 0; i < iCnt; )
		if (ppConds[i]->IsEnsured())
		{
			ppConds.erase(ppConds.begin() + i);
			iCnt--;
		}
		else
			i++;
	// Intersect all child bounds
	for (i = 0; i < iCnt; i++)
	{
		C4Rect *pChildBounds = ppConds[i]->GetBounds();
		if (pChildBounds)
		{
			if (!fHasBounds)
			{
				fUseShapes = ppConds[i]->UseShapes();
				Bounds = *pChildBounds;
				fHasBounds = true;
			}
			// some objects might be in an rect and at a point not in that rect
			// so do not intersect shapes bounds with rects bound
			else if (!C4Landscape::Active().Wraps() && fUseShapes == ppConds[i]->UseShapes())
				Bounds.Intersect(*pChildBounds);
			// simply use a larger rect than strictly necessary,
			// the objects will be filtered out later
		}
	}
}

const C4Def *C4FindObjectAnd::RequiredDefinition() const
{
	for (const auto &cond : ppConds)
		if (auto *def = cond->RequiredDefinition()) return def;
	return nullptr;
}

bool C4FindObjectAnd::RequiresCrew() const
{
	for (const auto &cond : ppConds)
		if (cond->RequiresCrew()) return true;
	return false;
}

int32_t C4FindObjectAnd::RequiredOwner() const
{
	// A mandatory owner can be nested in an AND, never infer one through OR or NOT.
	for (const auto &cond : ppConds)
		if (auto owner = cond->RequiredOwner(); owner >= 0) return owner;
	return -1;
}

C4Object *C4FindObjectAnd::GetContainer() const
{
	for (const auto &cond : ppConds)
	{
		if (auto *container = cond->GetContainer())
			return container;
		// A preceding script filter must still see objects outside the container.
		if (cond->CallsScript()) break;
	}
	return nullptr;
}

bool C4FindObjectAnd::CallsScript() const
{
	return std::any_of(ppConds.begin(), ppConds.end(), [](const auto &cond) { return cond->CallsScript(); });
}

bool C4FindObjectAnd::Check(C4Object *pObj)
{
	for (int32_t i = 0; i < iCnt; i++)
		if (!ppConds[i]->Check(pObj))
			return false;
	return true;
}

bool C4FindObjectAnd::IsImpossible()
{
	for (int32_t i = 0; i < iCnt; i++)
		if (ppConds[i]->IsImpossible())
			return true;
	return false;
}

// *** C4FindObjectOr

C4FindObjectOr::C4FindObjectOr(std::vector<std::unique_ptr<C4FindObject>> conds)
		: iCnt(conds.size()), ppConds(std::move(conds)), fHasBounds(false)
{
	// Filter impossible entries
	int32_t i;
	for (i = 0; i < iCnt; )
		if (ppConds[i]->IsImpossible())
		{
			ppConds.erase(ppConds.begin() + i);
			iCnt--;
		}
		else
			i++;
	// Sum up all child bounds
	for (i = 0; i < iCnt; i++)
	{
		C4Rect *pChildBounds = ppConds[i]->GetBounds();
		if (!pChildBounds) { fHasBounds = false; break; }
		// With objects that have a position outside their shape, mixing
		// shape bounds with rect bounds results in no bounds
		if (fHasBounds && fUseShapes != ppConds[i]->UseShapes())
			{ fHasBounds = false; break; }
		if (fHasBounds)
			Bounds.Add(*pChildBounds);
		else
		{
			fUseShapes = ppConds[i]->UseShapes();
			Bounds = *pChildBounds;
			fHasBounds = true;
		}
	}
}

bool C4FindObjectOr::CallsScript() const
{
	return std::any_of(ppConds.begin(), ppConds.end(), [](const auto &cond) { return cond->CallsScript(); });
}

bool C4FindObjectOr::Check(C4Object *pObj)
{
	for (int32_t i = 0; i < iCnt; i++)
		if (ppConds[i]->Check(pObj))
			return true;
	return false;
}

bool C4FindObjectOr::IsEnsured()
{
	for (int32_t i = 0; i < iCnt; i++)
		if (ppConds[i]->IsEnsured())
			return true;
	return false;
}

// *** C4FindObject* (primitive conditions)

bool C4FindObjectExclude::Check(C4Object *pObj)
{
	return pObj != pExclude;
}

const C4Def *C4FindObjectDef::RequiredDefinition() const
{
	return dynamic_cast<const C4Def *>(def);
}

bool C4FindObjectDef::Check(C4Object *pObj)
{
	return pObj->GetPrototype() == def;
}

bool C4FindObjectDef::IsImpossible()
{
	return !def || !def->GetDef() || !def->GetDef()->Count;
}

bool C4FindObjectInRect::Check(C4Object *pObj)
{
	const auto &land = C4Landscape::Active();
	if (!land.Wraps()) return rect.Contains(pObj->GetX(), pObj->GetY());
	return Inside(land.XAxis.Normalize(pObj->GetX() - rect.x), 0, rect.Wdt - 1) &&
	       Inside(land.YAxis.Normalize(pObj->GetY() - rect.y), 0, rect.Hgt - 1);
}

bool C4FindObjectInRect::IsImpossible()
{
	return !rect.Wdt || !rect.Hgt;
}

bool C4FindObjectAtPoint::Check(C4Object *pObj)
{
	const auto &land = C4Landscape::Active();
	return pObj->Shape.Contains(land.XAxis.Delta(pObj->GetX(), bounds.x), land.YAxis.Delta(pObj->GetY(), bounds.y));
}

bool C4FindObjectAtRect::Check(C4Object *pObj)
{
	C4Rect rcShapeBounds = pObj->Shape;
	rcShapeBounds.x += pObj->GetX(); rcShapeBounds.y += pObj->GetY();
	const auto &land = C4Landscape::Active();
	land.Nearest(bounds.x + (bounds.Wdt - rcShapeBounds.Wdt) / 2,
	             bounds.y + (bounds.Hgt - rcShapeBounds.Hgt) / 2, rcShapeBounds.x, rcShapeBounds.y);
	return !!rcShapeBounds.Overlap(bounds);
}

bool C4FindObjectOnLine::Check(C4Object *pObj)
{
	int32_t ox = pObj->GetX(), oy = pObj->GetY();
	C4Landscape::Active().Nearest((x + x2) / 2, (y + y2) / 2, ox, oy);
	return pObj->Shape.IntersectsLine(x - ox, y - oy, x2 - ox, y2 - oy);
}

bool C4FindObjectDistance::Check(C4Object *pObj)
{
	const auto &land = C4Landscape::Active();
	const int dx = land.XAxis.Delta(x, pObj->GetX()), dy = land.YAxis.Delta(y, pObj->GetY());
	return int64_t(dx) * dx + int64_t(dy) * dy <= r2;
}

bool C4FindObjectCone::Check(C4Object *pObj)
{
	const auto &land = C4Landscape::Active();
	const int dx = land.XAxis.Delta(x, pObj->GetX()), dy = land.YAxis.Delta(y, pObj->GetY());
	bool in_circle = int64_t(dx) * dx + int64_t(dy) * dy <= r2;
	int32_t obj_angle = Angle(0, 0, dx, dy, prec_angle);
	bool in_cone = Inside(obj_angle, cone_angle - cone_width, cone_angle + cone_width) ||
		Inside(obj_angle - 360 * prec_angle, cone_angle - cone_width, cone_angle + cone_width) ||
		Inside(obj_angle + 360 * prec_angle, cone_angle - cone_width, cone_angle + cone_width);
	return in_circle && in_cone;
}

bool C4FindObjectOCF::RequiresCrew() const
{
	// Combined OCF masks match any bit, so crew is only mandatory on its own.
	return ocf == OCF_CrewMember;
}

bool C4FindObjectOCF::Check(C4Object *pObj)
{
	return !! (pObj->OCF & ocf);
}

bool C4FindObjectOCF::IsImpossible()
{
	return !ocf;
}

bool C4FindObjectCategory::Check(C4Object *pObj)
{
	return !! (pObj->Category & iCategory);
}

bool C4FindObjectCategory::IsEnsured()
{
	return !iCategory;
}

bool C4FindObjectAction::Check(C4Object *pObj)
{
	assert(pObj);
	if (!pObj->GetAction()) return false;
	return SEqual(pObj->GetAction()->GetName(), szAction);
}

bool C4FindObjectActionTarget::Check(C4Object *pObj)
{
	assert(index >= 0 && index <= 1);
	assert(pObj);
	if (!pObj->GetAction()) return false;
	if (index == 0)
		return pObj->Action.Target == pActionTarget;
	else if (index == 1)
		return pObj->Action.Target2 == pActionTarget;
	else
		return false;
}

bool C4FindObjectProcedure::Check(C4Object *pObj)
{
	assert(pObj);
	if (!pObj->GetAction()) return false;
	C4Value v;
	pObj->GetAction()->GetProperty(P_Procedure, &v);
	return v != C4VNull && v.getStr() == procedure;
}

bool C4FindObjectProcedure::IsImpossible()
{
	return false;
}

bool C4FindObjectContainer::Check(C4Object *pObj)
{
	return pObj->Contained == pContainer;
}

bool C4FindObjectAnyContainer::Check(C4Object *pObj)
{
	return !! pObj->Contained;
}

bool C4FindObjectOwner::Check(C4Object *pObj)
{
	return pObj->Owner == iOwner;
}

bool C4FindObjectOwner::IsImpossible()
{
	return iOwner != NO_OWNER && !ValidPlr(iOwner);
}

bool C4FindObjectController::Check(C4Object *pObj)
{
	return pObj->Controller == controller;
}

bool C4FindObjectController::IsImpossible()
{
	return controller != NO_OWNER && !ValidPlr(controller);
}

// *** C4FindObjectFunc

void C4FindObjectFunc::SetPar(int i, const C4Value &Par)
{
	// Over limit?
	if (i >= C4AUL_MAX_Par) return;
	// Set parameter
	Pars[i] = Par;
}

bool C4FindObjectFunc::Check(C4Object *pObj)
{
	assert(Name); // checked in constructor
	// Function not found?
	return pObj->Call(Name, &Pars).getBool();
}

bool C4FindObjectFunc::IsImpossible()
{
	return false;
}

// *** C4FindObjectLayer

bool C4FindObjectLayer::Check(C4Object *pObj)
{
	return pObj->Layer == pLayer;
}

bool C4FindObjectLayer::IsImpossible()
{
	return false;
}

// *** C4FindObjectInArray

bool C4FindObjectInArray::Check(C4Object *pObj)
{
	// O(n) array look-up
	if (!pArray) return false;
	int32_t sz = pArray->GetSize();
	for (int i=0; i<sz; ++i)
		if (pArray->_GetItem(i).getObj() == pObj)
			return true;
	return false;
}

bool C4FindObjectInArray::IsImpossible()
{
	return !pArray || !pArray->GetSize();
}

// *** C4FindObjectProperty

bool C4FindObjectProperty::Check(C4Object *pObj)
{
	assert(Name); // checked in constructor
	C4Value value;
	return pObj->GetPropertyByS(Name, &value) && (have_value ? value == Value : value.getBool());
}

bool C4FindObjectProperty::IsImpossible()
{
	return false;
}


// *** C4SortObject

std::unique_ptr<C4SortObject> C4SortObject::CreateByValue(const C4Value &DataVal, const C4Object *context)
{
	// Must be an array
	const C4ValueArray *pArray = C4Value(DataVal).getArray();
	if (!pArray) return nullptr;
	const C4ValueArray &Data = *pArray;
	int32_t iType = Data[0].getInt();
	return CreateByValue(iType, Data, context);
}

std::unique_ptr<C4SortObject> C4SortObject::CreateByValue(int32_t iType, const C4ValueArray &Data, const C4Object *context)
{
	switch (iType)
	{
	case  C4SO_Reverse:
	{
		// create child sort
		std::unique_ptr<C4SortObject> pChildSort = C4SortObject::CreateByValue(Data[1], context);
		if (!pChildSort) return nullptr;
		// wrap
		return std::make_unique<C4SortObjectReverse>(std::move(pChildSort));
	}

	case C4SO_Multiple:
	{
		// Trivial case (one sort)
		if (Data.GetSize() == 2)
		{
			return C4SortObject::CreateByValue(Data[1], context);
		}
		// Create all children, keeping only real entries
		std::vector<std::unique_ptr<C4SortObject>> ppSorts;
		for (int32_t i = 0; i < Data.GetSize() - 1; i++)
		{
			if (std::unique_ptr<C4SortObject> pSort = C4SortObject::CreateByValue(Data[i+1], context))
				ppSorts.push_back(std::move(pSort));
		}
		// Create
		return std::make_unique<C4SortObjectMultiple>(std::move(ppSorts));
	}

	case C4SO_Distance:
	{
		int32_t x = Data[1].getInt();
		int32_t y = Data[2].getInt();
		if (context)
		{
			x += context->GetX();
			y += context->GetY();
		}
		return std::make_unique<C4SortObjectDistance>(x, y);
	}

	case C4SO_Random:
		return std::make_unique<C4SortObjectRandom>();

	case C4SO_Speed:
		return std::make_unique<C4SortObjectSpeed>();

	case C4SO_Mass:
		return std::make_unique<C4SortObjectMass>();

	case C4SO_Value:
		return std::make_unique<C4SortObjectValue>();

	case C4SO_Func:
	{
		// Get function name
		C4String *pStr = Data[1].getStr();
		if (!pStr) return nullptr;
		// Construct
		auto pSO = std::make_unique<C4SortObjectFunc>(pStr);
		// Add parameters
		for (int i = 2; i < Data.GetSize(); i++)
			pSO->SetPar(i - 2, Data[i]);
		// Done
		return pSO;
	}

	}
	return nullptr;
}

void C4SortObject::SortObjects(C4ValueArray *pArray)
{
	pArray->Sort(*this);
}

// *** C4SortObjectByValue

C4SortObjectByValue::C4SortObjectByValue()
		: C4SortObject()
{
}

bool C4SortObjectByValue::PrepareCache(const C4ValueArray *pObjs)
{
	// Clear old cache
	pVals.clear(); iSize = 0;
	// Create new cache
	iSize = pObjs->GetSize(); pVals.resize(iSize);
	for (int32_t i = 0; i < iSize; i++)
		pVals[i] = CompareGetValue(pObjs->GetItem(i)._getObj());
	// Okay
	return true;
}

int32_t C4SortObjectByValue::Compare(C4Object *pObj1, C4Object *pObj2)
{
	// this is rather slow, should only be called in special cases

	// make sure to hardcode the call order, as it might lead to desyncs otherwise [Icewing]
	int32_t iValue1 = CompareGetValue(pObj1);
	int32_t iValue2 = CompareGetValue(pObj2);
	return iValue2 - iValue1;
}

int32_t C4SortObjectByValue::CompareCache(int32_t iObj1, int32_t iObj2, C4Object *pObj1, C4Object *pObj2)
{
	assert(!pVals.empty()); assert(iObj1 >= 0 && iObj1 < iSize); assert(iObj2 >= 0 && iObj2 < iSize);
	// Might overflow for large values...!
	return pVals[iObj2] - pVals[iObj1];
}

int32_t C4SortObjectReverse::Compare(C4Object *pObj1, C4Object *pObj2)
{
	return pSort->Compare(pObj2, pObj1);
}

bool C4SortObjectReverse::PrepareCache(const C4ValueArray *pObjs)
{
	return pSort->PrepareCache(pObjs);
}

int32_t C4SortObjectReverse::CompareCache(int32_t iObj1, int32_t iObj2, C4Object *pObj1, C4Object *pObj2)
{
	return pSort->CompareCache(iObj2, iObj1, pObj2, pObj1);
}

int32_t C4SortObjectMultiple::Compare(C4Object *pObj1, C4Object *pObj2)
{
	// return first comparison that's nonzero
	int32_t iCmp;
	for (int32_t i=0; i<iCnt; ++i)
		if ((iCmp = ppSorts[i]->Compare(pObj1, pObj2)))
			return iCmp;
	// all comparisons equal
	return 0;
}

bool C4SortObjectMultiple::PrepareCache(const C4ValueArray *pObjs)
{
	bool fCaches = false;
	for (int32_t i=0; i<iCnt; ++i)
		fCaches |= ppSorts[i]->PrepareCache(pObjs);
	// return wether a sort citerion uses a cache
	return fCaches;
}

int32_t C4SortObjectMultiple::CompareCache(int32_t iObj1, int32_t iObj2, C4Object *pObj1, C4Object *pObj2)
{
	// return first comparison that's nonzero
	int32_t iCmp;
	for (int32_t i=0; i<iCnt; ++i)
		if ((iCmp = ppSorts[i]->CompareCache(iObj1, iObj2, pObj1, pObj2)))
			return iCmp;
	// all comparisons equal
	return 0;
}

int32_t C4SortObjectDistance::CompareGetValue(C4Object *pFor)
{
	const auto &land = C4Landscape::Active();
	int32_t dx = land.XAxis.Delta(iX, pFor->GetX()), dy = land.YAxis.Delta(iY, pFor->GetY());
	return dx*dx+dy*dy;
}

int32_t C4SortObjectRandom::CompareGetValue(C4Object *pFor)
{
	return Random(1 << 16);
}

int32_t C4SortObjectSpeed::CompareGetValue(C4Object *pFor)
{
	return fixtoi(pFor->xdir*pFor->xdir + pFor->ydir*pFor->ydir);
}

int32_t C4SortObjectMass::CompareGetValue(C4Object *pFor)
{
	return pFor->Mass;
}

int32_t C4SortObjectValue::CompareGetValue(C4Object *pFor)
{
	return pFor->GetValue(nullptr, NO_OWNER);
}

void C4SortObjectFunc::SetPar(int i, const C4Value &Par)
{
	// Over limit?
	if (i >= C4AUL_MAX_Par) return;
	// Set parameter
	Pars[i] = Par;
}

int32_t C4SortObjectFunc::CompareGetValue(C4Object *pObj)
{
	if (!Name) return false;
	return pObj->Call(Name, &Pars).getInt();
}
