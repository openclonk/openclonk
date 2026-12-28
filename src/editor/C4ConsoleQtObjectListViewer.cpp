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

/* Proplist table view */

#include "C4Include.h"
#include "game/C4Application.h"
#include "game/C4Game.h"
#include "script/C4Value.h"
#include "object/C4Def.h"
#include "object/C4Object.h"
#include "object/C4GameObjects.h"
#include "editor/C4ConsoleQtObjectListViewer.h"
#include "editor/C4Console.h"
#include "editor/C4EditCursor.h"
#include "script/C4Effect.h"
#include "object/C4GameObjects.h"


C4ConsoleQtObjectListModel::C4ConsoleQtObjectListModel()
{
	// default font colors
	clr_deleted.setColor(QApplication::palette().color(QPalette::Mid));
	clr_effect.setColor(QApplication::palette().color(QPalette::Dark));
	BuildNodes();
	// install self for callbacks from ObjectListDlg
	C4Application::Instance().Console.ObjectListDlg.SetModel(this);
}

C4ConsoleQtObjectListModel::~C4ConsoleQtObjectListModel()
{
	C4Application::Instance().Console.ObjectListDlg.SetModel(nullptr);
}

void C4ConsoleQtObjectListModel::BuildNodes()
{
	// Collect nodes level by level, so the children of a node are always consecutive
	nodes.clear();
	node_ids.clear();
	nodes.push_back({});
	auto add_node = [this](int32_t parent, C4Object *obj)
	{
		if (obj) node_ids[obj] = nodes.size();
		nodes.push_back({ C4VObj(obj), parent });
		++nodes[parent].child_count;
	};
	// Static entries. Their items are looked up when needed.
	nodes[NODE_Root].first_child = nodes.size();
	add_node(NODE_Root, nullptr);
	add_node(NODE_Root, nullptr);
	// Main object list after the static entries
	for (C4Object *obj : C4Game::Active().Objects)
		if (obj && obj->Status && !obj->Contained)
			add_node(NODE_Root, obj);
	// Contained objects. The list grows while it is processed.
	for (size_t i = NODE_Objects; i < nodes.size(); ++i)
	{
		nodes[i].first_child = nodes.size();
		for (C4Object *contents : nodes[i].item.getObj()->Contents)
			if (contents && contents->Status)
				add_node(i, contents);
	}
}

void C4ConsoleQtObjectListModel::Refresh()
{
	if (!is_outdated) return;
	is_outdated = false;
	emit layoutAboutToBeChanged();
	// Remember items by value: They are cleared if the object is gone, even if a new object got the same address
	QModelIndexList old_indices = persistentIndexList(), new_indices;
	std::vector<C4Value> items;
	items.reserve(old_indices.size());
	for (const QModelIndex &idx : old_indices)
		items.push_back(nodes[idx.internalId()].item);
	BuildNodes();
	for (size_t i = 0; i < items.size(); ++i)
	{
		bool is_static = old_indices[i].internalId() < NODE_Objects;
		new_indices.append(is_static ? old_indices[i] : GetModelIndexByItem(items[i].getPropList()));
	}
	changePersistentIndexList(old_indices, new_indices);
	emit layoutChanged();
	// Names may have changed, too
	emit dataChanged(index(0, 0, QModelIndex()), index(rowCount() - 1, columnCount() - 1, QModelIndex()));
}

int C4ConsoleQtObjectListModel::rowCount(const QModelIndex & parent) const
{
	return nodes[parent.internalId()].child_count;
}

int C4ConsoleQtObjectListModel::columnCount(const QModelIndex & parent) const
{
	return 1; // Name only
}

QVariant C4ConsoleQtObjectListModel::data(const QModelIndex & index, int role) const
{
	C4PropList *data = GetItemByModelIndex(index);
	if (role == Qt::DisplayRole)
	{
		// Deleted proplist?
		if (!data) return QString("<deleted>");
		// Prefer own name
		const char *name = data->GetName();
		if (name && *name) return QString(name);
		// If no name is set, fall back to definition name for objects
		C4Object *obj = data->GetObject();
		if (obj) return QString(obj->Def->id.ToString());
	}
	else if (role == Qt::ForegroundRole)
	{
		// Deleted proplist?
		if (!data) return QVariant(clr_deleted);
		// Object?
		C4Object *obj = data->GetObject();
		if (obj) return QVariant(); // default
		// Effect
		return QVariant(clr_effect);
	}
	// Nothing to show
	return QVariant();
}

QModelIndex C4ConsoleQtObjectListModel::index(int row, int column, const QModelIndex &parent) const
{
	// Current index out of range?
	if (row < 0 || column != 0 || row >= rowCount(parent)) return QModelIndex();
	return createIndex(row, column, static_cast<quintptr>(nodes[parent.internalId()].first_child + row));
}

QModelIndex C4ConsoleQtObjectListModel::parent(const QModelIndex &index) const
{
	if (!index.isValid()) return QModelIndex();
	return GetModelIndexByNode(nodes[index.internalId()].parent);
}

QModelIndex C4ConsoleQtObjectListModel::GetModelIndexByNode(int32_t id) const
{
	if (id == NODE_Root) return QModelIndex();
	return createIndex(id - nodes[nodes[id].parent].first_child, 0, static_cast<quintptr>(id));
}

QModelIndex C4ConsoleQtObjectListModel::GetModelIndexByItem(C4PropList *item) const
{
	// No position for invalid items
	if (!item) return QModelIndex();
	if (item == &C4AulScriptEngine::Active()) return GetModelIndexByNode(NODE_Global);
	if (item == C4AulScriptEngine::Active().GameScript.ScenPropList.getPropList()) return GetModelIndexByNode(NODE_Scenario);
	auto iter = node_ids.find(item);
	// Entries of deleted objects remain until the next refresh. A new object may have the same address.
	if (iter == node_ids.end() || nodes[iter->second].item.getPropList() != item) return QModelIndex();
	return GetModelIndexByNode(iter->second);
}

C4PropList *C4ConsoleQtObjectListModel::GetItemByModelIndex(const QModelIndex &index) const
{
	// Get proplist from model index. Null for objects deleted since the last refresh.
	if (!index.isValid()) return nullptr;
	switch (index.internalId())
	{
	case NODE_Global: return &C4AulScriptEngine::Active();
	case NODE_Scenario: return C4AulScriptEngine::Active().GameScript.ScenPropList.getPropList(); // null before the scenario is loaded
	default: return nodes[index.internalId()].item.getPropList();
	}
}
