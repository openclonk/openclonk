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
#include "mape/MapeHighlighter.h"

#include <QColor>
#include <QStringList>

namespace
{
	QTextCharFormat MakeFormat(const char *hexColor)
	{
		QTextCharFormat fmt;
		fmt.setForeground(QColor(QString::fromLatin1(hexColor)));
		return fmt;
	}

	QRegularExpression MakeWordListPattern(const QStringList &words)
	{
		return QRegularExpression(QStringLiteral("\\b(?:%1)\\b").arg(words.join(QLatin1Char('|'))));
	}
} // namespace

MapeHighlighter::MapeHighlighter(QTextDocument *parent)
	: QSyntaxHighlighter(parent),
	  commentFormat_(MakeFormat("#008000")),
	  commentStartExpr_(QStringLiteral("/\\*")),
	  commentEndExpr_(QStringLiteral("\\*/"))
{
}

void MapeHighlighter::setMapType(MapeMapType type)
{
	if (type_ == type)
		return;
	type_ = type;
	rebuildRules();
	rehighlight();
}

void MapeHighlighter::rebuildRules()
{
	rules_.clear();

	if (type_ == MapeMapType::LandscapeTxt)
	{
		const QTextCharFormat numberFmt = MakeFormat("#c00080");
		const QTextCharFormat objectFmt = MakeFormat("#c00000");
		const QTextCharFormat operatorFmt = MakeFormat("#0080c0");
		const QTextCharFormat attributeFmt = MakeFormat("#0000ff");
		const QTextCharFormat algorithmFmt = MakeFormat("#000080");

		rules_.push_back({
			QRegularExpression(QStringLiteral("(?<![\\w.])[-+]?[0-9]+\\s*(?:%|px)?(?![\\w.])")),
			numberFmt
		});
		rules_.push_back({
			QRegularExpression(QStringLiteral("[&^|]")),
			operatorFmt
		});
		rules_.push_back({
			MakeWordListPattern({
				QStringLiteral("map"), QStringLiteral("overlay"), QStringLiteral("point")
			}),
			objectFmt
		});
		rules_.push_back({
			MakeWordListPattern({
				QStringLiteral("mat"), QStringLiteral("tex"), QStringLiteral("x"), QStringLiteral("y"),
				QStringLiteral("wdt"), QStringLiteral("hgt"), QStringLiteral("algo"),
				QStringLiteral("zoomX"), QStringLiteral("zoomY"), QStringLiteral("ox"), QStringLiteral("oy"),
				QStringLiteral("a"), QStringLiteral("b"), QStringLiteral("turbulence"),
				QStringLiteral("rotate"), QStringLiteral("invert"), QStringLiteral("seed"),
				QStringLiteral("loosebounds"), QStringLiteral("mask"), QStringLiteral("grp"),
				QStringLiteral("sub"), QStringLiteral("lambda")
			}),
			attributeFmt
		});
		rules_.push_back({
			MakeWordListPattern({
				QStringLiteral("solid"), QStringLiteral("random"), QStringLiteral("checker"),
				QStringLiteral("bozo"), QStringLiteral("sin"), QStringLiteral("boxes"),
				QStringLiteral("rndchecker"), QStringLiteral("lines"), QStringLiteral("border"),
				QStringLiteral("mandel"), QStringLiteral("rndall"), QStringLiteral("script")
			}),
			algorithmFmt
		});
		rules_.push_back({
			QRegularExpression(QStringLiteral("//[^\n]*")),
			commentFormat_
		});
	}
	else if (type_ == MapeMapType::MapC)
	{
		const QTextCharFormat literalFmt = MakeFormat("#c00080");
		const QTextCharFormat keywordFmt = MakeFormat("#0000ff");
		const QTextCharFormat propertyFmt = MakeFormat("#c00000");

		rules_.push_back({
			QRegularExpression(QStringLiteral("(?<![\\w.])[-+]?[0-9]+(?![\\w.])")),
			literalFmt
		});
		rules_.push_back({
			MakeWordListPattern({
				QStringLiteral("true"), QStringLiteral("false"),
				QStringLiteral("MAPALGO_Layer"), QStringLiteral("MAPALGO_RndChecker"),
				QStringLiteral("MAPALGO_Rect"), QStringLiteral("MAPALGO_Ellipsis"),
				QStringLiteral("MAPALGO_Polygon"), QStringLiteral("MAPALGO_Lines"),
				QStringLiteral("MAPALGO_And"), QStringLiteral("MAPALGO_Or"),
				QStringLiteral("MAPALGO_Not"), QStringLiteral("MAPALGO_Xor"),
				QStringLiteral("MAPALGO_Offset"), QStringLiteral("MAPALGO_Scale"),
				QStringLiteral("MAPALGO_Rotate"), QStringLiteral("MAPALGO_Turbulence"),
				QStringLiteral("MAPALGO_Border"), QStringLiteral("MAPALGO_Filter")
			}),
			literalFmt
		});
		rules_.push_back({
			QRegularExpression(QStringLiteral("^\\s*#include\\b")),
			keywordFmt
		});
		rules_.push_back({
			MakeWordListPattern({
				QStringLiteral("array"), QStringLiteral("break"), QStringLiteral("bool"),
				QStringLiteral("continue"), QStringLiteral("do"), QStringLiteral("else"),
				QStringLiteral("for"), QStringLiteral("func"), QStringLiteral("id"),
				QStringLiteral("if"), QStringLiteral("int"), QStringLiteral("object"),
				QStringLiteral("private"), QStringLiteral("proplist"), QStringLiteral("protected"),
				QStringLiteral("public"), QStringLiteral("return"), QStringLiteral("string"),
				QStringLiteral("var"), QStringLiteral("while")
			}),
			keywordFmt
		});
		rules_.push_back({
			MakeWordListPattern({
				QStringLiteral("Algo"), QStringLiteral("Amplitude"), QStringLiteral("Bottom"),
				QStringLiteral("Distance"), QStringLiteral("Empty"), QStringLiteral("Filter"),
				QStringLiteral("FixedOffset"), QStringLiteral("Hgt"), QStringLiteral("Iterations"),
				QStringLiteral("Layer"), QStringLiteral("Left"), QStringLiteral("OffX"),
				QStringLiteral("OffY"), QStringLiteral("Op"), QStringLiteral("Open"),
				QStringLiteral("R"), QStringLiteral("Ratio"), QStringLiteral("Right"),
				QStringLiteral("Scale"), QStringLiteral("Seed"), QStringLiteral("Top"),
				QStringLiteral("Wdt"), QStringLiteral("X"), QStringLiteral("Y")
			}),
			propertyFmt
		});
		rules_.push_back({
			QRegularExpression(QStringLiteral("\"(?:[^\"\\\\]|\\\\.)*\"")),
			literalFmt
		});
		rules_.push_back({
			QRegularExpression(QStringLiteral("//[^\n]*")),
			commentFormat_
		});
	}
}

