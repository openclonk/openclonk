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

// StdUniquePtrAdapt must produce exactly the same data as StdPtrAdapt.

#include <C4Include.h>
#include "lib/StdAdaptors.h"

#include <gtest/gtest.h>

namespace
{
	struct Item
	{
		int32_t Value{0};
		StdCopyStrBuf Name;
		void CompileFunc(StdCompiler *pComp)
		{
			pComp->Value(mkNamingAdapt(Value, "Value", 0));
			pComp->Value(mkNamingAdapt(Name, "Name", ""));
		}
	};

	// Item list as raw owning pointers, like the code before unique_ptr
	struct RawList
	{
		Item *pSingle{nullptr};
		Item **ppList{nullptr}; int32_t iCount{0};
		~RawList()
		{
			delete pSingle;
			for (int32_t i = 0; i < iCount; ++i) delete ppList[i];
			delete [] ppList;
		}
		void CompileFunc(StdCompiler *pComp)
		{
			if (pComp->hasNaming()) // nullable pointers only work with naming
				pComp->Value(mkNamingPtrAdapt(pSingle, "Single"));
			pComp->Value(mkNamingCountAdapt(iCount, "Item"));
			if (pComp->isDeserializer())
			{
				ppList = new Item *[iCount];
				memset(ppList, 0, sizeof(Item *) * iCount);
			}
			if (iCount)
				pComp->Value(mkNamingAdapt(mkArrayAdaptMap(ppList, iCount, mkPtrAdaptNoNull<Item>), "Item"));
		}
	};

	struct UniqueList
	{
		std::unique_ptr<Item> pSingle;
		std::vector<std::unique_ptr<Item>> ppList;
		void CompileFunc(StdCompiler *pComp)
		{
			if (pComp->hasNaming())
				pComp->Value(mkNamingUniquePtrAdapt(pSingle, "Single"));
			int32_t iCount = ppList.size();
			pComp->Value(mkNamingCountAdapt(iCount, "Item"));
			if (pComp->isDeserializer())
			{
				ppList.clear();
				ppList.resize(iCount);
			}
			if (iCount)
				pComp->Value(mkNamingAdapt(mkArrayAdaptMap(ppList.data(), iCount, mkUniquePtrAdaptNoNull<Item>), "Item"));
		}
	};

	Item *MakeItem(int32_t value, const char *name)
	{
		Item *item = new Item;
		item->Value = value;
		item->Name.Copy(name);
		return item;
	}

	void Fill(RawList &raw, UniqueList &unique, bool with_single)
	{
		if (with_single)
		{
			raw.pSingle = MakeItem(7, "single");
			unique.pSingle.reset(MakeItem(7, "single"));
		}
		raw.iCount = 3;
		raw.ppList = new Item *[3];
		for (int32_t i = 0; i < 3; ++i)
		{
			raw.ppList[i] = MakeItem(i * 10, "item");
			unique.ppList.emplace_back(MakeItem(i * 10, "item"));
		}
	}
}

TEST(StdUniquePtrAdaptTest, SameFormatAsPtrAdapt)
{
	for (bool with_single : { false, true })
	{
		RawList raw; UniqueList unique;
		Fill(raw, unique, with_single);

		StdStrBuf raw_ini = DecompileToBuf<StdCompilerINIWrite>(mkNamingAdapt(raw, "List"));
		StdStrBuf unique_ini = DecompileToBuf<StdCompilerINIWrite>(mkNamingAdapt(unique, "List"));
		EXPECT_STREQ(raw_ini.getData(), unique_ini.getData());

		StdBuf raw_bin = DecompileToBuf<StdCompilerBinWrite>(raw);
		StdBuf unique_bin = DecompileToBuf<StdCompilerBinWrite>(unique);
		ASSERT_EQ(raw_bin.getSize(), unique_bin.getSize());
		EXPECT_EQ(0, memcmp(raw_bin.getData(), unique_bin.getData(), raw_bin.getSize()));

		// read back what the raw pointer version wrote
		UniqueList from_ini, from_bin;
		CompileFromBuf<StdCompilerINIRead>(mkNamingAdapt(from_ini, "List"), raw_ini);
		CompileFromBuf<StdCompilerBinRead>(from_bin, raw_bin);
		EXPECT_EQ(with_single, !!from_ini.pSingle);
		if (from_ini.pSingle) EXPECT_EQ(7, from_ini.pSingle->Value);
		for (UniqueList *loaded : { &from_ini, &from_bin })
		{
			ASSERT_EQ(3u, loaded->ppList.size());
			for (int32_t i = 0; i < 3; ++i)
			{
				ASSERT_TRUE(loaded->ppList[i]);
				EXPECT_EQ(i * 10, loaded->ppList[i]->Value);
				EXPECT_STREQ("item", loaded->ppList[i]->Name.getData());
			}
		}
	}
}
