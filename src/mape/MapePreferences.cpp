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
#include "mape/MapePreferences.h"

#include <QCheckBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QSpinBox>
#include <QVBoxLayout>

#include <algorithm>
#include <limits>

void MapePreferences::load(QSettings &settings)
{
	tabWidth = std::clamp(settings.value(QStringLiteral("tab_width"), 4u).toUInt(), 1u, 16u);
	tabToSpaces = settings.value(QStringLiteral("tab_to_spaces"), false).toBool();
	autoIndentation = settings.value(QStringLiteral("auto_indentation"), true).toBool();
	textWrapping = settings.value(QStringLiteral("text_wrapping"), false).toBool();
	lineNumbers = settings.value(QStringLiteral("line_numbers"), true).toBool();
	highlightLine = settings.value(QStringLiteral("highlight_line"), false).toBool();
	bracketMatching = settings.value(QStringLiteral("bracket_matching"), true).toBool();
	fixedSeed = settings.value(QStringLiteral("fixed_seed"), false).toBool();
	randomSeed = settings.value(QStringLiteral("random_seed"), 0u).toUInt();
	mapWidth = std::clamp(settings.value(QStringLiteral("map_width"), 200u).toUInt(), 1u, 2000u);
	mapHeight = std::clamp(settings.value(QStringLiteral("map_height"), 100u).toUInt(), 1u, 2000u);
	mapZoom = std::clamp(settings.value(QStringLiteral("map_zoom"), 1.0).toDouble(), 0.1, 10.0);
}

void MapePreferences::save(QSettings &settings) const
{
	settings.setValue(QStringLiteral("tab_width"), tabWidth);
	settings.setValue(QStringLiteral("tab_to_spaces"), tabToSpaces);
	settings.setValue(QStringLiteral("auto_indentation"), autoIndentation);
	settings.setValue(QStringLiteral("text_wrapping"), textWrapping);
	settings.setValue(QStringLiteral("line_numbers"), lineNumbers);
	settings.setValue(QStringLiteral("highlight_line"), highlightLine);
	settings.setValue(QStringLiteral("bracket_matching"), bracketMatching);
	settings.setValue(QStringLiteral("fixed_seed"), fixedSeed);
	settings.setValue(QStringLiteral("random_seed"), randomSeed);
	settings.setValue(QStringLiteral("map_width"), mapWidth);
	settings.setValue(QStringLiteral("map_height"), mapHeight);
	settings.setValue(QStringLiteral("map_zoom"), mapZoom);
}

MapePreferencesDialog::MapePreferencesDialog(const MapePreferences &prefs, QWidget *parent)
	: QDialog(parent)
{
	setWindowTitle(tr("Preferences"));
	setModal(true);

	auto *mainLayout = new QVBoxLayout(this);

	auto *editorGroup = new QGroupBox(tr("Editor"), this);
	auto *editorForm = new QFormLayout(editorGroup);

	tabWidthSpin_ = new QSpinBox(editorGroup);
	tabWidthSpin_->setRange(1, 16);
	tabWidthSpin_->setValue(static_cast<int>(prefs.tabWidth));
	editorForm->addRow(tr("Tab width:"), tabWidthSpin_);

	tabToSpacesCheck_ = new QCheckBox(tr("Insert spaces instead of tabs"), editorGroup);
	tabToSpacesCheck_->setChecked(prefs.tabToSpaces);
	editorForm->addRow(tabToSpacesCheck_);

	autoIndentCheck_ = new QCheckBox(tr("Enable automatic indentation"), editorGroup);
	autoIndentCheck_->setChecked(prefs.autoIndentation);
	editorForm->addRow(autoIndentCheck_);

	textWrappingCheck_ = new QCheckBox(tr("Enable text wrapping"), editorGroup);
	textWrappingCheck_->setChecked(prefs.textWrapping);
	editorForm->addRow(textWrappingCheck_);

	lineNumbersCheck_ = new QCheckBox(tr("Display line numbers"), editorGroup);
	lineNumbersCheck_->setChecked(prefs.lineNumbers);
	editorForm->addRow(lineNumbersCheck_);

	highlightLineCheck_ = new QCheckBox(tr("Highlight current line"), editorGroup);
	highlightLineCheck_->setChecked(prefs.highlightLine);
	editorForm->addRow(highlightLineCheck_);

	bracketMatchingCheck_ = new QCheckBox(tr("Highlight matching brackets"), editorGroup);
	bracketMatchingCheck_->setChecked(prefs.bracketMatching);
	editorForm->addRow(bracketMatchingCheck_);

	mainLayout->addWidget(editorGroup);

	auto *mapGroup = new QGroupBox(tr("Map Generator"), this);
	auto *mapForm = new QFormLayout(mapGroup);

	fixedSeedCheck_ = new QCheckBox(tr("Use fixed random seed"), mapGroup);
	fixedSeedCheck_->setChecked(prefs.fixedSeed);
	mapForm->addRow(fixedSeedCheck_);

	randomSeedSpin_ = new QSpinBox(mapGroup);
	randomSeedSpin_->setRange(0, std::numeric_limits<int>::max());
	randomSeedSpin_->setValue(static_cast<int>(prefs.randomSeed));
	randomSeedSpin_->setEnabled(prefs.fixedSeed);
	connect(fixedSeedCheck_, &QCheckBox::toggled, randomSeedSpin_, &QSpinBox::setEnabled);
	mapForm->addRow(tr("Random seed:"), randomSeedSpin_);

	mapWidthSpin_ = new QSpinBox(mapGroup);
	mapWidthSpin_->setRange(1, 2000);
	mapWidthSpin_->setValue(static_cast<int>(prefs.mapWidth));
	mapForm->addRow(tr("Map width:"), mapWidthSpin_);

	mapHeightSpin_ = new QSpinBox(mapGroup);
	mapHeightSpin_->setRange(1, 2000);
	mapHeightSpin_->setValue(static_cast<int>(prefs.mapHeight));
	mapForm->addRow(tr("Map height:"), mapHeightSpin_);

	mapZoomSpin_ = new QDoubleSpinBox(mapGroup);
	mapZoomSpin_->setRange(0.1, 10.0);
	mapZoomSpin_->setSingleStep(0.1);
	mapZoomSpin_->setDecimals(2);
	mapZoomSpin_->setValue(prefs.mapZoom);
	mapForm->addRow(tr("Preview zoom:"), mapZoomSpin_);

	mainLayout->addWidget(mapGroup);

	auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
	connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
	connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
	mainLayout->addWidget(buttons);
}

MapePreferences MapePreferencesDialog::preferences() const
{
	MapePreferences p;
	p.tabWidth = static_cast<unsigned int>(tabWidthSpin_->value());
	p.tabToSpaces = tabToSpacesCheck_->isChecked();
	p.autoIndentation = autoIndentCheck_->isChecked();
	p.textWrapping = textWrappingCheck_->isChecked();
	p.lineNumbers = lineNumbersCheck_->isChecked();
	p.highlightLine = highlightLineCheck_->isChecked();
	p.bracketMatching = bracketMatchingCheck_->isChecked();
	p.fixedSeed = fixedSeedCheck_->isChecked();
	p.randomSeed = static_cast<unsigned int>(randomSeedSpin_->value());
	p.mapWidth = static_cast<unsigned int>(mapWidthSpin_->value());
	p.mapHeight = static_cast<unsigned int>(mapHeightSpin_->value());
	p.mapZoom = mapZoomSpin_->value();
	return p;
}
