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

#include "C4Include.h"
#include "C4ForbidLibraryCompilation.h"
#include "editor/C4EditorDefinitionTree.h"

#include "c4group/C4Components.h"
#include "object/C4Def.h"
#include "object/C4DefList.h"

#include <algorithm>

void C4EditorDefinitionNode::SortAndIndex(const std::string &path)
{
	group_path = path;
	std::sort(items.begin(), items.end(), [](const auto &a, const auto &b) { return a->name < b->name; });
	if (items.empty()) return;
	const auto child_path = !parent ? path : path.empty() ? name : path + "/" + name;
	int32_t row = 0;
	for (const auto &child : items)
	{
		child->idx = row++;
		child->SortAndIndex(child_path);
	}
}

C4EditorDefinitionNode *C4EditorDefinitionNode::Find(const C4Def *definition)
{
	if (!definition) return nullptr;
	if (def == definition) return this;
	for (const auto &child : items)
		if (auto *match = child->Find(definition)) return match;
	return nullptr;
}

std::unique_ptr<C4EditorDefinitionNode> C4EditorDefinitionNode::Build(const C4DefList &definitions)
{
	auto root = std::make_unique<C4EditorDefinitionNode>();
	for (auto *def : definitions.GetAllDefs())
	{
		// Ignore hidden defs
		if (def->HideInCreator) continue;
		// Keep the full prefix for localized titles, including an absolute path's
		// leading separator. Only .ocd folders appear in the creator.
		auto *parent = root.get();
		std::string path = def->Filename;
		ReplaceChar(path, AltDirectorySeparator, DirectorySeparator);
		for (size_t start = 0; ; )
		{
			const auto end = path.find(DirectorySeparator, start);
			const bool leaf = end == std::string::npos;
			auto filename = path.substr(start, end - start);
			if (!leaf) start = end + 1;
			if (!leaf && !WildcardMatch(C4CFN_DefFiles, filename.c_str())) continue;

			const char *extension = GetExtension(filename.c_str());
			if (*extension) filename.resize(extension - 1 - filename.c_str());
			auto &siblings = parent->items;
			auto it = std::find_if(siblings.begin(), siblings.end(),
			                       [&](const auto &node) { return node->filename == filename; });
			if (it == siblings.end())
			{
				auto node = std::make_unique<C4EditorDefinitionNode>();
				node->parent = parent;
				node->filename = filename;
				const char *title = definitions.GetLocalizedGroupFolderName(path.substr(0, end).c_str());
				node->name = title ? title : filename;
				siblings.push_back(std::move(node));
				parent = siblings.back().get();
			}
			else
				parent = it->get();

			if (leaf)
			{
				parent->def = def;
				const char *name = def->GetName();
				if (name && *name) parent->name = name;
				break;
			}
		}
	}
	// Omit the common prefix of folders without a definition of their own.
	while (root->items.size() == 1 && !root->items.front()->def)
	{
		auto child = std::move(root->items.front());
		root = std::move(child);
	}
	root->parent = nullptr;
	root->SortAndIndex({});
	return root;
}
