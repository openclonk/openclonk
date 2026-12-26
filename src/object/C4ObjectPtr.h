/*
 * OpenClonk, http://www.openclonk.org
 *
 * Copyright (c) 2010-2016, The OpenClonk Team and contributors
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

/* A convenient way to (de)serialize object pointers

   Objects, and everything attached to them (action, commands, menu, overlays,
   mesh animations...), must keep pointers to other objects in a C4ObjectPtr.
   It marks its target as PointedTo, and C4Game::ClearObjectPtrs only searches
   the objects for pointers to a removed object that has this mark. */

#ifndef INC_C4ObjectPtr
#define INC_C4ObjectPtr

// An enumerable C4Object pointer
class C4ObjectPtr
{
public:
	// For use with mkNamingAdapt because simply 0 becomes 0 (the int)
	// which makes correct template deduction fail. This constant is a
	// denumerated null pointer which can be repeatedly denumerated.
	static const C4ObjectPtr Null;

	C4ObjectPtr() = default;

	C4ObjectPtr(C4Object* pObj)
#ifndef NDEBUG
			: fDenumerated(true)
#endif
	{
		data.ptr = pObj;
		if (pObj) Mark(pObj);
	}

	// Note that another object may hold a pointer to pObj from now on
	static void Mark(C4Object *pObj);

	void CompileFunc(StdCompiler* pComp);
	void DenumeratePointers();

	bool operator!() const { assert(fDenumerated); return !data.ptr; }
	bool operator==(C4Object* other) const
	{
		assert(fDenumerated);
		assert(!other || other != Unmarked || data.ptr != other); // found a pointer that did not mark its target
		return data.ptr == other;
	}
	bool operator==(const C4ObjectPtr& other) const { assert(fDenumerated == other.fDenumerated); return data.ptr == other.data.ptr; }
	bool operator!=(C4Object* other) const { assert(fDenumerated); return data.ptr != other; }
	bool operator!=(const C4ObjectPtr& other) const { assert(fDenumerated == other.fDenumerated); return data.ptr != other.data.ptr; }

	C4ObjectPtr operator=(C4Object* object)
	{
#ifndef NDEBUG
		fDenumerated = true;
#endif
		data.ptr = object;
		if (object) Mark(object);
		return *this;
	}

	C4Object& operator*() const { assert(fDenumerated); return *data.ptr; }
	C4Object* operator->() const { assert(fDenumerated); return data.ptr; }
	operator C4Object*() const { assert(fDenumerated); return data.ptr; }

#ifndef NDEBUG
	static C4Object *Unmarked; // set while C4Game::ClearObjectPtrs verifies that nothing points to this object
#endif

protected:
#ifndef NDEBUG
	bool fDenumerated{true};
#endif

	union
	{
		C4Object* ptr{nullptr};
		intptr_t nptr; // needs to have same size as ptr for operator== to work when enumerated
	} data;
};

#endif
