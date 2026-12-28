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

#ifndef INC_C4ConsoleQtObjectListViewer
#define INC_C4ConsoleQtObjectListViewer
#ifdef WITH_QT_EDITOR

#include "C4Include.h" // needed for automoc
#include "editor/C4ConsoleGUI.h" // for OpenGL
#include "script/C4Value.h"
#include "editor/C4ConsoleQt.h"

#include <unordered_map>

// Prop list view implemented as a model view
class C4ConsoleQtObjectListModel : public QAbstractItemModel
{
	Q_OBJECT

	// The view needs a consistent tree while the game changes. So this is a copy of the object lists as of the last refresh.
	struct Node
	{
		C4Value item; // cleared automatically when the object is removed
		int32_t parent{0}, first_child{0}, child_count{0};
	};
	std::vector<Node> nodes; // position is the internal ID of the model index
	std::unordered_map<C4PropList *, int32_t> node_ids; // positions in nodes by object
	bool is_outdated{true};
	QBrush clr_deleted, clr_effect;

	// nodes for the invisible root and static proplists
	enum
	{
		NODE_Root = 0, // an invalid model index has this ID
		NODE_Global = 1,
		NODE_Scenario = 2,
		NODE_Objects = 3
	};

	void BuildNodes();
	QModelIndex GetModelIndexByNode(int32_t id) const;

public:
	C4ConsoleQtObjectListModel();
	~C4ConsoleQtObjectListModel() override;

	// Refresh object list on next redraw
	void Invalidate() { is_outdated = true; }
	void Refresh();

	QModelIndex GetModelIndexByItem(class C4PropList *item) const;
	C4PropList *GetItemByModelIndex(const QModelIndex &index) const;

protected:
	int rowCount(const QModelIndex & parent = QModelIndex()) const override;
	int columnCount(const QModelIndex & parent = QModelIndex()) const override;
	QVariant data(const QModelIndex & index, int role = Qt::DisplayRole) const override;
	QModelIndex index(int row, int column, const QModelIndex &parent) const override;
	QModelIndex parent(const QModelIndex &index) const override;
};

#endif // WITH_QT_EDITOR
#endif // INC_C4ConsoleQtObjectListViewer
