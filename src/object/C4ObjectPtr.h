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

/* A convenient way to (de)serialize object pointers */

#ifndef INC_C4ObjectPtr
#define INC_C4ObjectPtr

class C4GameObjects;

#include "object/C4ObjectHandle.h"

// An enumerable C4Object pointer
class C4ObjectPtr
{
public:
	// For use with mkNamingAdapt because simply 0 becomes 0 (the int)
	// which makes correct template deduction fail. This constant is a
	// denumerated null pointer which can be repeatedly denumerated.
	static const C4ObjectPtr Null;

	C4ObjectPtr() = default;

	C4ObjectPtr(C4Object *object) { Set(object); }

	void CompileFunc(StdCompiler* pComp);
	void DenumeratePointers(const C4GameObjects &objects);

	bool operator!() const { assert(fDenumerated); return !data.ptr; }
	bool operator==(C4Object* other) const { assert(fDenumerated); return data.ptr == other; }
	bool operator==(const C4ObjectPtr& other) const { assert(fDenumerated == other.fDenumerated); return data.ptr == other.data.ptr; }
	bool operator!=(C4Object* other) const { assert(fDenumerated); return data.ptr != other; }
	bool operator!=(const C4ObjectPtr& other) const { assert(fDenumerated == other.fDenumerated); return data.ptr != other.data.ptr; }

	C4ObjectPtr operator=(C4Object* object)
	{
#ifndef NDEBUG
		fDenumerated = true;
#endif
		Set(object);
		return *this;
	}

	C4Object& operator*() const { assert(fDenumerated); return *data.ptr; }
	C4Object* operator->() const { assert(fDenumerated); return data.ptr; }
	operator C4Object*() const { assert(fDenumerated); return data.ptr; }

private:
	void Set(C4Object *object);
#ifndef NDEBUG
	bool fDenumerated{true};
#endif

	union
	{
		C4Object* ptr{nullptr};
		intptr_t nptr; // needs to have same size as ptr for operator== to work when enumerated
	} data;
};

// A non-owning runtime handle with the same numbered savegame representation
// as C4ObjectPtr. Resolve only after the object list has been loaded.
class C4ObjectRef
{
	C4ObjectHandle handle;
	int32_t pendingNumber{0};

public:
	C4ObjectRef() = default;
	explicit C4ObjectRef(C4Object *object) { *this = object; }
	C4ObjectRef &operator=(C4Object *object);
	C4Object *Get() const { assert(!pendingNumber); return handle.Get(); }
	C4Object *operator->() const { return Get(); }
	operator C4Object *() const { return Get(); }
	void CompileFunc(StdCompiler *compiler);
	void DenumeratePointers(const C4GameObjects &objects);
};

#endif
