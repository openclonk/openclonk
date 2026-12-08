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
#include "mape/MapeWindow.h"

#include <QApplication>

int main(int argc, char *argv[])
{
	QApplication app(argc, argv);
	app.setApplicationName(QStringLiteral("Mape"));
	app.setOrganizationName(QStringLiteral("OpenClonk"));

	MapeWindow window(app.arguments());
	window.show();

	return app.exec();
}
