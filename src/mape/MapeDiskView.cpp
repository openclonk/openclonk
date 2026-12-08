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

#include "C4Include.h"
#include "c4group/C4Group.h"
#include "mape/MapeDiskView.h"

#include <QDir>
#include <QFileInfo>
#include <QRegularExpression>
#include <QStyle>

namespace
{
	constexpr int kLoadedRole = Qt::UserRole + 1;
	constexpr int kIsDriveRole = Qt::UserRole + 2;
	constexpr int kDummyRole = Qt::UserRole + 3;

	bool IsMaterialOcg(const QString &name)
	{
		return name.compare(QStringLiteral("Material.ocg"), Qt::CaseInsensitive) == 0;
	}

	bool IsChildGroupOrFolder(C4Group &group, const QString &name)
	{
		const int dot = name.lastIndexOf(QLatin1Char('.'));
		if (dot >= 0)
		{
			const QString ext = name.mid(dot).toLower();
			if (ext == QLatin1String(".ocs") ||
			    ext == QLatin1String(".ocd") ||
			    ext == QLatin1String(".ocf") ||
			    ext == QLatin1String(".ocg"))
			{
				return true;
			}
		}

		if (group.IsPacked())
			return false;

		const QString groupDir = QString::fromLocal8Bit(group.GetFullName().c_str());
		return QFileInfo(QDir(groupDir), name).isDir();
	}
} // namespace

MapeDiskView::MapeDiskView(QWidget *parent)
	: QTreeWidget(parent)
{
	setHeaderHidden(true);
	setSortingEnabled(true);
	sortByColumn(0, Qt::AscendingOrder);
	setMinimumWidth(150);

	connect(this, &QTreeWidget::itemExpanded, this, &MapeDiskView::onItemExpanded);
	connect(this, &QTreeWidget::itemDoubleClicked, this, &MapeDiskView::onItemDoubleClicked);

	populateRoot();
}

MapeDiskView::~MapeDiskView()
{
	openGroups_.clear();
	rootGroup_.reset();
}

QIcon MapeDiskView::iconForName(const QString &name, bool isDrive) const
{
	if (isDrive)
		return style()->standardIcon(QStyle::SP_DriveHDIcon);

	const int dot = name.lastIndexOf(QLatin1Char('.'));
	if (dot >= 0)
	{
		const QString ext = name.mid(dot).toLower();
		if (ext == QLatin1String(".ocd"))
			return QIcon(QStringLiteral(":/mape/ocd.ico"));
		if (ext == QLatin1String(".ocf"))
			return QIcon(QStringLiteral(":/mape/ocf.ico"));
		if (ext == QLatin1String(".ocg"))
			return QIcon(QStringLiteral(":/mape/ocg.ico"));
		if (ext == QLatin1String(".ocs"))
			return QIcon(QStringLiteral(":/mape/ocs.ico"));
	}
	return style()->standardIcon(QStyle::SP_DirIcon);
}

void MapeDiskView::populateRoot()
{
#ifdef _WIN32
	for (const QFileInfo &drive : QDir::drives())
	{
		QString label = drive.absoluteFilePath();
		while (label.endsWith(QLatin1Char('/')) || label.endsWith(QLatin1Char('\\')))
			label.chop(1);
		if (label.isEmpty())
			continue;

		auto *item = new QTreeWidgetItem(this, QStringList(label));
		item->setIcon(0, iconForName(label, true));
		item->setData(0, kIsDriveRole, true);
		item->setData(0, kLoadedRole, false);

		auto *dummy = new QTreeWidgetItem(item);
		dummy->setData(0, kDummyRole, true);
	}
#else
	rootGroup_ = std::make_unique<C4Group>();
	if (!rootGroup_->Open("/"))
	{
		rootGroup_.reset();
		return;
	}

	rootGroup_->ResetSearch();
	std::vector<std::string> entries;
	std::string filenameStr;
	while (rootGroup_->FindNextEntry("*", &filenameStr))
		entries.push_back(filenameStr);

	for (const std::string &entry : entries)
	{
		const QString name = QString::fromLocal8Bit(entry.c_str());
		if (!IsChildGroupOrFolder(*rootGroup_, name))
			continue;

		auto *item = new QTreeWidgetItem(this, QStringList(name));
		item->setIcon(0, iconForName(name, false));
		item->setData(0, kIsDriveRole, false);
		item->setData(0, kLoadedRole, false);

		if (!IsMaterialOcg(name))
		{
			auto *dummy = new QTreeWidgetItem(item);
			dummy->setData(0, kDummyRole, true);
		}
	}
#endif
}

