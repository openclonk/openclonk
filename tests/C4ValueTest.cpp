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
