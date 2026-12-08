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
#include "mape/MapePreviewWidget.h"

#include <QLabel>
#include <QMouseEvent>
#include <QPixmap>
#include <QVBoxLayout>

#include <cmath>

MapePreviewWidget::MapePreviewWidget(QWidget *parent)
	: QFrame(parent)
{
	setFrameShape(QFrame::StyledPanel);
	setFrameShadow(QFrame::Sunken);
	setCursor(Qt::PointingHandCursor);
	setToolTip(tr("Click to regenerate landscape with a new random seed"));

	auto *layout = new QVBoxLayout(this);
	layout->setContentsMargins(0, 0, 0, 0);

	imageLabel_ = new QLabel(this);
	imageLabel_->setAlignment(Qt::AlignCenter);
	layout->addWidget(imageLabel_);
}

void MapePreviewWidget::setImage(const QImage &image)
{
	if (image.isNull())
	{
		imageLabel_->clear();
		return;
	}

	imageLabel_->setPixmap(QPixmap::fromImage(image));
	imageLabel_->setFixedSize(image.size());
}

void MapePreviewWidget::applyPreferences(const MapePreferences &prefs)
{
	const int w = std::max(1, static_cast<int>(std::lround(prefs.mapWidth * prefs.mapZoom)));
	const int h = std::max(1, static_cast<int>(std::lround(prefs.mapHeight * prefs.mapZoom)));
	imageLabel_->setFixedSize(w, h);
}

void MapePreviewWidget::mousePressEvent(QMouseEvent *event)
{
	if (event->button() == Qt::LeftButton)
	{
		emit clicked();
	}
	QFrame::mousePressEvent(event);
}
