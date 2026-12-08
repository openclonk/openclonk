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

#ifndef INC_MAPE_CODE_EDITOR_H
#define INC_MAPE_CODE_EDITOR_H

#include "mape/MapeEngine.h"
#include "mape/MapePreferences.h"

#include <QPlainTextEdit>

class MapeHighlighter;

class MapeCodeEditor : public QPlainTextEdit
{
	Q_OBJECT

public:
	explicit MapeCodeEditor(QWidget *parent = nullptr);

	void applyPreferences(const MapePreferences &prefs);
	void setMapType(MapeMapType type);
	MapeMapType mapType() const;

	int lineNumberAreaWidth() const;
	void lineNumberAreaPaintEvent(QPaintEvent *event);

protected:
	void resizeEvent(QResizeEvent *event) override;
	void keyPressEvent(QKeyEvent *event) override;

private slots:
	void updateLineNumberAreaWidth(int newBlockCount);
	void updateExtraSelections();
	void updateLineNumberArea(const QRect &rect, int dy);

private:
	int findMatchingBracket(int pos, QChar openCh, QChar closeCh, bool forward) const;

	QWidget *lineNumberArea_ = nullptr;
	MapeHighlighter *highlighter_ = nullptr;
	MapePreferences prefs_;
};

#endif // INC_MAPE_CODE_EDITOR_H
