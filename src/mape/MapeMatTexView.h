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

#ifndef INC_MAPE_MAT_TEX_VIEW_H
#define INC_MAPE_MAT_TEX_VIEW_H

#include "mape/MapeEngine.h"

#include <QTabWidget>

class QListWidget;

class MapeMatTexView : public QTabWidget
{
	Q_OBJECT

public:
	explicit MapeMatTexView(QWidget *parent = nullptr);

	void updateFromEngine(const MapeEngine &engine);

private:
	QListWidget *materialsList_ = nullptr;
	QListWidget *texturesList_ = nullptr;
};

#endif // INC_MAPE_MAT_TEX_VIEW_H