C4Group *MapeDiskView::ensureGroupOpen(QTreeWidgetItem *item, QString *errorOut)
{
	if (!item)
		return rootGroup_.get();

	auto it = openGroups_.find(item);
	if (it != openGroups_.end())
		return it->second.get();

	auto group = std::make_unique<C4Group>();
	const QString name = item->text(0);

	if (item->data(0, kIsDriveRole).toBool())
	{
		const QString drivePath = name + QLatin1Char('\\');
		const QByteArray pathBytes = drivePath.toLocal8Bit();
		if (!group->Open(pathBytes.constData()))
		{
			if (errorOut)
				*errorOut = QStringLiteral("Could not open '%1': %2")
					.arg(drivePath, QString::fromLocal8Bit(group->GetError()));
			return nullptr;
		}
	}
	else
	{
		C4Group *parentGroup = ensureGroupOpen(item->parent(), errorOut);
		if (!parentGroup)
			return nullptr;

		const QByteArray nameBytes = name.toLocal8Bit();
		if (!group->OpenAsChild(parentGroup, nameBytes.constData()))
		{
			if (errorOut)
				*errorOut = QStringLiteral("Could not open '%1': %2")
					.arg(name, QString::fromLocal8Bit(group->GetError()));
			return nullptr;
		}
	}

	C4Group *raw = group.get();
	openGroups_.emplace(item, std::move(group));
	return raw;
}

bool MapeDiskView::loadChildren(QTreeWidgetItem *item, QString *errorOut)
{
	if (!item)
		return false;
	if (item->data(0, kLoadedRole).toBool())
		return true;

	for (int i = item->childCount() - 1; i >= 0; --i)
	{
		if (item->child(i)->data(0, kDummyRole).toBool())
		{
			delete item->takeChild(i);
		}
	}

	C4Group *group = ensureGroupOpen(item, errorOut);
	if (!group)
		return false;

	setSortingEnabled(false);
	group->ResetSearch();
	std::vector<std::string> entries;
	std::string filenameStr;
	while (group->FindNextEntry("*", &filenameStr))
		entries.push_back(filenameStr);

	for (const std::string &entry : entries)
	{
		const QString name = QString::fromLocal8Bit(entry.c_str());
		if (!IsChildGroupOrFolder(*group, name))
			continue;

		auto *child = new QTreeWidgetItem(item, QStringList(name));
		child->setIcon(0, iconForName(name, false));
		child->setData(0, kIsDriveRole, false);
		child->setData(0, kLoadedRole, false);

		if (!IsMaterialOcg(name))
		{
			auto *dummy = new QTreeWidgetItem(child);
			dummy->setData(0, kDummyRole, true);
		}
	}
	setSortingEnabled(true);

	item->setData(0, kLoadedRole, true);
	return true;
}

void MapeDiskView::onItemExpanded(QTreeWidgetItem *item)
{
	QString err;
	if (!loadChildren(item, &err) && !err.isEmpty())
	{
		emit errorOccurred(err);
	}
}

void MapeDiskView::onItemDoubleClicked(QTreeWidgetItem *item, int /*column*/)
{
	if (!item)
		return;

	if (IsMaterialOcg(item->text(0)))
	{
		activateMaterialItem(item);
	}
}

QString MapeDiskView::buildItemPath(QTreeWidgetItem *item) const
{
	QStringList parts;
	for (QTreeWidgetItem *cur = item; cur != nullptr; cur = cur->parent())
	{
		parts.prepend(cur->text(0));
	}
#ifdef _WIN32
	return parts.join(QLatin1Char('\\'));
#else
	return QLatin1Char('/') + parts.join(QLatin1Char('/'));
#endif
}

