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

/* Definition browser */

#include "C4Include.h"
#include "script/C4Value.h"
#include "object/C4Def.h"
#include "object/C4DefList.h"
#include "editor/C4ConsoleQtDefinitionListViewer.h"
#include "editor/C4Console.h"
#include "editor/C4EditCursor.h"


C4ConsoleQtDefinitionListModel::C4ConsoleQtDefinitionListModel(const C4DefList &definitions)
	: definitions(definitions)
{
	ReInit();
}

C4ConsoleQtDefinitionListModel::~C4ConsoleQtDefinitionListModel() = default;

std::vector<C4Def *> C4ConsoleQtDefinitionListModel::FilterDefinitions(C4String *property) const
{
	return definitions.GetAllDefs(property);
}

void C4ConsoleQtDefinitionListModel::EnsureInit()
{
	if ((!root || root->items.empty()) && !definitions.table.empty()) ReInit();
}

void C4ConsoleQtDefinitionListModel::ReInit()
{
	auto next = DefListNode::Build(definitions);
	next->ForEachDefinition([](const DefListNode &node) { node.def->ConsoleGroupPath = node.group_path; });
	// Keep the old nodes alive until Qt has notified users of the old indexes.
	beginResetModel();
	root = std::move(next);
	endResetModel();
}

void C4ConsoleQtDefinitionListModel::OnItemRemoved(C4Def *)
{
	ReInit();
}

class C4Def *C4ConsoleQtDefinitionListModel::GetDefByModelIndex(const QModelIndex &idx)
{
	DefListNode *node = static_cast<DefListNode *>(idx.internalPointer());
	if (node) return node->def; else return nullptr;
}

int C4ConsoleQtDefinitionListModel::rowCount(const QModelIndex & parent) const
{
	int result = 0;
	DefListNode *parent_node = parent.isValid() ? static_cast<DefListNode *>(parent.internalPointer()) : nullptr;
	if (!parent_node) parent_node = root.get();
	if (parent_node) result = parent_node->items.size();
	return result;
}

int C4ConsoleQtDefinitionListModel::columnCount(const QModelIndex & parent) const
{
	return 1; // Name only
}

QVariant C4ConsoleQtDefinitionListModel::data(const QModelIndex & index, int role) const
{
	// Object list lookup is done in index(). Here we just use the pointer.
	DefListNode *node = static_cast<DefListNode *>(index.internalPointer());
	if (!node) return QVariant();
	if (role == Qt::DisplayRole)
	{
		return QString(node->name.c_str());
	}
	// Nothing to show
	return QVariant();
}

QModelIndex C4ConsoleQtDefinitionListModel::index(int row, int column, const QModelIndex &parent) const
{
	// Current index out of range?
	if (row < 0 || column != 0) return QModelIndex();
	DefListNode *parent_node = parent.isValid() ? static_cast<DefListNode *>(parent.internalPointer()) : nullptr;
	if (!parent_node) parent_node = root.get();
	if (parent_node->items.size() <= static_cast<size_t>(row)) return QModelIndex();
	// Index into tree
	DefListNode *node = parent_node->items[row].get();
	return createIndex(row, column, node);
}

QModelIndex C4ConsoleQtDefinitionListModel::parent(const QModelIndex &index) const
{
	// Find parent through tree
	DefListNode *node = static_cast<DefListNode *>(index.internalPointer());
	if (!node) return QModelIndex();
	DefListNode *parent_node = node->parent;
	if (!parent_node || parent_node == root.get()) return QModelIndex();
	return createIndex(parent_node->idx, index.column(), parent_node);
}

QModelIndex C4ConsoleQtDefinitionListModel::GetModelIndexByItem(C4Def *def) const
{
	auto *node = root->Find(def);
	return node ? createIndex(node->idx, 0, node) : QModelIndex();
}
