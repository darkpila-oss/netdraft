// SPDX-License-Identifier: GPL-3.0-or-later
// Right-click menu on the page: the main commands for the objects under the
// mouse, or for the page itself on an empty spot. It reuses the menu bar's
// actions, so shortcuts, enabled states and undo are the same.
#include "app/MainWindow.h"
#include "canvas/AnnotationItem.h"
#include "canvas/DiagramScene.h"
#include "canvas/LinkItem.h"
#include "canvas/NodeItem.h"

#include <QApplication>
#include <QClipboard>
#include <QDockWidget>
#include <QGraphicsItem>
#include <QMenu>
#include <QMimeData>
#include <QPointer>

namespace netd {

namespace {
// The device, link or text box under the point (a child item counts as its
// owner); guides, handles and locked layers do not count.
QGraphicsItem *objectAt(DiagramScene *scene, const QPointF &pos)
{
    for (QGraphicsItem *it : scene->items(pos)) {
        for (QGraphicsItem *up = it; up; up = up->parentItem()) {
            const int t = up->type();
            if (t != NodeItem::Type && t != LinkItem::Type && t != AnnotationItem::Type)
                continue;
            if (up->isVisible() && (up->flags() & QGraphicsItem::ItemIsSelectable))
                return up;
            break;
        }
    }
    return nullptr;
}
} // namespace

void MainWindow::showCanvasMenu(const QPoint &globalPos, const QPointF &scenePos, bool byMouse)
{
    if (!m_scene)
        return;
    // Like every editor: a right click on an unselected object selects it
    // alone, on a selected one keeps the selection, on the page clears it.
    if (byMouse) {
        QGraphicsItem *hit = objectAt(m_scene, scenePos);
        if (!hit) {
            m_scene->clearSelection();
        } else if (!hit->isSelected()) {
            m_scene->clearSelection();
            hit->setSelected(true);
        }
    }
    updateArrangeActions();

    const QList<QGraphicsItem *> sel = m_scene->selectedItems();
    QList<NodeItem *> nodes;
    QList<LinkItem *> links;
    QList<AnnotationItem *> notes;
    for (QGraphicsItem *it : sel) {
        if (it->type() == NodeItem::Type) nodes << static_cast<NodeItem *>(it);
        else if (it->type() == LinkItem::Type) links << static_cast<LinkItem *>(it);
        else if (it->type() == AnnotationItem::Type) notes << static_cast<AnnotationItem *>(it);
    }
    const QMimeData *clip = QApplication::clipboard()->mimeData();
    const bool canPaste = clip && clip->hasFormat(DiagramScene::kFragmentMime);
    m_pasteAct->setEnabled(canPaste);
    m_pasteInAct->setEnabled(canPaste);

    QMenu menu(this);
    const QPointer<DiagramScene> scene = m_scene;

    if (nodes.isEmpty() && links.isEmpty() && notes.isEmpty()) {
        // The page: paste, select, add something here, zoom.
        menu.addAction(m_pasteAct);
        menu.addAction(m_pasteInAct);
        menu.addSeparator();
        menu.addAction(m_selAllAct);
        menu.addSeparator();
        menu.addAction(tr("Add &Text Here"), this, [this, scene, scenePos] {
            if (scene && scene == m_scene)
                editAnnotation(m_scene->addAnnotation(QStringLiteral("text"), scenePos));
        });
        menu.addAction(tr("Add Call&out Here"), this, [this, scene, scenePos] {
            if (scene && scene == m_scene)
                editAnnotation(m_scene->addAnnotation(QStringLiteral("callout"), scenePos));
        });
        menu.addSeparator();
        menu.addAction(m_zoomFitAct);
        menu.addAction(m_zoom100Act);
    } else {
        // What a double click does goes first.
        const bool single = sel.size() == 1 || m_scene->selectedUnitCount() == 1;
        if (sel.size() == 1 && notes.size() == 1) {
            AnnotationItem *a = notes.first();
            const QString id = a->data().id;
            if (a->kind() == QLatin1String("pageref")) {
                const QString target = a->target();
                menu.addAction(tr("&Go to Page"), this, [this, scene, target] {
                    if (scene && scene == m_scene)
                        goToPage(target, m_scene->pageInfo().pageId);
                });
            } else if (a->isCallout() && a->data().noteIndex >= 0) {
                const QString target = a->target();
                menu.addAction(tr("Edit &Note…"), this, [this, scene, target] {
                    if (!scene || scene != m_scene)
                        return;
                    QGraphicsItem *t = m_scene->itemById(target);
                    if (!t)
                        return;
                    m_scene->clearSelection();
                    t->setSelected(true);
                    showNotes();
                });
            } else if (!a->isPath()) {
                menu.addAction(a->isContainer() ? tr("Edit &Title…") : tr("Edit &Text…"), this,
                               [this, scene, id] {
                                   if (!scene || scene != m_scene)
                                       return;
                                   QGraphicsItem *it = m_scene->itemById(id);
                                   if (it && it->type() == AnnotationItem::Type)
                                       editAnnotation(static_cast<AnnotationItem *>(it));
                               });
            }
            menu.addSeparator();
        } else if (single && notes.isEmpty() && nodes.size() + links.size() == 1) {
            menu.addAction(m_notesAct);
            menu.addSeparator();
        }

        menu.addAction(m_cutAct);
        menu.addAction(m_copyAct);
        menu.addAction(m_pasteAct);
        menu.addAction(m_dupAct);
        menu.addAction(m_delAct);
        menu.addSeparator();

        menu.addMenu(m_orderMenu);
        if (m_scene->selectedUnitCount() >= 2)
            menu.addMenu(m_alignMenu);
        if (!nodes.isEmpty() || !notes.isEmpty())
            menu.addMenu(m_rotateMenu);
        if (m_groupAct->isEnabled())
            menu.addAction(m_groupAct);
        if (m_ungroupAct->isEnabled())
            menu.addAction(m_ungroupAct);
        if (!nodes.isEmpty() || !notes.isEmpty())
            menu.addAction(m_lockAct);
        menu.addSeparator();

        menu.addAction(m_copyFmtAct);
        menu.addAction(m_pasteFmtAct);
        if (nodes.size() == 1 && sel.size() == 1)
            menu.addAction(m_portsAct);
        menu.addSeparator();
        if (!nodes.isEmpty() || !links.isEmpty())
            menu.addAction(tr("&Files and Relations"), this, [this] {
                m_filesDock->show();
                m_filesDock->raise();
            });
        menu.addAction(tr("P&roperties"), this, [this] {
            m_propsDock->show();
            m_propsDock->raise();
        });
    }

    menu.exec(globalPos);
    // The menu bar's Paste stays available: it checks the clipboard itself.
    m_pasteAct->setEnabled(true);
    m_pasteInAct->setEnabled(true);
}

} // namespace netd