void MapeDiskView::activateMaterialItem(QTreeWidgetItem *item)
{
	QString err;
	C4Group *matGroup = ensureGroupOpen(item, &err);
	if (!matGroup)
	{
		emit errorOccurred(err);
		return;
	}

	C4Group *parentGroup = ensureGroupOpen(item->parent(), &err);

	std::unique_ptr<C4Group> overloadGroup;
	for (QTreeWidgetItem *ancestor = item->parent() ? item->parent()->parent() : nullptr;
	     ancestor != nullptr;
	     ancestor = ancestor->parent())
	{
		C4Group *ancGroup = ensureGroupOpen(ancestor, nullptr);
		if (ancGroup && ancGroup->FindEntry("Material.ocg"))
		{
			auto candidate = std::make_unique<C4Group>();
			if (candidate->OpenAsChild(ancGroup, "Material.ocg"))
			{
				overloadGroup = std::move(candidate);
				break;
			}
		}
	}

	emit materialGroupActivated(matGroup, overloadGroup.get(), parentGroup, buildItemPath(item));
}

QTreeWidgetItem *MapeDiskView::findChildCaseInsensitive(QTreeWidgetItem *parent, const QString &name) const
{
	if (parent)
	{
		for (int i = 0; i < parent->childCount(); ++i)
		{
			QTreeWidgetItem *child = parent->child(i);
			if (child->text(0).compare(name, Qt::CaseInsensitive) == 0)
				return child;
		}
	}
	else
	{
		for (int i = 0; i < topLevelItemCount(); ++i)
		{
			QTreeWidgetItem *child = topLevelItem(i);
			if (child->text(0).compare(name, Qt::CaseInsensitive) == 0)
				return child;
		}
	}
	return nullptr;
}

bool MapeDiskView::extendToPath(const QString &filepath, QString *errorOut)
{
	if (filepath.isEmpty())
		return false;

	const QString normalized = QDir::cleanPath(filepath);
	const QStringList rawParts = normalized.split(QRegularExpression(QStringLiteral("[/\\\\]")), Qt::SkipEmptyParts);
	if (rawParts.isEmpty())
		return false;

	QTreeWidgetItem *current = nullptr;
	for (int i = 0; i < rawParts.size(); ++i)
	{
		const QString &part = rawParts[i];
		if (part == QLatin1String("."))
			continue;

		QTreeWidgetItem *next = findChildCaseInsensitive(current, part);
		if (!next)
		{
			// Hidden directories (e.g. ".local", ".t3") are skipped by C4Group::FindNextEntry("*").
			// If the path segment exists as a directory/group on disk, add it on demand.
			C4Group *parentGroup = ensureGroupOpen(current, errorOut);
			if (parentGroup && IsChildGroupOrFolder(*parentGroup, part))
			{
				next = current
					? new QTreeWidgetItem(current, QStringList(part))
					: new QTreeWidgetItem(this, QStringList(part));
				next->setIcon(0, iconForName(part, false));
				next->setData(0, kIsDriveRole, false);
				next->setData(0, kLoadedRole, false);
				if (!IsMaterialOcg(part))
				{
					auto *dummy = new QTreeWidgetItem(next);
					dummy->setData(0, kDummyRole, true);
				}
			}
		}
		if (!next)
		{
			if (errorOut)
				*errorOut = QStringLiteral("Path not found: %1").arg(filepath);
			return false;
		}

		const bool isLast = (i == rawParts.size() - 1);
		if (isLast && IsMaterialOcg(part))
		{
			setCurrentItem(next);
			scrollToItem(next);
			activateMaterialItem(next);
			return true;
		}

		if (!loadChildren(next, errorOut))
			return false;
		next->setExpanded(true);
		current = next;
	}

	if (current)
	{
		setCurrentItem(current);
		scrollToItem(current);
	}
	return true;
}
