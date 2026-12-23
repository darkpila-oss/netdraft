// SPDX-License-Identifier: GPL-3.0-or-later
#include "app/LabelEdit.h"
#include "core/Document.h"

#include <QFontMetricsF>
#include <QKeyEvent>
#include <QMimeData>
#include <QScrollBar>
#include <QTextDocument>
#include <QtMath>

namespace netd {

static constexpr int kMaxVisibleLines = 4;

LabelEdit::LabelEdit(QWidget *parent) : QPlainTextEdit(parent)
{
    setTabChangesFocus(true);
    setLineWrapMode(QPlainTextEdit::NoWrap);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    connect(this, &QPlainTextEdit::blockCountChanged, this, &LabelEdit::fitHeight);
    fitHeight();
}

QString LabelEdit::text() const
{
    if (!document()->isModified())
        return m_text;
    // An empty line at the end would only make room for nothing.
    QString t = toPlainText();
    while (t.endsWith('\n'))
        t.chop(1);
    return t;
}

void LabelEdit::setText(const QString &text)
{
    m_text = text;
    setPlainText(text);
    document()->setModified(false);
}

void LabelEdit::keyPressEvent(QKeyEvent *e)
{
    if (e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter) {
        if (!(e->modifiers() & Qt::ShiftModifier))
            emit editingFinished();
        else if (m_multiLine)
            insertPlainText(QStringLiteral("\n"));
        e->accept();
        return;
    }
    QPlainTextEdit::keyPressEvent(e);
}

void LabelEdit::focusOutEvent(QFocusEvent *e)
{
    QPlainTextEdit::focusOutEvent(e);
    if (e->reason() != Qt::PopupFocusReason)   // the field's own menu keeps it open
        emit editingFinished();
}

void LabelEdit::insertFromMimeData(const QMimeData *source)
{
    if (!source->hasText())
        return;
    insertPlainText(m_multiLine ? source->text() : oneLine(source->text()));
    ensureCursorVisible();
}

void LabelEdit::changeEvent(QEvent *e)
{
    QPlainTextEdit::changeEvent(e);
    if (e->type() == QEvent::FontChange || e->type() == QEvent::StyleChange)
        fitHeight();
}

void LabelEdit::resizeEvent(QResizeEvent *e)
{
    QPlainTextEdit::resizeEvent(e);
    // A new line scrolls the text before the field has grown: back to the top.
    if (blockCount() <= kMaxVisibleLines)
        verticalScrollBar()->setValue(0);
}

void LabelEdit::fitHeight()
{
    const int lines = qBound(1, blockCount(), kMaxVisibleLines);
    setVerticalScrollBarPolicy(blockCount() > kMaxVisibleLines ? Qt::ScrollBarAsNeeded : Qt::ScrollBarAlwaysOff);
    // Whole pixels per line, as the editor lays them out, and one to spare.
    setFixedHeight(qCeil(QFontMetricsF(font()).lineSpacing()) * lines + qCeil(2 * document()->documentMargin())
                   + 2 * frameWidth() + 1);
}

} // namespace netd
