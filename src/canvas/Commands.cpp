// SPDX-License-Identifier: GPL-3.0-or-later
#include "canvas/Commands.h"
#include "canvas/AnnotationItem.h"
#include "canvas/DiagramScene.h"
#include "canvas/LinkItem.h"
#include "canvas/NodeItem.h"

namespace netd {

static void insertItems(DiagramScene *scene, const QList<NodeItem *> &nodes, const QList<LinkItem *> &links,
                        const QList<AnnotationItem *> &anns = {})
{
    for (AnnotationItem *a : anns)
        scene->addItem(a);
    for (NodeItem *n : nodes)
        scene->addItem(n);
    for (LinkItem *l : links) {
        scene->addItem(l);
        l->attach();
    }
    emit scene->documentChanged();
}

static void takeItems(DiagramScene *scene, const QList<NodeItem *> &nodes, const QList<LinkItem *> &links,
                      const QList<AnnotationItem *> &anns = {})
{
    scene->releaseItems(nodes, links, anns);   // a drag must not keep pointers to them
    for (AnnotationItem *a : anns)
        scene->removeItem(a);
    for (LinkItem *l : links) {
        l->detach();
        scene->removeItem(l);
    }
    for (NodeItem *n : nodes)
        scene->removeItem(n);
    emit scene->documentChanged();
}

AddItemsCommand::AddItemsCommand(DiagramScene *scene, QList<NodeItem *> nodes,
                                 QList<LinkItem *> links, const QString &text, QList<AnnotationItem *> anns)
    : QUndoCommand(text), m_scene(scene), m_nodes(std::move(nodes)), m_links(std::move(links)),
      m_anns(std::move(anns))
{
}

AddItemsCommand::~AddItemsCommand()
{
    if (!m_inScene) {
        qDeleteAll(m_links);
        qDeleteAll(m_nodes);
        qDeleteAll(m_anns);
    }
}

void AddItemsCommand::redo() { insertItems(m_scene, m_nodes, m_links, m_anns); m_inScene = true; }
void AddItemsCommand::undo() { takeItems(m_scene, m_nodes, m_links, m_anns); m_inScene = false; }

DeleteItemsCommand::DeleteItemsCommand(DiagramScene *scene, QList<NodeItem *> nodes, QList<LinkItem *> links,
                                       QList<AnnotationItem *> anns)
    : QUndoCommand(QObject::tr("Delete")), m_scene(scene), m_nodes(std::move(nodes)), m_anns(std::move(anns))
{
    // Deleting a node also deletes every link glued to it.
    for (NodeItem *n : m_nodes)
        for (LinkItem *l : n->links())
            if (!links.contains(l))
                links.append(l);
    m_links = std::move(links);
}

DeleteItemsCommand::~DeleteItemsCommand()
{
    if (!m_inScene) {
        qDeleteAll(m_links);
        qDeleteAll(m_nodes);
        qDeleteAll(m_anns);
    }
}

void DeleteItemsCommand::redo() { takeItems(m_scene, m_nodes, m_links, m_anns); m_inScene = false; }
void DeleteItemsCommand::undo() { insertItems(m_scene, m_nodes, m_links, m_anns); m_inScene = true; }

static void notifyChanged(QGraphicsItem *item)
{
    if (auto *s = item ? qobject_cast<DiagramScene *>(item->scene()) : nullptr)
        emit s->documentChanged();
}

MoveNodesCommand::MoveNodesCommand(QHash<QGraphicsItem *, QPointF> before, QHash<QGraphicsItem *, QPointF> after,
                                   const QString &text, bool alreadyApplied)
    : QUndoCommand(text.isEmpty() ? QObject::tr("Move") : text),
      m_before(std::move(before)), m_after(std::move(after)), m_first(alreadyApplied)
{
}

void MoveNodesCommand::redo()
{
    if (m_first) { m_first = false; return; }  // already moved by the mouse
    for (auto it = m_after.cbegin(); it != m_after.cend(); ++it)
        it.key()->setPos(it.value());
    // Links around the moved devices are routed again, panels refresh.
    if (!m_after.isEmpty()) notifyChanged(m_after.cbegin().key());
}

void MoveNodesCommand::undo()
{
    for (auto it = m_before.cbegin(); it != m_before.cend(); ++it)
        it.key()->setPos(it.value());
    if (!m_before.isEmpty()) notifyChanged(m_before.cbegin().key());
}

EditItemCommand::EditItemCommand(NodeItem *node, LinkItem *link, QString label, QVariantMap props)
    : QUndoCommand(QObject::tr("Edit properties")), m_node(node), m_link(link),
      m_newLabel(std::move(label)), m_newProps(std::move(props))
{
    if (m_node) {
        m_oldLabel = m_node->data().label;
        m_oldProps = m_node->data().properties;
    } else {
        m_oldLabel = m_link->data().label;
        m_oldProps = m_link->data().properties;
    }
}

void EditItemCommand::apply(const QString &label, const QVariantMap &props)
{
    if (m_node) {
        m_node->setLabel(label);
        m_node->setProperties(props);
    } else {
        m_link->setLabel(label);
        m_link->setProperties(props);
    }
    // Panels (properties, files, relations) and the relation lines follow,
    // also on undo and redo.
    notifyChanged(m_node ? static_cast<QGraphicsItem *>(m_node) : m_link);
}

void EditItemCommand::redo() { apply(m_newLabel, m_newProps); }
void EditItemCommand::undo() { apply(m_oldLabel, m_oldProps); }


GeometryCommand::GeometryCommand(QHash<NodeItem *, NodeState> before, QHash<NodeItem *, NodeState> after,
                                 const QString &text, bool alreadyApplied)
    : QUndoCommand(text), m_before(std::move(before)), m_after(std::move(after)), m_skipFirst(alreadyApplied)
{
}

void GeometryCommand::redo()
{
    if (m_skipFirst) { m_skipFirst = false; return; }
    for (auto it = m_after.cbegin(); it != m_after.cend(); ++it)
        it.key()->setState(it.value());
    if (!m_after.isEmpty()) notifyChanged(m_after.cbegin().key());
}

void GeometryCommand::undo()
{
    for (auto it = m_before.cbegin(); it != m_before.cend(); ++it)
        it.key()->setState(it.value());
    if (!m_before.isEmpty()) notifyChanged(m_before.cbegin().key());
}

AnnotationStateCommand::AnnotationStateCommand(QHash<AnnotationItem *, Annotation> before,
                                               QHash<AnnotationItem *, Annotation> after, const QString &text,
                                               bool alreadyApplied)
    : QUndoCommand(text), m_before(std::move(before)), m_after(std::move(after)), m_skipFirst(alreadyApplied)
{
}

void AnnotationStateCommand::redo()
{
    if (m_skipFirst) { m_skipFirst = false; return; }
    for (auto it = m_after.cbegin(); it != m_after.cend(); ++it)
        it.key()->setData(it.value());
    if (!m_after.isEmpty()) notifyChanged(m_after.cbegin().key());
}

void AnnotationStateCommand::undo()
{
    for (auto it = m_before.cbegin(); it != m_before.cend(); ++it)
        it.key()->setData(it.value());
    if (!m_before.isEmpty()) notifyChanged(m_before.cbegin().key());
}

LinkStateCommand::LinkStateCommand(DiagramScene *scene, QHash<LinkItem *, Link> before,
                                   QHash<LinkItem *, Link> after, const QString &text, bool alreadyApplied)
    : QUndoCommand(text), m_scene(scene), m_before(std::move(before)), m_after(std::move(after)),
      m_skipFirst(alreadyApplied)
{
}

void LinkStateCommand::apply(const QHash<LinkItem *, Link> &state)
{
    for (auto it = state.cbegin(); it != state.cend(); ++it) {
        NodeItem *a = m_scene->nodeById(it.value().fromNode), *b = m_scene->nodeById(it.value().toNode);
        if (a && b)
            it.key()->setData(it.value(), a, b);
    }
    emit m_scene->documentChanged();
}

void LinkStateCommand::redo()
{
    if (m_skipFirst) { m_skipFirst = false; return; }
    apply(m_after);
}

void LinkStateCommand::undo() { apply(m_before); }

GuidesCommand::GuidesCommand(DiagramScene *scene, QList<Guide> before, QList<Guide> after,
                             const QString &text, bool alreadyApplied)
    : QUndoCommand(text), m_scene(scene), m_before(std::move(before)), m_after(std::move(after)),
      m_skipFirst(alreadyApplied)
{
}

void GuidesCommand::redo()
{
    if (m_skipFirst) { m_skipFirst = false; return; }
    m_scene->setGuides(m_after);
}

void GuidesCommand::undo() { m_scene->setGuides(m_before); }

RestackCommand::RestackCommand(QHash<QGraphicsItem *, qreal> before, QHash<QGraphicsItem *, qreal> after,
                               const QString &text)
    : QUndoCommand(text), m_before(std::move(before)), m_after(std::move(after))
{
}

void RestackCommand::redo()
{
    for (auto it = m_after.cbegin(); it != m_after.cend(); ++it)
        it.key()->setZValue(it.value());
    if (!m_after.isEmpty()) notifyChanged(m_after.cbegin().key());
}

void RestackCommand::undo()
{
    for (auto it = m_before.cbegin(); it != m_before.cend(); ++it)
        it.key()->setZValue(it.value());
    if (!m_before.isEmpty()) notifyChanged(m_before.cbegin().key());
}

GroupingCommand::GroupingCommand(DiagramScene *scene, GroupingState before, GroupingState after,
                                 const QString &text)
    : QUndoCommand(text), m_scene(scene), m_before(std::move(before)), m_after(std::move(after))
{
}

void GroupingCommand::redo() { m_scene->setGroupingState(m_after); }
void GroupingCommand::undo() { m_scene->setGroupingState(m_before); }

EditNotesCommand::EditNotesCommand(NodeItem *node, LinkItem *link, QList<Note> notes, bool typing)
    : QUndoCommand(QObject::tr("Edit notes")), m_node(node), m_link(link),
      m_old(node ? node->notes() : link->notes()), m_new(std::move(notes)), m_typing(typing)
{
}

void EditNotesCommand::apply(const QList<Note> &notes)
{
    if (m_node) {
        m_node->setNotes(notes);
        notifyChanged(m_node);
    } else {
        m_link->setNotes(notes);
        notifyChanged(m_link);
    }
}

void EditNotesCommand::redo() { apply(m_new); }
void EditNotesCommand::undo() { apply(m_old); }

bool EditNotesCommand::mergeWith(const QUndoCommand *other)
{
    const auto *o = static_cast<const EditNotesCommand *>(other);
    if (!m_typing || !o->m_typing || o->m_node != m_node || o->m_link != m_link)
        return false;
    m_new = o->m_new;
    return true;
}

} // namespace netd
