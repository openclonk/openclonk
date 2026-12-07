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

/* A static list of strings and integer values, i.e. for material amounts */

#ifndef INC_C4NameList
#define INC_C4NameList

constexpr int C4MaxNameList = 10;

#include "config/C4Constants.h"
#include "lib/C4InputValidation.h"

#include <array>
#include <string>

class C4NameList
{
public:
	std::array<std::string, C4MaxNameList> Name; // cut to C4MaxName characters
	std::array<int32_t, C4MaxNameList> Count{};
public:
	void Clear();
	bool Add(const char *szName, int32_t iCount=0);
	bool Set(const char *szName, int32_t iCount);
public:
	bool IsEmpty() const;
	bool operator==(const C4NameList& rhs) const
	{ return Name == rhs.Name && Count == rhs.Count; }
	void CompileFunc(StdCompiler *pComp, bool fValues = true);
};

#endif
