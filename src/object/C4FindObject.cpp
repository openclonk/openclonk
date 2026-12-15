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
#include "object/C4FindObject.h"

#include <optional>

#include "lib/C4Random.h"
#include "object/C4Def.h"
#include "object/C4DefList.h"
#include "object/C4GameObjects.h"
#include "object/C4Object.h"
#include "player/C4PlayerList.h"

// *** C4FindObject

C4FindObject::~C4FindObject() = default;

std::unique_ptr<C4FindObject> C4FindObject::CreateByValue(const C4Landscape &land, const C4PlayerList &players, const C4Value &DataVal, std::unique_ptr<C4SortObject> *ppSortObj, const C4Object *context, bool *has_layer_check)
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
		*ppSortObj = C4SortObject::CreateByValue(land, iType, Data, context);
		// done
		return nullptr;
	}

	switch (iType)
	{
	case C4FO_Not:
	{
		// Create child condition
		std::unique_ptr<C4FindObject> pCond = C4FindObject::CreateByValue(land, players, Data[1], nullptr, context, has_layer_check);
		if (!pCond) return nullptr;
		// wrap
		return std::make_unique<C4FindObjectNot>(std::move(pCond));
	}

	case C4FO_And: case C4FO_Or:
	{
		// Trivial case (one condition)
		if (Data.GetSize() == 2)
			return C4FindObject::CreateByValue(land, players, Data[1], nullptr, context, has_layer_check);
		// Create all childs, keeping only real entries
		std::vector<std::unique_ptr<C4FindObject>> ppConds;
		for (int32_t i = 0; i < Data.GetSize() - 1; i++)
			if (std::unique_ptr<C4FindObject> pCond = C4FindObject::CreateByValue(land, players, Data[i + 1], nullptr, context, has_layer_check))
				ppConds.push_back(std::move(pCond));
		// Create
		if (iType == C4FO_And)
			return std::make_unique<C4FindObjectAnd>(land, std::move(ppConds));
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
		return std::make_unique<C4FindObjectInRect>(land, C4Rect(x, y, w, h));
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
		return std::make_unique<C4FindObjectAtPoint>(land, x, y);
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
		return std::make_unique<C4FindObjectAtRect>(land, x, y, w, h);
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
		land.Nearest(x1, y1, x2, y2);
		return std::make_unique<C4FindObjectOnLine>(land, x1, y1, x2, y2);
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
		return std::make_unique<C4FindObjectDistance>(land, x, y, Data[3].getInt());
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
		return std::make_unique<C4FindObjectCone>(land, x, y, Data[3].getInt(), Data[4].getInt(), Data[5].getInt(), Data[6].getInt());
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
		return std::make_unique<C4FindObjectOwner>(players, Data[1].getInt());

	case C4FO_Controller:
		return std::make_unique<C4FindObjectController>(players, Data[1].getInt());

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

// Visit lists in sector order until the visitor returns false. Only multi-sector
// shape searches need a marker, since each object has exactly one center.
template<typename Visitor>
void C4FindObject::VisitLists(C4GameObjects &objects, Visitor visit)
{
	const auto *bounds = GetBounds();
	if (!bounds)
	{
		visit(objects, nullptr, false);
		return;
	}

	const C4LArea area(&objects.Sectors, *bounds);
	auto *sector = area.First();
	if (!sector) return;
	const bool shapes = UseShapes();
	std::optional<C4ObjectVisit> visited;
	if (shapes && area.Next(sector)) visited.emplace(objects);
	for (; sector; sector = area.Next(sector))
		if (!visit(shapes ? sector->ObjectShapes : sector->Objects, visited ? &*visited : nullptr, !shapes)) return;
}

bool C4FindObject::Matches(C4Object *obj, C4ObjectVisit *marker)
{
	if (!obj->Status) return false;
	if (marker && !marker->FirstVisit(obj)) return false;
	return Check(obj);
}

int32_t C4FindObject::Count(C4GameObjects &objects)
{
	if (IsImpossible()) return 0;
	if (IsEnsured()) return objects.ObjectCount();

	// Script predicates can remove earlier matches. Count the same survivors
	// as FindObjects without running any predicate twice.
	if (callsScript)
	{
		std::unique_ptr<C4ValueArray> matches(FindMany(objects));
		return matches->GetSize();
	}

	int32_t count = 0;
	VisitLists(objects, [&](const C4ObjectList &list, C4ObjectVisit *marker, bool)
	{
		// Script predicates in earlier sectors can change later conditions.
		if (!marker && IsImpossible()) return true;
		if (!marker && IsEnsured())
			count += list.ObjectCount();
		else
			for (auto *obj : list)
				if (Matches(obj, marker)) ++count;
		return true;
	});
	return count;
}

C4Object *C4FindObject::Find(C4GameObjects &objects)
{
	if (IsImpossible()) return nullptr;

	// Comparisons may run script that removes either operand. Keep the
	// surviving object even if the script gave the deleted one a better rank.
	const bool track = pSort && (callsScript || pSort->CallsScript());
	std::vector<C4Object *> matches;
	bool lostWinner = false;
	auto prefer = [&](C4Object *current, C4Object *next, bool centerComparison = false)
	{
		if ((current && !current->Status) || (next && !next->Status)) lostWinner = true;
		if (!next || !next->Status) return current;
		if (!current || !current->Status) return next;
		const bool better = pSort->Compare(next, current) > 0;
		if (!current->Status || (centerComparison && !next->Status)) lostWinner = true;
		return (better || !current->Status) && next->Status ? next : current;
	};
	C4Object *best = nullptr;
	VisitLists(objects, [&](const C4ObjectList &list, C4ObjectVisit *marker, bool center_sector)
	{
		if (!marker && IsImpossible()) return true;
		// Preserve the comparison order for script sorts. Center searches pick
		// a winner per sector. Overlapping shape lists share one running best.
		C4Object *candidate = center_sector ? nullptr : best;
		for (auto *obj : list)
		{
			// Both predicates and comparisons can remove the object.
			if (!Matches(obj, marker) || !obj->Status) continue;
			if (!pSort)
			{
				best = obj;
				return false;
			}
			if (track) matches.push_back(obj);
			candidate = prefer(candidate, obj);
		}
		best = center_sector ? prefer(best, candidate, true) : candidate;
		return true;
	});
	// Only a deleted winner invalidates earlier comparisons. In that case
	// rank the survivors once using the same cached keys as FindObjects.
	if (track && (lostWinner || (best && !best->Status)))
	{
		C4ValueArray survivors(static_cast<int32_t>(matches.size()));
		int32_t size = 0;
		for (auto *obj : matches)
			if (obj->Status) survivors[size++] = C4VObj(obj);
		if (!size) return nullptr;
		if (size == 1) return survivors[0].getObj();
		survivors.SetSize(size);
		pSort->SortObjects(&survivors);
		CheckObjectStatus(&survivors);
		return survivors.GetSize() ? survivors[0].getObj() : nullptr;
	}
	return best && best->Status ? best : nullptr;
}

C4ValueArray *C4FindObject::FindMany(C4GameObjects &objects)
{
	if (IsImpossible()) return new C4ValueArray();

	auto results = std::make_unique<C4ValueArray>(32);
	int32_t size = 0;
	VisitLists(objects, [&](const C4ObjectList &list, C4ObjectVisit *marker, bool)
	{
		for (auto *obj : list)
		{
			if (!Matches(obj, marker) || !obj->Status) continue;
			if (size >= results->GetSize()) results->SetSize(size * 2);
			(*results)[size++] = C4VObj(obj);
		}
		return true;
	});
	results->SetSize(size);
	CheckObjectStatus(results.get());
	if (pSort)
	{
		pSort->SortObjects(results.get());
		CheckObjectStatus(results.get());
	}
	return results.release();
}

void C4FindObject::CheckObjectStatus(C4ValueArray *pArray)
{
	// ClearRefs turns an earlier match into nil when a callback removes it.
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

C4FindObjectAnd::C4FindObjectAnd(const C4Landscape &land, std::vector<std::unique_ptr<C4FindObject>> conds)
		: iCnt(conds.size()), ppConds(std::move(conds)), fUseShapes(false), fHasBounds(false)
{
	for (const auto &cond : ppConds) callsScript |= cond->callsScript;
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
			else if (!land.Wraps() && fUseShapes == ppConds[i]->UseShapes())
				Bounds.Intersect(*pChildBounds);
			// simply use a larger rect than strictly necessary,
			// the objects will be filtered out later
		}
	}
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
	for (const auto &cond : ppConds) callsScript |= cond->callsScript;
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

bool C4FindObjectOr::Check(C4Object *pObj)
{
	for (int32_t i = 0; i < iCnt; i++)
		if (ppConds[i]->Check(pObj))
			return true;
	return false;
}

bool C4FindObjectOr::IsEnsured()
{
	// An always-true alternative must not suppress earlier script callbacks,
	// including when an enclosing AND filters redundant conditions.
	if (callsScript) return false;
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
	return pObj->Shape.Contains(land.XAxis.Delta(pObj->GetX(), bounds.x), land.YAxis.Delta(pObj->GetY(), bounds.y));
}

bool C4FindObjectAtRect::Check(C4Object *pObj)
{
	C4Rect rcShapeBounds = pObj->Shape;
	rcShapeBounds.x += pObj->GetX(); rcShapeBounds.y += pObj->GetY();
	land.Nearest(bounds.x + (bounds.Wdt - rcShapeBounds.Wdt) / 2,
	             bounds.y + (bounds.Hgt - rcShapeBounds.Hgt) / 2, rcShapeBounds.x, rcShapeBounds.y);
	return !!rcShapeBounds.Overlap(bounds);
}

bool C4FindObjectOnLine::Check(C4Object *pObj)
{
	int32_t ox = pObj->GetX(), oy = pObj->GetY();
	land.Nearest((x + x2) / 2, (y + y2) / 2, ox, oy);
	return pObj->Shape.IntersectsLine(x - ox, y - oy, x2 - ox, y2 - oy);
}

bool C4FindObjectDistance::Check(C4Object *pObj)
{
	const int dx = land.XAxis.Delta(x, pObj->GetX()), dy = land.YAxis.Delta(y, pObj->GetY());
	return int64_t(dx) * dx + int64_t(dy) * dy <= r2;
}

bool C4FindObjectCone::Check(C4Object *pObj)
{
	const int dx = land.XAxis.Delta(x, pObj->GetX()), dy = land.YAxis.Delta(y, pObj->GetY());
	bool in_circle = int64_t(dx) * dx + int64_t(dy) * dy <= r2;
	int32_t obj_angle = Angle(0, 0, dx, dy, prec_angle);
	bool in_cone = Inside(obj_angle, cone_angle - cone_width, cone_angle + cone_width) ||
		Inside(obj_angle - 360 * prec_angle, cone_angle - cone_width, cone_angle + cone_width) ||
		Inside(obj_angle + 360 * prec_angle, cone_angle - cone_width, cone_angle + cone_width);
	return in_circle && in_cone;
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
	return iOwner != NO_OWNER && !players.Valid(iOwner);
}

bool C4FindObjectController::Check(C4Object *pObj)
{
	return pObj->Controller == controller;
}

bool C4FindObjectController::IsImpossible()
{
	return controller != NO_OWNER && !players.Valid(controller);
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

std::unique_ptr<C4SortObject> C4SortObject::CreateByValue(const C4Landscape &land, const C4Value &DataVal, const C4Object *context)
{
	// Must be an array
	const C4ValueArray *pArray = C4Value(DataVal).getArray();
	if (!pArray) return nullptr;
	const C4ValueArray &Data = *pArray;
	int32_t iType = Data[0].getInt();
	return CreateByValue(land, iType, Data, context);
}

std::unique_ptr<C4SortObject> C4SortObject::CreateByValue(const C4Landscape &land, int32_t iType, const C4ValueArray &Data, const C4Object *context)
{
	switch (iType)
	{
	case  C4SO_Reverse:
	{
		// create child sort
		std::unique_ptr<C4SortObject> pChildSort = C4SortObject::CreateByValue(land, Data[1], context);
		if (!pChildSort) return nullptr;
		// wrap
		return std::make_unique<C4SortObjectReverse>(std::move(pChildSort));
	}

	case C4SO_Multiple:
	{
		// Trivial case (one sort)
		if (Data.GetSize() == 2)
		{
			return C4SortObject::CreateByValue(land, Data[1], context);
		}
		// Create all children, keeping only real entries
		std::vector<std::unique_ptr<C4SortObject>> ppSorts;
		for (int32_t i = 0; i < Data.GetSize() - 1; i++)
		{
			if (std::unique_ptr<C4SortObject> pSort = C4SortObject::CreateByValue(land, Data[i+1], context))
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
		return std::make_unique<C4SortObjectDistance>(land, x, y);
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
	{
		// An earlier key callback may already have removed this entry.
		auto *obj = pObjs->GetItem(i).getObj();
		pVals[i] = obj && obj->Status ? CompareGetValue(obj) : 0;
	}
	// Okay
	return true;
}

int32_t C4SortObjectByValue::Compare(C4Object *pObj1, C4Object *pObj2)
{
	// this is rather slow, should only be called in special cases

	// make sure to hardcode the call order, as it might lead to desyncs otherwise [Icewing]
	int32_t iValue1 = CompareGetValue(pObj1);
	if (!pObj1->Status || !pObj2->Status) return 0;
	int32_t iValue2 = CompareGetValue(pObj2);
	return (iValue2 > iValue1) - (iValue2 < iValue1);
}

int32_t C4SortObjectByValue::CompareCache(int32_t iObj1, int32_t iObj2, C4Object *pObj1, C4Object *pObj2)
{
	assert(!pVals.empty()); assert(iObj1 >= 0 && iObj1 < iSize); assert(iObj2 >= 0 && iObj2 < iSize);
	return (pVals[iObj2] > pVals[iObj1]) - (pVals[iObj2] < pVals[iObj1]);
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
		if ((iCmp = ppSorts[i]->Compare(pObj1, pObj2)) || !pObj1->Status || !pObj2->Status)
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
