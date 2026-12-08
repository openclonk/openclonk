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

#ifndef INC_MAPE_HIGHLIGHTER_H
#define INC_MAPE_HIGHLIGHTER_H

#include "mape/MapeEngine.h"

#include <QRegularExpression>
#include <QSyntaxHighlighter>
#include <QTextCharFormat>
#include <QVector>

class MapeHighlighter : public QSyntaxHighlighter
{
	Q_OBJECT

public:
	explicit MapeHighlighter(QTextDocument *parent = nullptr);

	void setMapType(MapeMapType type);
	MapeMapType mapType() const { return type_; }

protected:
	void highlightBlock(const QString &text) override;

private:
	struct Rule
	{
		QRegularExpression pattern;
		QTextCharFormat format;
	};

	void rebuildRules();

	MapeMapType type_ = MapeMapType::None;
	QVector<Rule> rules_;
	QTextCharFormat commentFormat_;
	QRegularExpression commentStartExpr_;
	QRegularExpression commentEndExpr_;
};

#endif // INC_MAPE_HIGHLIGHTER_H
