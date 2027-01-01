/*
 * OpenClonk, http://www.openclonk.org
 *
 * Copyright (c) 2026, The OpenClonk Team and contributors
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
#include "script/C4StringTable.h"
#include "script/C4PropList.h"
#include "script/C4Value.h"
#include "script/C4ValueMap.h"

#include <gtest/gtest.h>

// Name lists change how they search at some length, so go well past that
static const int Count = 100;

static std::string Name(int i) { return "name" + std::to_string(i); }

TEST(C4ValueMapTest, AddingNamesKeepsIndicesAndValues)
{
	C4StringTable strings;
	C4PropList *proplist = C4PropList::New();
	C4ValueMapNames names;
	C4ValueMapData early, late;
	early.SetNameList(&names);
	for (int i = 0; i < Count; ++i)
	{
		EXPECT_EQ(-1, names.GetItemNr(Name(i).c_str()));
		ASSERT_EQ(i, names.AddName(Name(i).c_str()));
		EXPECT_EQ(C4VNull, early[i]);
		early[i] = i % 2 ? C4VInt(i) : C4VPropList(proplist);
		if (i == Count / 2)
			late.SetNameList(&names);
	}
	ASSERT_EQ(Count, names.iSize);
	ASSERT_EQ(Count, late.GetAnzItems());
	for (int i = 0; i < Count; ++i)
	{
		EXPECT_EQ(i, names.GetItemNr(Name(i).c_str()));
		EXPECT_EQ(i, names.AddName(Name(i).c_str()));
		EXPECT_EQ(Name(i), names.GetItemUnsafe(i));
		EXPECT_EQ(i % 2 ? C4VInt(i) : C4VPropList(proplist), early[Name(i).c_str()]);
		EXPECT_EQ(C4VNull, late[i]);
	}
	EXPECT_EQ(Count, names.iSize);
	EXPECT_EQ(-1, names.GetItemNr("name"));
	EXPECT_EQ(-1, names.GetItemNr(nullptr));
}

TEST(C4ValueMapTest, UnnamedAndDuplicateNames)
{
	C4ValueMapNames names;
	std::vector<std::string> array;
	for (int i = 0; i < Count; ++i)
		array.push_back(Name(i % 40));
	names.SetNameArray(array);
	// the first one counts
	EXPECT_EQ(39, names.GetItemNr("name39"));
	// A missing name is never looked up, so it is added each time
	EXPECT_EQ(Count, names.AddName(nullptr));
	EXPECT_EQ(Count + 1, names.AddName(nullptr));
	EXPECT_EQ(Count, names.GetItemNr(""));
}

TEST(C4ValueMapTest, ReplacingAndResettingNames)
{
	C4StringTable strings;
	C4ValueMapNames names;
	C4ValueMapData data;
	data.SetNameList(&names);
	std::vector<std::string> reversed;
	for (int i = 0; i < Count; ++i)
	{
		data[names.AddName(Name(i).c_str())] = C4VInt(i);
		if (i != 7) reversed.insert(reversed.begin(), Name(i));
	}

	C4ValueMapNames copy(names);
	names.SetNameArray(reversed);
	EXPECT_EQ(-1, names.GetItemNr("name7"));
	EXPECT_EQ(7, copy.GetItemNr("name7"));
	EXPECT_EQ(Count - 1, names.AddName("name7"));
	EXPECT_EQ(C4VNull, data["name7"]);
	for (int i = 0; i < Count; ++i)
		if (i != 7)
		{
			EXPECT_EQ(C4VInt(i), data[Name(i).c_str()]);
		}

	// back to a short list
	names.SetNameArray({"name3", "other"});
	EXPECT_EQ(0, names.GetItemNr("name3"));
	EXPECT_EQ(-1, names.GetItemNr("name4"));
	EXPECT_EQ(C4VInt(3), data["name3"]);
	EXPECT_EQ(C4VNull, data["other"]);

	copy.Reset();
	EXPECT_EQ(-1, copy.GetItemNr("name3"));
	EXPECT_EQ(0, copy.AddName("name3"));
}

TEST(C4ValueMapTest, SaveAndLoad)
{
	C4StringTable strings;
	C4ValueMapNames names;
	C4ValueMapData data;
	data.SetNameList(&names);
	for (int i = 0; i < Count; ++i)
		data[names.AddName(Name(i).c_str())] = C4VInt(i);
	C4ValueNumbers numbers;
	const std::string saved = DecompileToBuf<StdCompilerINIWrite>(mkNamingAdapt(mkParAdapt(data, &numbers), "Data"));

	// into its own name list
	C4ValueMapData loaded;
	CompileFromBuf<StdCompilerINIRead>(mkNamingAdapt(mkParAdapt(loaded, &numbers), "Data"), saved);
	EXPECT_EQ(Count, loaded.GetAnzItems());

	// into an existing list with another order and one name more
	C4ValueMapNames other_names;
	C4ValueMapData other;
	other.SetNameList(&other_names);
	other_names.AddName("unsaved");
	for (int i = Count - 1; i >= 0; --i)
		other_names.AddName(Name(i).c_str());
	CompileFromBuf<StdCompilerINIRead>(mkNamingAdapt(mkParAdapt(other, &numbers), "Data"), saved);
	EXPECT_EQ(&other_names, other.pNames);
	EXPECT_EQ(C4VNull, other["unsaved"]);
	for (int i = 0; i < Count; ++i)
	{
		EXPECT_EQ(C4VInt(i), loaded[Name(i).c_str()]);
		EXPECT_EQ(C4VInt(i), other[Name(i).c_str()]);
	}

	// names can still be added after loading
	loaded.pNames->AddName("more");
	loaded["more"] = C4VInt(-1);
	EXPECT_EQ(C4VInt(-1), loaded["more"]);
	EXPECT_EQ(C4VInt(5), loaded["name5"]);
}