void MapeHighlighter::highlightBlock(const QString &text)
{
	for (const Rule &rule : rules_)
	{
		QRegularExpressionMatchIterator it = rule.pattern.globalMatch(text);
		while (it.hasNext())
		{
			const QRegularExpressionMatch match = it.next();
			setFormat(static_cast<int>(match.capturedStart()), static_cast<int>(match.capturedLength()), rule.format);
		}
	}

	setCurrentBlockState(0);

	int startIndex = 0;
	bool inContinuedComment = (previousBlockState() == 1);
	if (!inContinuedComment)
		startIndex = static_cast<int>(text.indexOf(commentStartExpr_));

	while (startIndex >= 0)
	{
		const int searchFrom = inContinuedComment ? startIndex : startIndex + 2;
		inContinuedComment = false;
		const QRegularExpressionMatch endMatch = commentEndExpr_.match(text, searchFrom);
		const int endIndex = endMatch.hasMatch() ? static_cast<int>(endMatch.capturedStart()) : -1;
		int commentLength = 0;
		if (endIndex == -1)
		{
			setCurrentBlockState(1);
			commentLength = static_cast<int>(text.length()) - startIndex;
		}
		else
		{
			commentLength = endIndex - startIndex + static_cast<int>(endMatch.capturedLength());
		}
		setFormat(startIndex, commentLength, commentFormat_);
		startIndex = static_cast<int>(text.indexOf(commentStartExpr_, startIndex + commentLength));
	}
}
