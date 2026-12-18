/*
* OpenClonk, http://www.openclonk.org
*
* Copyright (c) 2001-2009, RedWolf Design GmbH, http://www.clonk.de/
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

#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

class C4Def;
class C4DefList;

// Nodes borrow definitions until the next registry change. Rebuild on reload.
struct C4EditorDefinitionNode
{
	std::vector<std::unique_ptr<C4EditorDefinitionNode>> items;
	C4Def *def = nullptr;
	std::string name, filename, group_path;
	int32_t idx = 0;
	C4EditorDefinitionNode *parent = nullptr;

	static std::unique_ptr<C4EditorDefinitionNode> Build(const C4DefList &definitions);
	C4EditorDefinitionNode *Find(const C4Def *definition);

	template<typename Visitor>
	void ForEachDefinition(const Visitor &visit) const
	{
		if (def) visit(*this);
		for (const auto &child : items) child->ForEachDefinition(visit);
	}

private:
	void SortAndIndex(const std::string &path);
};
