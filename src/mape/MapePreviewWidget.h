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

#ifndef INC_MAPE_PREVIEW_WIDGET_H
#define INC_MAPE_PREVIEW_WIDGET_H

#include "mape/MapePreferences.h"

#include <QFrame>
#include <QImage>

class QLabel;

class MapePreviewWidget : public QFrame
{
	Q_OBJECT

public:
	explicit MapePreviewWidget(QWidget *parent = nullptr);

	void setImage(const QImage &image);
	void applyPreferences(const MapePreferences &prefs);

signals:
	void clicked();

protected:
	void mousePressEvent(QMouseEvent *event) override;

private:
	QLabel *imageLabel_ = nullptr;
};

#endif // INC_MAPE_PREVIEW_WIDGET_H
