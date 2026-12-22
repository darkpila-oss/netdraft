// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/Document.h"

#include <QWidget>

class QLabel;
class QPlainTextEdit;
class QStackedWidget;
class QTabWidget;
class QTimer;
class QToolBar;

namespace netd {

class DiagramScene;
class NodeItem;
class LinkItem;

// Free-text notes attached to the selected device or link: configurations,
// inventory details, to-dos. Each object can hold several named notes, shown
// as tabs. Typing is saved into the diagram (and the undo history) as you go.
class NotesPanel : public QWidget {
    Q_OBJECT
public:
    NotesPanel(DiagramScene *scene, QWidget *parent = nullptr);

    void focusEditor();
    void setScene(DiagramScene *scene);

private:
    void refresh();
    void rebuildTabs(const QList<Note> &notes);
    QList<Note> editorNotes() const;
    QList<Note> targetNotes() const;
    bool hasTarget() const { return m_node || m_link; }
    // Id of the device or link shown, to check it is still the one after a dialog
    // (the AI server or an undo may change the drawing while a dialog is open).
    QString targetId() const;
    void commit(bool typing);
    void flush();
    void updateActions();
    void showPreview(QWidget *page, bool on);

    void addNote();
    void renameNote();
    void deleteNote();
    void importNote();
    void exportNote();

    DiagramScene *m_scene;
    NodeItem *m_node = nullptr;
    LinkItem *m_link = nullptr;
    bool m_committing = false;
    bool m_dirty = false;
    int m_generation = 0;   // bumped when the diagram is cleared

    QLabel *m_header;
    QToolBar *m_tools;
    QStackedWidget *m_stack;
    QWidget *m_none;
    QWidget *m_empty;
    QTabWidget *m_tabs;
    QTimer *m_typingTimer;
    QAction *m_add, *m_rename, *m_delete, *m_import, *m_export, *m_showOnPage, *m_preview;
};

} // namespace netd
