/*
 * OpenClonk, http://www.openclonk.org
 *
 * Copyright (c) 2005-2009, Armin Burgmeier
 * Copyright (c) 2013-2026, The OpenClonk Team and contributors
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

#ifndef INC_MAPE_DISK_VIEW_H
#define INC_MAPE_DISK_VIEW_H

#include <QTreeWidget>

#include <memory>
#include <unordered_map>

class C4Group;

class MapeDiskView : public QTreeWidget
{
	Q_OBJECT

public:
	explicit MapeDiskView(QWidget *parent = nullptr);
	~MapeDiskView() override;

	bool extendToPath(const QString &filepath, QString *errorOut = nullptr);

signals:
	void materialGroupActivated(C4Group *materialGroup, C4Group *overloadGroup, C4Group *rootGroup, const QString &materialPath);
	void errorOccurred(const QString &message);

private slots:
	void onItemExpanded(QTreeWidgetItem *item);
	void onItemDoubleClicked(QTreeWidgetItem *item, int column);

private:
	void populateRoot();
	bool loadChildren(QTreeWidgetItem *item, QString *errorOut);
	C4Group *ensureGroupOpen(QTreeWidgetItem *item, QString *errorOut);
	void activateMaterialItem(QTreeWidgetItem *item);
	QString buildItemPath(QTreeWidgetItem *item) const;
	QIcon iconForName(const QString &name, bool isDrive) const;
	QTreeWidgetItem *findChildCaseInsensitive(QTreeWidgetItem *parent, const QString &name) const;

	std::unique_ptr<C4Group> rootGroup_;
	std::unordered_map<QTreeWidgetItem *, std::unique_ptr<C4Group>> openGroups_;
};

#endif // INC_MAPE_DISK_VIEW_H
