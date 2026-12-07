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

#ifndef INC_C4IDList
#define INC_C4IDList

#include "object/C4Id.h"

#include <utility>
#include <vector>

class C4IDList
{
public:
	C4IDList() = default;
	C4IDList(const C4IDList &rCopy) = default;
	C4IDList(C4IDList &&rMove) noexcept = default;
	C4IDList &operator = (const C4IDList &rCopy) = default;
	C4IDList &operator = (C4IDList &&rMove) noexcept = default;
	~C4IDList() = default;
	bool operator==(const C4IDList& rhs) const { return Entries == rhs.Entries; }
protected:
	std::vector<std::pair<C4ID, int32_t>> Entries;
public:
	// General
	void Default() { Clear(); }
	void Clear() { Entries.clear(); }
	bool IsClear() const { return Entries.empty(); }
	// Access by direct index
	C4ID GetID(size_t index, int32_t *ipCount=nullptr) const;
	int32_t  GetCount(size_t index) const;
	bool SetCount(size_t index, int32_t iCount);
	// Access by ID
	int32_t  GetIDCount(C4ID c_id, int32_t iZeroDefVal=0) const;
	bool SetIDCount(C4ID c_id, int32_t iCount, bool fAddNewID=false);
	bool IncreaseIDCount(C4ID c_id, bool fAddNewID=true, int32_t IncreaseBy=1, bool fRemoveEmpty=false);
	bool DecreaseIDCount(C4ID c_id, bool fRemoveEmptyID=true)
	{ return IncreaseIDCount(c_id, false, -1, fRemoveEmptyID); }
	int32_t  GetNumberOfIDs() const { return static_cast<int32_t>(Entries.size()); }
	int32_t GetIndex(C4ID c_id) const;
	// Access by category-sorted index
	C4ID GetID(C4DefList &rDefs, int32_t dwCategory, int32_t index, int32_t *ipCount=nullptr) const;
	int32_t  GetCount(C4DefList &rDefs, int32_t dwCategory, int32_t index) const;
	bool SetCount(C4DefList &rDefs, int32_t dwCategory, int32_t index, int32_t iCount);
	int32_t  GetNumberOfIDs(C4DefList &rDefs, int32_t dwCategory) const;
	// IDList merge
	bool Add(C4IDList &rList);
	// Aux
	bool ConsolidateValids(C4DefList &rDefs, int32_t dwCategory = 0);
	// Item operation
	bool DeleteItem(size_t iIndex);
	// Graphics
	void Draw(C4Facet &cgo, int32_t iSelection,
	          C4DefList &rDefs, uint32_t dwCategory,
	          bool fCounts=true, int32_t iAlign=0) const;
	// Compiling
	void CompileFunc(StdCompiler *pComp, bool fValues = true);
};

#endif
