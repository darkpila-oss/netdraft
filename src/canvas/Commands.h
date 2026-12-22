// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QHash>
#include <QPointF>
#include <QUndoCommand>
#include <functional>
#include <QVariantMap>

#include "canvas/NodeItem.h"
#include "core/Document.h"

namespace netd {

class DiagramScene;
class NodeItem;
class LinkItem;
class AnnotationItem;

// Every edit goes through a command so it can be undone.

class AddItemsCommand : public QUndoCommand {
public:
    AddItemsCommand(DiagramScene *scene, QList<NodeItem *> nodes, QList<LinkItem *> links,
                    const QString &text, QList<AnnotationItem *> anns = {});
    ~AddItemsCommand() override;
    void redo() override;
    void undo() override;

private:
    DiagramScene *m_scene;
    QList<NodeItem *> m_nodes;
    QList<LinkItem *> m_links;
    QList<AnnotationItem *> m_anns;
    bool m_inScene = false;
};

class DeleteItemsCommand : public QUndoCommand {
public:
    DeleteItemsCommand(DiagramScene *scene, QList<NodeItem *> nodes, QList<LinkItem *> links,
                       QList<AnnotationItem *> anns = {});
    ~DeleteItemsCommand() override;
    void redo() override;
    void undo() override;

private:
    DiagramScene *m_scene;
    QList<NodeItem *> m_nodes;
    QList<LinkItem *> m_links;
    QList<AnnotationItem *> m_anns;
    bool m_inScene = true;
};

class MoveNodesCommand : public QUndoCommand {
public:
    // alreadyApplied: the nodes are at `after` already (dragged with the mouse);
    // otherwise the first redo() moves them (align, distribute, nudge).
    MoveNodesCommand(QHash<QGraphicsItem *, QPointF> before, QHash<QGraphicsItem *, QPointF> after,
                     const QString &text = QString(), bool alreadyApplied = true);
    void redo() override;
    void undo() override;

private:
    QHash<QGraphicsItem *, QPointF> m_before, m_after;
    bool m_first = true;
};

// Label / properties edit on a node or a link.
class EditItemCommand : public QUndoCommand {
public:
    EditItemCommand(NodeItem *node, LinkItem *link, QString label, QVariantMap props);
    void redo() override;
    void undo() override;

private:
    void apply(const QString &label, const QVariantMap &props);
    NodeItem *m_node;
    LinkItem *m_link;
    QString m_oldLabel, m_newLabel;
    QVariantMap m_oldProps, m_newProps;
};

// Resize, rotate, flip, lock: before/after state per node.
class GeometryCommand : public QUndoCommand {
public:
    GeometryCommand(QHash<NodeItem *, NodeState> before, QHash<NodeItem *, NodeState> after,
                    const QString &text, bool alreadyApplied = false);
    void redo() override;
    void undo() override;

private:
    QHash<NodeItem *, NodeState> m_before, m_after;
    bool m_skipFirst;
};

// A small undoable change given as two functions.
class FunctionCommand : public QUndoCommand {
public:
    FunctionCommand(const QString &text, std::function<void()> redo, std::function<void()> undo)
        : QUndoCommand(text), m_redo(std::move(redo)), m_undo(std::move(undo)) {}
    void redo() override { m_redo(); }
    void undo() override { m_undo(); }

private:
    std::function<void()> m_redo, m_undo;
};

// Annotation box, text, target or style change.
class AnnotationStateCommand : public QUndoCommand {
public:
    AnnotationStateCommand(QHash<AnnotationItem *, Annotation> before, QHash<AnnotationItem *, Annotation> after,
                           const QString &text, bool alreadyApplied = false);
    void redo() override;
    void undo() override;

private:
    QHash<AnnotationItem *, Annotation> m_before, m_after;
    bool m_skipFirst;
};

// Link geometry, style or glue change (bend points, route, ends, line style).
class LinkStateCommand : public QUndoCommand {
public:
    LinkStateCommand(DiagramScene *scene, QHash<LinkItem *, Link> before, QHash<LinkItem *, Link> after,
                     const QString &text, bool alreadyApplied = false);
    void redo() override;
    void undo() override;

private:
    void apply(const QHash<LinkItem *, Link> &state);
    DiagramScene *m_scene;
    QHash<LinkItem *, Link> m_before, m_after;
    bool m_skipFirst;
};

// Replaces the whole set of ruler guides.
class GuidesCommand : public QUndoCommand {
public:
    GuidesCommand(DiagramScene *scene, QList<Guide> before, QList<Guide> after, const QString &text,
                  bool alreadyApplied = false);
    void redo() override;
    void undo() override;

private:
    DiagramScene *m_scene;
    QList<Guide> m_before, m_after;
    bool m_skipFirst;
};

// Stacking order change: new z value per node.
class RestackCommand : public QUndoCommand {
public:
    RestackCommand(QHash<QGraphicsItem *, qreal> before, QHash<QGraphicsItem *, qreal> after, const QString &text);
    void redo() override;
    void undo() override;

private:
    QHash<QGraphicsItem *, qreal> m_before, m_after;
};

// Snapshot of how nodes are grouped: node -> innermost group, group -> parent.
struct GroupingState {
    QHash<NodeItem *, QString> nodeGroup;
    QHash<QString, Group> groups;
};

class GroupingCommand : public QUndoCommand {
public:
    GroupingCommand(DiagramScene *scene, GroupingState before, GroupingState after, const QString &text);
    void redo() override;
    void undo() override;

private:
    DiagramScene *m_scene;
    GroupingState m_before, m_after;
};

// Replaces the notes of a node or a link. Consecutive typing in the same note
// merges into one undo step.
class EditNotesCommand : public QUndoCommand {
public:
    enum { Id = 0x4e4f };
    EditNotesCommand(NodeItem *node, LinkItem *link, QList<Note> notes, bool typing);
    void redo() override;
    void undo() override;
    int id() const override { return Id; }
    bool mergeWith(const QUndoCommand *other) override;

private:
    void apply(const QList<Note> &notes);
    NodeItem *m_node;
    LinkItem *m_link;
    QList<Note> m_old, m_new;
    bool m_typing;
};

} // namespace netd
