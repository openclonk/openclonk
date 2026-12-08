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
#include "mape/MapeCodeEditor.h"
#include "mape/MapeHighlighter.h"

#include <QFontDatabase>
#include <QKeyEvent>
#include <QPainter>
#include <QTextBlock>

namespace
{
	class LineNumberArea : public QWidget
	{
	public:
		explicit LineNumberArea(MapeCodeEditor *editor) : QWidget(editor), editor_(editor) {}

		QSize sizeHint() const override
		{
			return QSize(editor_->lineNumberAreaWidth(), 0);
		}

	protected:
		void paintEvent(QPaintEvent *event) override
		{
			editor_->lineNumberAreaPaintEvent(event);
		}

	private:
		MapeCodeEditor *editor_;
	};
} // namespace

MapeCodeEditor::MapeCodeEditor(QWidget *parent)
	: QPlainTextEdit(parent)
{
	QFont mono = QFontDatabase::systemFont(QFontDatabase::FixedFont);
	mono.setPointSize(10);
	setFont(mono);

	lineNumberArea_ = new LineNumberArea(this);
	highlighter_ = new MapeHighlighter(document());

	connect(this, &QPlainTextEdit::blockCountChanged, this, &MapeCodeEditor::updateLineNumberAreaWidth);
	connect(this, &QPlainTextEdit::updateRequest, this, &MapeCodeEditor::updateLineNumberArea);
	connect(this, &QPlainTextEdit::cursorPositionChanged, this, &MapeCodeEditor::updateExtraSelections);

	applyPreferences(prefs_);
}

void MapeCodeEditor::applyPreferences(const MapePreferences &prefs)
{
	prefs_ = prefs;

	const qreal spaceWidth = fontMetrics().horizontalAdvance(QLatin1Char(' '));
	setTabStopDistance(spaceWidth * static_cast<qreal>(prefs_.tabWidth));
	setLineWrapMode(prefs_.textWrapping ? QPlainTextEdit::WidgetWidth : QPlainTextEdit::NoWrap);

	lineNumberArea_->setVisible(prefs_.lineNumbers);
	updateLineNumberAreaWidth(0);
	const QRect cr = contentsRect();
	lineNumberArea_->setGeometry(QRect(cr.left(), cr.top(), lineNumberAreaWidth(), cr.height()));
	updateExtraSelections();
}

void MapeCodeEditor::setMapType(MapeMapType type)
{
	highlighter_->setMapType(type);
}

MapeMapType MapeCodeEditor::mapType() const
{
	return highlighter_->mapType();
}

int MapeCodeEditor::lineNumberAreaWidth() const
{
	if (!prefs_.lineNumbers)
		return 0;

	int digits = 1;
	int maxLines = std::max(1, blockCount());
	while (maxLines >= 10)
	{
		maxLines /= 10;
		++digits;
	}
	return 8 + fontMetrics().horizontalAdvance(QLatin1Char('9')) * digits;
}

void MapeCodeEditor::updateLineNumberAreaWidth(int /*newBlockCount*/)
{
	setViewportMargins(lineNumberAreaWidth(), 0, 0, 0);
}

void MapeCodeEditor::updateLineNumberArea(const QRect &rect, int dy)
{
	if (!prefs_.lineNumbers)
		return;

	if (dy != 0)
		lineNumberArea_->scroll(0, dy);
	else
		lineNumberArea_->update(0, rect.y(), lineNumberArea_->width(), rect.height());

	if (rect.contains(viewport()->rect()))
		updateLineNumberAreaWidth(0);
}

void MapeCodeEditor::resizeEvent(QResizeEvent *event)
{
	QPlainTextEdit::resizeEvent(event);
	const QRect cr = contentsRect();
	lineNumberArea_->setGeometry(QRect(cr.left(), cr.top(), lineNumberAreaWidth(), cr.height()));
}

void MapeCodeEditor::lineNumberAreaPaintEvent(QPaintEvent *event)
{
	QPainter painter(lineNumberArea_);
	painter.fillRect(event->rect(), palette().alternateBase());

	QTextBlock block = firstVisibleBlock();
	int blockNumber = block.blockNumber();
	int top = qRound(blockBoundingGeometry(block).translated(contentOffset()).top());
	int bottom = top + qRound(blockBoundingRect(block).height());

	while (block.isValid() && top <= event->rect().bottom())
	{
		if (block.isVisible() && bottom >= event->rect().top())
		{
			const QString number = QString::number(blockNumber + 1);
			painter.setPen(palette().placeholderText().color());
			painter.drawText(0, top, lineNumberArea_->width() - 4, fontMetrics().height(),
				Qt::AlignRight, number);
		}
		block = block.next();
		top = bottom;
		bottom = top + qRound(blockBoundingRect(block).height());
		++blockNumber;
	}
}

