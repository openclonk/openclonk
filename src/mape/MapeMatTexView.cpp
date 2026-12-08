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
#include "mape/MapeMatTexView.h"

#include <QIcon>
#include <QListWidget>
#include <QPixmap>

MapeMatTexView::MapeMatTexView(QWidget *parent)
	: QTabWidget(parent)
{
	auto makeIconList = [this]() {
		auto *list = new QListWidget(this);
		list->setViewMode(QListView::IconMode);
		list->setFlow(QListView::LeftToRight);
		list->setWrapping(true);
		list->setResizeMode(QListView::Adjust);
		list->setMovement(QListView::Static);
		list->setIconSize(QSize(24, 24));
		list->setGridSize(QSize(84, 52));
		list->setUniformItemSizes(true);
		list->setSelectionMode(QAbstractItemView::SingleSelection);
		return list;
	};

	materialsList_ = makeIconList();
	texturesList_ = makeIconList();

	addTab(materialsList_, tr("Materials"));
	addTab(texturesList_, tr("Textures"));
	setMinimumHeight(150);
}

void MapeMatTexView::updateFromEngine(const MapeEngine &engine)
{
	materialsList_->clear();
	const QIcon matIcon(QStringLiteral(":/mape/ocm.ico"));
	for (const MapeMaterialEntry &mat : engine.materials())
	{
		materialsList_->addItem(new QListWidgetItem(matIcon, mat.name));
	}

	texturesList_->clear();
	for (const MapeTextureEntry &tex : engine.textures())
	{
		QIcon texIcon(QPixmap::fromImage(tex.thumbnail));
		texturesList_->addItem(new QListWidgetItem(texIcon, tex.name));
	}
}
