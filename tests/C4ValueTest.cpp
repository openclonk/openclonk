/*
 * OpenClonk, http://www.openclonk.org
 *
 * Copyright (c) 2013, The OpenClonk Team and contributors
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

#include <C4Include.h>
#include "script/C4Value.h"

#include <gtest/gtest.h>

static_assert(sizeof(C4Value) == 2 * sizeof(void *));

TEST(C4ValueTest, SanityTests)
{
	const int a = 123456;
	// two C4Values constructed with same parameter are equal
	EXPECT_TRUE(C4Value(a) == C4Value(a));
	EXPECT_EQ(C4Value(a), C4Value(a));
	EXPECT_FALSE(C4Value(a) != C4Value(a));
	const int b = 654321;
	EXPECT_FALSE(C4Value(a) == C4Value(b));
	EXPECT_TRUE(C4Value(42));
	EXPECT_FALSE(C4Value(0));
	EXPECT_TRUE(C4Value(true));
	EXPECT_FALSE(C4Value(false));
}

TEST(C4ValueTest, EqualPayloadDoesNotPreventTypeChange)
{
	C4Value value;
	value.SetObjectEnum(42);
	value.SetInt(42);
	EXPECT_TRUE(value.IsIdenticalTo(C4VInt(42)));
}

TEST(C4ValueTest, PropListReferencesSurviveRelocationAndReassignment)
{
	C4StringTable strings;
	struct Host : C4PropList
	{
		using C4PropList::ClearRefs;
	};
	Host first;
	std::vector<C4Value> values;
	{
		Host second;
		for (int i = 0; i < 100; ++i)
			values.emplace_back(static_cast<C4PropList *>(&first));

		// Remove non-tail entries, then reassign some of the relocated entries.
		for (int i = 0; i < 100; i += 2)
			values[i].SetPropList(&second);
		for (int i = 99; i >= 0; i -= 3)
			values[i].Set0();
		const auto &alias = values[1];
		values[1] = alias;
		EXPECT_EQ(&first, values[1].getPropList());
		C4Value moved(std::move(values[1]));
		EXPECT_EQ(C4VNull, values[1]);
		EXPECT_EQ(&first, moved.getPropList());
		values[1] = moved;
		first.ClearRefs();
		EXPECT_EQ(C4VNull, moved);
		for (int i = 0; i < 100; ++i)
			EXPECT_EQ(i % 2 == 0 && i % 3 != 0 ? &second : nullptr, values[i].getPropList());
	}
	for (const auto &value : values)
		EXPECT_EQ(C4VNull, value);
}

TEST(C4ValueTest, ReplaceArrayWithItsOnlyPropListReference)
{
	C4StringTable strings;
	const auto before = C4PropListScript::GetInstanceCount();
	C4Value value(new C4ValueArray(1));
	value.getArray()->SetItem(0, C4Value(C4PropList::New()));
	// Destroying the array removes the old slot and moves the new reference into it.
	value = value.getArray()->GetItem(0);
	EXPECT_EQ(C4V_PropList, value.GetType());
	EXPECT_EQ(before + 1, C4PropListScript::GetInstanceCount());
	value.Set0();
	EXPECT_EQ(before, C4PropListScript::GetInstanceCount());
}

TEST(C4ValueTest, ToJSON)
{
	C4StringTable Strings;
	// can't use raw strings that contains \" because MSVC 2015's preprocessor fails on those

	// simple values
	EXPECT_EQ(C4Value(42).ToJSON(), "42");
	EXPECT_EQ(C4Value(-42).ToJSON(), "-42");
	EXPECT_EQ(C4Value("foobar").ToJSON(), R"#("foobar")#");
	EXPECT_EQ(C4Value("es\"caping").ToJSON(), "\"es\\\"caping\"");
	EXPECT_EQ(C4Value("es\\caping").ToJSON(), R"#("es\\caping")#");
	EXPECT_EQ(C4Value("new\nline").ToJSON(), R"#("new\nline")#");
	EXPECT_EQ(C4Value(true).ToJSON(), R"#(true)#");
	EXPECT_EQ(C4Value(false).ToJSON(), R"#(false)#");
	EXPECT_EQ(C4Value().ToJSON(), R"#(null)#");

	// proplists
	{
		auto proplist = C4PropList::NewStatic(nullptr, nullptr, nullptr);
		proplist->SetProperty(P_Options, C4Value("options"));
		proplist->SetProperty(P_Min, C4Value(13));
		auto nested = C4PropList::NewStatic(nullptr, nullptr, nullptr);
		nested->SetProperty(P_Description, C4Value(true));
		proplist->SetProperty(P_Storage, C4Value(nested));
		EXPECT_EQ(C4Value(proplist).ToJSON(), R"#({"Min":13,"Options":"options","Storage":{"Description":true}})#");
	}

	{
		auto crazy_key = C4PropList::NewStatic(nullptr, nullptr, nullptr);
		auto key = Strings.RegString("foo\"bar");
		crazy_key->SetPropertyByS(key, C4Value(42));
		EXPECT_EQ(C4Value(crazy_key).ToJSON(), "{\"foo\\\"bar\":42}");
	}

	// arrays
	{
		auto array = new C4ValueArray(3);
		array->SetItem(0, C4Value(1));
		array->SetItem(1, C4Value(2));
		array->SetItem(2, C4Value(3));
		EXPECT_EQ(C4Value(array).ToJSON(), R"#([1,2,3])#");
	}

	{
		auto proplist = C4PropList::NewStatic(nullptr, nullptr, nullptr);
		proplist->SetProperty(P_Options, C4Value(123));
		auto array = new C4ValueArray(1);
		array->SetItem(0, C4Value(proplist));
		EXPECT_EQ(C4Value(array).ToJSON(), R"#([{"Options":123}])#");
	}
}

TEST(C4ValueTest, GetSortedLocalPropertiesIgnoreOverridden)
{
	C4StringTable Strings;
	auto k_alpha = Strings.RegString("alpha");
	auto k_beta = Strings.RegString("beta");
	auto k_gamma = Strings.RegString("gamma");
	auto k_other = Strings.RegString("other");

	C4Value base_val(C4PropList::New());
	C4PropList *base = base_val.getPropList();
	base->SetPropertyByS(k_alpha, C4Value(1));
	base->SetPropertyByS(k_beta, C4Value(2));
	base->SetPropertyByS(k_gamma, C4Value(3));
	base->SetPropertyByS(k_other, C4Value(4));

	C4Value child_val(C4PropList::New(base));
	C4PropList *child = child_val.getPropList();
	child->SetPropertyByS(k_beta, C4Value(20));

	C4Value grandchild_val(C4PropList::New(child));
	C4PropList *grandchild = grandchild_val.getPropList();
	grandchild->SetPropertyByS(k_alpha, C4Value(100));

	auto to_names = [](const std::vector<C4String *> &props) {
		std::vector<std::string> names;
		names.reserve(props.size());
		for (C4String *s : props) names.push_back(s->GetData());
		return names;
	};

	// Without ignore_overridden (or when equal to this), all local properties are returned sorted.
	EXPECT_EQ(to_names(base->GetSortedLocalProperties(nullptr, nullptr)),
		(std::vector<std::string>{"alpha", "beta", "gamma", "other"}));
	EXPECT_EQ(to_names(base->GetSortedLocalProperties(nullptr, base)),
		(std::vector<std::string>{"alpha", "beta", "gamma", "other"}));

	// Direct child overrides only "beta"; remaining properties must still be returned.
	EXPECT_EQ(to_names(base->GetSortedLocalProperties(nullptr, child)),
		(std::vector<std::string>{"alpha", "gamma", "other"}));

	// Multi-level prototype chain: grandchild overrides "alpha", child overrides "beta".
	EXPECT_EQ(to_names(base->GetSortedLocalProperties(nullptr, grandchild)),
		(std::vector<std::string>{"gamma", "other"}));

	// Prefix filtering combined with override exclusion.
	EXPECT_EQ(to_names(base->GetSortedLocalProperties("g", grandchild)),
		(std::vector<std::string>{"gamma"}));
	EXPECT_EQ(to_names(base->GetSortedLocalProperties("a", grandchild)),
		(std::vector<std::string>{}));
}

TEST(C4ValueTest, CycleCollectionPropListAndArray)
{
	C4StringTable Strings;
	// Start from a clean baseline
	C4PropListScript::CollectCycles();
	const size_t base_pl = C4PropListScript::GetInstanceCount();
	const size_t base_arr = C4ValueArray::GetInstanceCount();

	C4RefCntPointer<C4String> k_self = Strings.RegString("self");
	C4RefCntPointer<C4String> k_other = Strings.RegString("other");
	C4RefCntPointer<C4String> k_arr = Strings.RegString("arr");

	// 1. Self-referencing proplist cycle
	{
		C4Value a(C4PropList::New());
		a.getPropList()->SetPropertyByS(k_self, a);
		EXPECT_EQ(C4PropListScript::GetInstanceCount(), base_pl + 1);
		// Still reachable from local variable 'a': must NOT be collected
		EXPECT_EQ(C4PropListScript::CollectCycles(), 0u);
		EXPECT_EQ(C4PropListScript::GetInstanceCount(), base_pl + 1);
	}
	// 'a' is now out of scope; cycle keeps it alive until CollectCycles()
	EXPECT_EQ(C4PropListScript::GetInstanceCount(), base_pl + 1);
	EXPECT_EQ(C4PropListScript::CollectCycles(), 1u);
	EXPECT_EQ(C4PropListScript::GetInstanceCount(), base_pl);

	// 2. Mutual proplist cycle (A <-> B)
	{
		C4Value a(C4PropList::New());
		C4Value b(C4PropList::New());
		a.getPropList()->SetPropertyByS(k_other, b);
		b.getPropList()->SetPropertyByS(k_other, a);
	}
	EXPECT_EQ(C4PropListScript::GetInstanceCount(), base_pl + 2);
	EXPECT_EQ(C4PropListScript::CollectCycles(), 2u);
	EXPECT_EQ(C4PropListScript::GetInstanceCount(), base_pl);

	// 3. Self-referencing array cycle
	{
		C4Value arr(new C4ValueArray(1));
		arr.getArray()->SetItem(0, arr);
		EXPECT_EQ(C4ValueArray::GetInstanceCount(), base_arr + 1);
		EXPECT_EQ(C4PropListScript::CollectCycles(), 0u);
	}
	EXPECT_EQ(C4ValueArray::GetInstanceCount(), base_arr + 1);
	EXPECT_EQ(C4PropListScript::CollectCycles(), 1u);
	EXPECT_EQ(C4ValueArray::GetInstanceCount(), base_arr);

	// 4. Mixed proplist + array + prototype cycle reachable from a live root
	{
		C4Value root(C4PropList::New());
		{
			C4Value p1(C4PropList::New());
			C4Value p2(C4PropList::New(p1.getPropList()));
			C4Value arr(new C4ValueArray(1));
			p1.getPropList()->SetPropertyByS(k_arr, arr);
			arr.getArray()->SetItem(0, p2);
			root.getPropList()->SetPropertyByS(k_other, p1);
		}
		// Entire cycle is reachable from 'root': nothing collected
		EXPECT_EQ(C4PropListScript::CollectCycles(), 0u);
		EXPECT_EQ(C4PropListScript::GetInstanceCount(), base_pl + 3);
		EXPECT_EQ(C4ValueArray::GetInstanceCount(), base_arr + 1);

		// Detach cycle from root: p1, p2, and arr become unreachable garbage
		root.getPropList()->ResetProperty(k_other);
		EXPECT_EQ(C4PropListScript::CollectCycles(), 3u);
		EXPECT_EQ(C4PropListScript::GetInstanceCount(), base_pl + 1);
		EXPECT_EQ(C4ValueArray::GetInstanceCount(), base_arr);
	}
	EXPECT_EQ(C4PropListScript::GetInstanceCount(), base_pl);
	EXPECT_EQ(C4ValueArray::GetInstanceCount(), base_arr);
}

TEST(C4ValueTest, GrowAndInsertOverlappingSlice)
{
	C4StringTable strings;
	C4ValueArray array(8);
	for (int i = 0; i < 8; ++i) array.SetItem(i, C4VInt(i));
	array.SetItem(8, array.GetItem(2));
	EXPECT_EQ(C4VInt(2), array.GetItem(8));
	C4Value insertion(new C4ValueArray(1));
	insertion.getArray()->SetItem(0, C4VInt(42));
	array.SetSlice(1, 1, insertion);
	ASSERT_EQ(10, array.GetSize());
	EXPECT_EQ(C4VInt(42), array.GetItem(1));
	for (int i = 2; i < 9; ++i) EXPECT_EQ(C4VInt(i - 1), array.GetItem(i));
	EXPECT_EQ(C4VInt(2), array.GetItem(9));
	array.SetSize(1);
	array.SetSize(10);
	for (int i = 1; i < 10; ++i) EXPECT_EQ(C4VNull, array.GetItem(i));
}

TEST(C4ValueTest, InsertArrayIntoItselfWithSpareCapacity)
{
	C4Value owner(new C4ValueArray(8));
	auto *array = owner.getArray();
	array->SetSize(3);
	for (int i = 0; i < 3; ++i) array->SetItem(i, C4VInt(i));
	array->SetSlice(1, 1, owner);
	ASSERT_EQ(6, array->GetSize());
	const int expected[] = {0, 0, 1, 2, 1, 2};
	for (int i = 0; i < 6; ++i) EXPECT_EQ(C4VInt(expected[i]), array->GetItem(i));
}

TEST(C4ValueTest, MoveAssignmentPreservesReferenceSlots)
{
	C4StringTable strings;
	const auto before = C4PropListScript::GetInstanceCount();
	C4Value value(C4PropList::New());
	auto *original = value.getPropList();
	C4Value alias(value);
	value = std::move(alias);
	EXPECT_EQ(original, value.getPropList());
	EXPECT_EQ(C4VNull, alias);
	auto &self = value;
	value = std::move(self);
	EXPECT_EQ(original, value.getPropList());
	C4Value container(new C4ValueArray(1));
	(*container.getArray())[0] = std::move(value);
	EXPECT_EQ(C4VNull, value);
	container = std::move((*container.getArray())[0]);
	EXPECT_EQ(original, container.getPropList());
	container.Set0();
	EXPECT_EQ(before, C4PropListScript::GetInstanceCount());
}
