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

#include "C4Include.h"
#include "lib/StdCompiler.h"
#include "object/C4ObjectPtr.h"

#include "object/C4GameObjects.h"
#include "object/C4Object.h"

#include <limits>

const C4ObjectPtr C4ObjectPtr::Null(nullptr);

namespace
{
int32_t CompileObjectNumber(StdCompiler *compiler, C4Object *object, int32_t pending = 0)
{
	int32_t number = object ? object->Number : pending;
	compiler->Value(number);
	return number;
}

C4Object *ResolveObjectNumber(const C4GameObjects &objects, int32_t number)
{
	assert(number < std::numeric_limits<int32_t>::max());
	return objects.ObjectPointer(number);
}
}

void C4ObjectPtr::Set(C4Object *object)
{
	data.ptr = object;
	// Copies already point to a marked object. Never clear this hint on
	// reassignment, since other references may still exist.
	if (object) object->mayHaveDirectReferences = true;
}

void C4ObjectPtr::CompileFunc(StdCompiler* pComp)
{
	// Pointer needs to be denumerated when decompiling
	assert(fDenumerated);

	const auto nptr = CompileObjectNumber(pComp, pComp->isDeserializer() ? nullptr : data.ptr);
	if (pComp->isDeserializer())
	{
		data.nptr = nptr;
#ifndef NDEBUG
		// After having read a value the pointer is enumerated
		fDenumerated = false;
#endif
	}
}

void C4ObjectPtr::DenumeratePointers(const C4GameObjects &objects)
{
	assert(!fDenumerated || !data.ptr);

	Set(ResolveObjectNumber(objects, static_cast<int32_t>(data.nptr)));

#ifndef NDEBUG
	fDenumerated = true;
#endif
}

C4ObjectRef &C4ObjectRef::operator=(C4Object *object)
{
	handle = object ? object->GetHandle() : C4ObjectHandle{};
	pendingNumber = 0;
	return *this;
}

void C4ObjectRef::CompileFunc(StdCompiler *compiler)
{
	// Preserve the saved number even if the object list is still loading.
	const auto number = CompileObjectNumber(compiler, compiler->isDeserializer() ? nullptr : handle.Get(), pendingNumber);
	if (compiler->isDeserializer())
	{
		handle = {};
		pendingNumber = number;
	}
}

void C4ObjectRef::DenumeratePointers(const C4GameObjects &objects)
{
	if (pendingNumber) *this = ResolveObjectNumber(objects, pendingNumber);
}
