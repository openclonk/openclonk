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

#ifndef INC_MAPE_PREFERENCES_H
#define INC_MAPE_PREFERENCES_H

#include <QDialog>
#include <QSettings>

class QCheckBox;
class QDoubleSpinBox;
class QSpinBox;

struct MapePreferences
{
	unsigned int tabWidth = 4;
	bool tabToSpaces = false;
	bool autoIndentation = true;
	bool textWrapping = false;
	bool lineNumbers = true;
	bool highlightLine = false;
	bool bracketMatching = true;
	bool fixedSeed = false;
	unsigned int randomSeed = 0;
	unsigned int mapWidth = 200;
	unsigned int mapHeight = 100;
	double mapZoom = 1.0;

	void load(QSettings &settings);
	void save(QSettings &settings) const;
};

class MapePreferencesDialog : public QDialog
{
	Q_OBJECT

public:
	explicit MapePreferencesDialog(const MapePreferences &prefs, QWidget *parent = nullptr);

	MapePreferences preferences() const;

private:
	QSpinBox *tabWidthSpin_ = nullptr;
	QCheckBox *tabToSpacesCheck_ = nullptr;
	QCheckBox *autoIndentCheck_ = nullptr;
	QCheckBox *textWrappingCheck_ = nullptr;
	QCheckBox *lineNumbersCheck_ = nullptr;
	QCheckBox *highlightLineCheck_ = nullptr;
	QCheckBox *bracketMatchingCheck_ = nullptr;

	QCheckBox *fixedSeedCheck_ = nullptr;
	QSpinBox *randomSeedSpin_ = nullptr;
	QSpinBox *mapWidthSpin_ = nullptr;
	QSpinBox *mapHeightSpin_ = nullptr;
	QDoubleSpinBox *mapZoomSpin_ = nullptr;
};

#endif // INC_MAPE_PREFERENCES_H
