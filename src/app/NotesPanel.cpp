// SPDX-License-Identifier: GPL-3.0-or-later
#include "app/NotesPanel.h"
#include "app/AttachmentsPanel.h"
#include "core/NetworkData.h"
#include "canvas/Commands.h"
#include "canvas/DiagramScene.h"
#include "canvas/LinkItem.h"
#include "canvas/NodeItem.h"

#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFontDatabase>
#include <QInputDialog>
#include <QLabel>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSaveFile>
#include <QSettings>
#include <QTextBrowser>
#include <QStackedWidget>
#include <QTabWidget>
#include <QTimer>
#include <QToolBar>
#include <QUndoStack>
#include <QVBoxLayout>

namespace netd {

namespace {
// Markdown preview that loads nothing by itself: a note from someone else's
// drawing must not make the app read local files or network shares
// (![](//server/share/x.png)). Links open through the same checks as attached links.
class NotePreview : public QTextBrowser {
public:
    explicit NotePreview(QWidget *parent) : QTextBrowser(parent)
    {
        setOpenLinks(false);
        setOpenExternalLinks(false);
        connect(this, &QTextBrowser::anchorClicked, this, [this](const QUrl &url) {
            if (url.scheme().isEmpty() && url.path().isEmpty())
                return;   // #anchor inside the note
            Attachment link;
            link.url = url.toString();
            AttachmentsPanel::openAttachment(link, this);
        });
    }
    QVariant loadResource(int, const QUrl &) override { return {}; }
};
} // namespace

static constexpr int kTypingDelayMs = 500;

NotesPanel::NotesPanel(DiagramScene *scene, QWidget *parent)
    : QWidget(parent), m_scene(scene)
{
    m_header = new QLabel(this);
    m_header->setTextFormat(Qt::PlainText);   // labels come from the file
    m_header->setWordWrap(true);
    QFont hf = m_header->font();
    hf.setBold(true);
    m_header->setFont(hf);

    m_tools = new QToolBar(this);
    m_tools->setToolButtonStyle(Qt::ToolButtonTextOnly);
    m_tools->setIconSize(QSize(14, 14));
    m_add = m_tools->addAction(tr("Add"), this, &NotesPanel::addNote);
    m_add->setToolTip(tr("Add a note to the selected object"));
    m_rename = m_tools->addAction(tr("Rename"), this, &NotesPanel::renameNote);
    m_delete = m_tools->addAction(tr("Delete"), this, &NotesPanel::deleteNote);
    m_tools->addSeparator();
    m_import = m_tools->addAction(tr("Import…"), this, &NotesPanel::importNote);
    m_import->setToolTip(tr("Add a note from a text file, e.g. a saved running-config"));
    m_export = m_tools->addAction(tr("Export…"), this, &NotesPanel::exportNote);
    m_export->setToolTip(tr("Save the current note as a text file"));
    m_tools->addSeparator();
    m_preview = m_tools->addAction(tr("Preview"));
    m_preview->setCheckable(true);
    m_preview->setShortcut(QKeySequence(tr("Ctrl+Shift+M")));
    m_preview->setToolTip(tr("Show notes formatted as Markdown: headings, lists, tables, links, code (Ctrl+Shift+M)"));
    m_preview->setChecked(QSettings().value(QStringLiteral("notes/preview"), false).toBool());
    connect(m_preview, &QAction::toggled, this, [this](bool on) {
        flush();
        QSettings().setValue(QStringLiteral("notes/preview"), on);
        for (int i = 0; i < m_tabs->count(); ++i)
            showPreview(m_tabs->widget(i), on);
    });
    m_tools->addSeparator();
    m_showOnPage = m_tools->addAction(tr("Show on Page"), this, [this] {
        flush();
        m_scene->addCalloutForNote(m_tabs->currentIndex());
    });
    m_showOnPage->setToolTip(tr("Add a callout on the page that shows this note and follows the object"));

    m_tabs = new QTabWidget(this);
    m_tabs->setDocumentMode(true);
    m_tabs->setMovable(false);

    m_empty = new QWidget(this);
    auto *emptyLay = new QVBoxLayout(m_empty);
    auto *hint = new QLabel(tr("No notes yet. Notes keep configurations, serial numbers, "
                               "contacts or anything else next to the device."), m_empty);
    hint->setWordWrap(true);
    hint->setStyleSheet("color: palette(mid);");
    auto *addBtn = new QPushButton(tr("Add note"), m_empty);
    connect(addBtn, &QPushButton::clicked, this, &NotesPanel::addNote);
    emptyLay->addWidget(hint);
    emptyLay->addWidget(addBtn, 0, Qt::AlignLeft);
    emptyLay->addStretch();

    m_stack = new QStackedWidget(this);
    m_none = new QWidget(this);
    m_stack->addWidget(m_none);
    m_stack->addWidget(m_empty);
    m_stack->addWidget(m_tabs);

    auto *lay = new QVBoxLayout(this);
    lay->addWidget(m_header);
    lay->addWidget(m_tools);
    lay->addWidget(m_stack, 1);

    m_typingTimer = new QTimer(this);
    m_typingTimer->setSingleShot(true);
    m_typingTimer->setInterval(kTypingDelayMs);
    connect(m_typingTimer, &QTimer::timeout, this, [this] { commit(true); });
    connect(m_tabs, &QTabWidget::currentChanged, this, &NotesPanel::updateActions);

    m_scene = nullptr;
    setScene(scene);
}

void NotesPanel::setScene(DiagramScene *scene)
{
    if (m_scene) {
        flush();
        disconnect(m_scene, nullptr, this, nullptr);
        m_node = nullptr;
        m_link = nullptr;
    }
    m_scene = scene;
    ++m_generation;   // pending saves belong to the previous page
    connect(scene, &QGraphicsScene::selectionChanged, this, &NotesPanel::refresh);
    connect(scene, &DiagramScene::documentChanged, this, &NotesPanel::refresh);
    connect(scene, &DiagramScene::aboutToClear, this, [this] {
        m_typingTimer->stop();
        m_dirty = false;
        ++m_generation;
        m_node = nullptr;
        m_link = nullptr;
    });
    refresh();
}

QString NotesPanel::targetId() const
{
    if (m_node) return m_node->id();
    if (m_link) return m_link->data().id;
    return {};
}

QList<Note> NotesPanel::targetNotes() const
{
    if (m_node) return m_node->notes();
    if (m_link) return m_link->notes();
    return {};
}

QList<Note> NotesPanel::editorNotes() const
{
    QList<Note> notes;
    for (int i = 0; i < m_tabs->count(); ++i)
        notes.append({m_tabs->tabText(i), m_tabs->widget(i)->findChild<QPlainTextEdit *>()->toPlainText()});
    return notes;
}

void NotesPanel::refresh()
{
    if (m_committing)
        return;
    NodeItem *node = nullptr;
    LinkItem *link = nullptr;
    const auto sel = m_scene->selectedItems();
    if (sel.size() == 1) {
        if (sel.first()->type() == NodeItem::Type)
            node = static_cast<NodeItem *>(sel.first());
        else if (sel.first()->type() == LinkItem::Type)
            link = static_cast<LinkItem *>(sel.first());
    }
    if ((node != m_node || link != m_link) && m_dirty && hasTarget()) {
        // Save pending typing into the object we are leaving. Deferred: we may
        // be inside another undo command right now (e.g. a delete).
        m_typingTimer->stop();
        m_dirty = false;
        // By id, not by pointer: the item may be gone (and freed) by then.
        const QString oldId = targetId();
        const QList<Note> notes = editorNotes();
        const int generation = m_generation;
        QTimer::singleShot(0, this, [=, this] {
            if (generation != m_generation || !m_scene)
                return;
            QGraphicsItem *item = m_scene->itemById(oldId);
            NodeItem *oldNode = item && item->type() == NodeItem::Type ? static_cast<NodeItem *>(item) : nullptr;
            LinkItem *oldLink = item && item->type() == LinkItem::Type ? static_cast<LinkItem *>(item) : nullptr;
            if (!oldNode && !oldLink)
                return;
            const QList<Note> current = oldNode ? oldNode->notes() : oldLink->notes();
            if (current != notes)
                m_scene->undoStack()->push(new EditNotesCommand(oldNode, oldLink, notes, false));
        });
    }
    m_node = node;
    m_link = link;

    if (m_node)
        m_header->setText(tr("Notes for %1").arg(oneLine(m_node->data().label)));
    else if (m_link)
        m_header->setText(tr("Notes for link %1").arg(oneLine(m_link->data().label)));
    else
        m_header->setText(tr("Select one device or link to see its notes."));

    const QList<Note> notes = targetNotes();
    // While typing is pending, the editor is newer than the object: keep it.
    if (!m_dirty && notes != editorNotes())
        rebuildTabs(notes);
    m_tools->setVisible(hasTarget());
    m_stack->setCurrentWidget(!hasTarget() ? m_none : notes.isEmpty() ? m_empty : static_cast<QWidget *>(m_tabs));
    updateActions();
}

void NotesPanel::rebuildTabs(const QList<Note> &notes)
{
    const int current = m_tabs->currentIndex();
    while (m_tabs->count() > 0) {
        QWidget *w = m_tabs->widget(0);
        m_tabs->removeTab(0);
        w->deleteLater();
    }
    const QFont mono = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    for (const Note &n : notes) {
        auto *page = new QStackedWidget(m_tabs);
        auto *ed = new QPlainTextEdit(page);
        auto *view = new NotePreview(page);
        page->addWidget(ed);
        page->addWidget(view);
        ed->setFont(mono);
        ed->setLineWrapMode(QPlainTextEdit::NoWrap);  // configs read better unwrapped
        ed->setPlaceholderText(tr("Paste a configuration or write details here… Markdown works too: "
                                  "# heading, **bold**, - list, [link](https://…), ``` code ```"));
        ed->setPlainText(n.body);
        connect(ed, &QPlainTextEdit::textChanged, this, [this] {
            m_dirty = true;
            m_typingTimer->start();
        });
        m_tabs->addTab(page, n.title);
        showPreview(page, m_preview->isChecked());
    }
    if (current >= 0 && current < m_tabs->count())
        m_tabs->setCurrentIndex(current);
}

void NotesPanel::showPreview(QWidget *page, bool on)
{
    auto *stack = qobject_cast<QStackedWidget *>(page);
    if (!stack)
        return;
    auto *ed = stack->findChild<QPlainTextEdit *>();
    auto *view = stack->findChild<QTextBrowser *>();
    if (on) {
        view->setMarkdown(ed->toPlainText());
        stack->setCurrentWidget(view);
    } else {
        stack->setCurrentWidget(ed);
    }
}

void NotesPanel::updateActions()
{
    const bool target = hasTarget();
    const bool note = target && m_tabs->count() > 0 && m_stack->currentWidget() == m_tabs;
    m_add->setEnabled(target);
    m_import->setEnabled(target);
    m_rename->setEnabled(note);
    m_delete->setEnabled(note);
    m_export->setEnabled(note);
    m_showOnPage->setEnabled(note);
}

void NotesPanel::commit(bool typing)
{
    m_typingTimer->stop();
    m_dirty = false;
    if (!hasTarget())
        return;
    // An object that was deleted meanwhile is no longer in the scene.
    QGraphicsItem *item = m_node ? static_cast<QGraphicsItem *>(m_node) : m_link;
    if (item->scene() != m_scene)
        return;
    const QList<Note> notes = editorNotes();
    if (notes == targetNotes())
        return;
    m_committing = true;
    m_scene->undoStack()->push(new EditNotesCommand(m_node, m_link, notes, typing));
    m_committing = false;
}

void NotesPanel::flush()
{
    if (m_dirty)
        commit(true);
}

void NotesPanel::focusEditor()
{
    if (m_tabs->count() > 0 && m_stack->currentWidget() == m_tabs) {
        if (m_preview->isChecked())
            m_preview->setChecked(false);   // focusing means editing
        m_tabs->currentWidget()->findChild<QPlainTextEdit *>()->setFocus();
    }
}

void NotesPanel::addNote()
{
    if (!hasTarget())
        return;
    flush();
    const QString target = targetId();
    const QString suggested = m_tabs->count() == 0 ? tr("Configuration") : tr("Note %1").arg(m_tabs->count() + 1);
    bool ok = false;
    const QString title = QInputDialog::getText(this, tr("Add note"), tr("Title:"), QLineEdit::Normal,
                                                suggested, &ok).trimmed();
    if (!ok || title.isEmpty() || targetId() != target)
        return;
    QList<Note> notes = targetNotes();
    notes.append({title, {}});
    m_scene->undoStack()->push(new EditNotesCommand(m_node, m_link, notes, false));
    m_tabs->setCurrentIndex(m_tabs->count() - 1);
    focusEditor();
}

void NotesPanel::renameNote()
{
    const int i = m_tabs->currentIndex();
    if (!hasTarget() || i < 0)
        return;
    flush();
    const QString target = targetId();
    bool ok = false;
    const QString title = QInputDialog::getText(this, tr("Rename note"), tr("Title:"), QLineEdit::Normal,
                                                m_tabs->tabText(i), &ok).trimmed();
    if (!ok || title.isEmpty() || targetId() != target)
        return;
    QList<Note> notes = targetNotes();
    if (i >= notes.size())
        return;
    notes[i].title = title;
    m_scene->undoStack()->push(new EditNotesCommand(m_node, m_link, notes, false));
}

void NotesPanel::deleteNote()
{
    const int i = m_tabs->currentIndex();
    if (!hasTarget() || i < 0)
        return;
    flush();
    const QString target = targetId();
    const QList<Note> before = targetNotes();
    if (i >= before.size())
        return;
    if (!before[i].body.trimmed().isEmpty()) {
        QMessageBox ask(QMessageBox::Question, tr("Delete note"),
                        tr("Delete the note \"%1\"? You can undo this.").arg(before[i].title),
                        QMessageBox::Yes | QMessageBox::No, this);
        ask.setTextFormat(Qt::PlainText);   // the title comes from the file
        if (ask.exec() != QMessageBox::Yes)
            return;
    }
    QList<Note> notes = targetNotes();
    if (targetId() != target || notes != before)
        return;   // changed while asking
    notes.removeAt(i);
    m_scene->undoStack()->push(new EditNotesCommand(m_node, m_link, notes, false));
}

void NotesPanel::importNote()
{
    if (!hasTarget())
        return;
    flush();
    const QString target = targetId();
    const QString path = QFileDialog::getOpenFileName(this, tr("Import note"), {},
                                                      tr("Text files (*.txt *.md *.cfg *.conf *.log);;All files (*)"));
    if (path.isEmpty() || targetId() != target)
        return;
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) {
        QMessageBox::warning(this, tr("Import note"), f.errorString());
        return;
    }
    QList<Note> notes = targetNotes();
    notes.append({QFileInfo(path).completeBaseName(), QString::fromUtf8(f.readAll())});
    m_scene->undoStack()->push(new EditNotesCommand(m_node, m_link, notes, false));
    m_tabs->setCurrentIndex(m_tabs->count() - 1);
}

void NotesPanel::exportNote()
{
    const int i = m_tabs->currentIndex();
    if (!hasTarget() || i < 0)
        return;
    flush();
    const QByteArray body = targetNotes().value(i).body.toUtf8();   // before the dialog: the selection may change
    const QString path = QFileDialog::getSaveFileName(this, tr("Export note"), m_tabs->tabText(i) + ".txt",
                                                      tr("Text files (*.txt);;Markdown (*.md);;All files (*)"));
    if (path.isEmpty())
        return;
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Text)) {
        QMessageBox::warning(this, tr("Export note"), f.errorString());
        return;
    }
    f.write(body);
    if (!f.commit())
        QMessageBox::warning(this, tr("Export note"), f.errorString());
}

} // namespace netd