void MapeCodeEditor::keyPressEvent(QKeyEvent *event)
{
	if (event->key() == Qt::Key_Tab && prefs_.tabToSpaces)
	{
		insertPlainText(QString(static_cast<int>(prefs_.tabWidth), QLatin1Char(' ')));
		return;
	}

	if ((event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) && prefs_.autoIndentation)
	{
		const QString line = textCursor().block().text();
		int indentLen = 0;
		while (indentLen < line.size() && (line[indentLen] == QLatin1Char(' ') || line[indentLen] == QLatin1Char('\t')))
			++indentLen;
		QPlainTextEdit::keyPressEvent(event);
		if (indentLen > 0)
			insertPlainText(line.left(indentLen));
		return;
	}

	QPlainTextEdit::keyPressEvent(event);
}

int MapeCodeEditor::findMatchingBracket(int pos, QChar openCh, QChar closeCh, bool forward) const
{
	const QTextDocument *doc = document();
	const int total = doc->characterCount();
	int depth = 0;
	const int step = forward ? 1 : -1;
	for (int i = pos; i >= 0 && i < total; i += step)
	{
		const QChar ch = doc->characterAt(i);
		if (ch == openCh)
			++depth;
		else if (ch == closeCh)
		{
			--depth;
			if (depth == 0)
				return i;
		}
	}
	return -1;
}

void MapeCodeEditor::updateExtraSelections()
{
	QList<QTextEdit::ExtraSelection> extraSelections;

	if (prefs_.highlightLine && !isReadOnly())
	{
		QTextEdit::ExtraSelection selection;
		QColor lineColor = palette().highlight().color();
		lineColor.setAlpha(30);
		selection.format.setBackground(lineColor);
		selection.format.setProperty(QTextFormat::FullWidthSelection, true);
		selection.cursor = textCursor();
		selection.cursor.clearSelection();
		extraSelections.append(selection);
	}

	if (prefs_.bracketMatching)
	{
		const int pos = textCursor().position();
		const QTextDocument *doc = document();
		auto tryMatchAt = [&](int checkPos) -> bool {
			if (checkPos < 0 || checkPos >= doc->characterCount())
				return false;
			const QChar ch = doc->characterAt(checkPos);
			QChar openCh, closeCh;
			bool forward = true;
			if (ch == QLatin1Char('(')) { openCh = QLatin1Char('('); closeCh = QLatin1Char(')'); forward = true; }
			else if (ch == QLatin1Char('{')) { openCh = QLatin1Char('{'); closeCh = QLatin1Char('}'); forward = true; }
			else if (ch == QLatin1Char('[')) { openCh = QLatin1Char('['); closeCh = QLatin1Char(']'); forward = true; }
			else if (ch == QLatin1Char(')')) { openCh = QLatin1Char(')'); closeCh = QLatin1Char('('); forward = false; }
			else if (ch == QLatin1Char('}')) { openCh = QLatin1Char('}'); closeCh = QLatin1Char('{'); forward = false; }
			else if (ch == QLatin1Char(']')) { openCh = QLatin1Char(']'); closeCh = QLatin1Char('['); forward = false; }
			else return false;

			const int matchPos = findMatchingBracket(checkPos, openCh, closeCh, forward);
			QTextCharFormat fmt;
			fmt.setFontWeight(QFont::Bold);
			if (matchPos >= 0)
			{
				fmt.setBackground(QColor(Qt::gray));
				fmt.setForeground(QColor(Qt::white));
			}
			else
			{
				fmt.setBackground(QColor(Qt::red));
				fmt.setForeground(QColor(Qt::white));
			}

			auto addHighlight = [&](int p) {
				QTextEdit::ExtraSelection sel;
				sel.format = fmt;
				QTextCursor c = textCursor();
				c.setPosition(p);
				c.movePosition(QTextCursor::NextCharacter, QTextCursor::KeepAnchor);
				sel.cursor = c;
				extraSelections.append(sel);
			};

			addHighlight(checkPos);
			if (matchPos >= 0)
				addHighlight(matchPos);
			return true;
		};

		if (!tryMatchAt(pos))
			tryMatchAt(pos - 1);
	}

	setExtraSelections(extraSelections);
}
