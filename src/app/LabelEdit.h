// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QPlainTextEdit>

namespace netd {

// The label field of the Properties panel. It works like a QLineEdit (Enter
// and leaving the field confirm, Tab goes on) but Shift+Enter starts a new
// line, and the field grows with the text.
class LabelEdit : public QPlainTextEdit {
    Q_OBJECT
public:
    explicit LabelEdit(QWidget *parent = nullptr);

    // Until the user types, text() is exactly what setText() was given: the
    // editor itself would turn no-break spaces and "\r\n" into something else.
    QString text() const;
    void setText(const QString &text);
    void setMultiLine(bool on) { m_multiLine = on; }   // off: pasted line breaks become spaces

signals:
    void editingFinished();

protected:
    void keyPressEvent(QKeyEvent *e) override;
    void focusOutEvent(QFocusEvent *e) override;
    void insertFromMimeData(const QMimeData *source) override;
    void changeEvent(QEvent *e) override;
    void resizeEvent(QResizeEvent *e) override;

private:
    void fitHeight();

    QString m_text;
    bool m_multiLine = true;
};

} // namespace netd
