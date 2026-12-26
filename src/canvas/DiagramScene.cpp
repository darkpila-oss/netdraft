// SPDX-License-Identifier: GPL-3.0-or-later
#include "canvas/DiagramScene.h"
#include "core/Layout.h"
#include "core/LabelLayout.h"
#include "core/DrawShapes.h"
#include "canvas/AnnotationItem.h"
#include "canvas/Commands.h"
#include "canvas/GuideItem.h"
#include "canvas/LinkItem.h"
#include "canvas/MapLayer.h"
#include "canvas/NodeItem.h"
#include "canvas/RelationsItem.h"
#include "stencils/StencilLibrary.h"

#include <QClipboard>
#include <QFontMetricsF>
#include <QGraphicsLineItem>
#include <QGraphicsView>
#include <QJsonDocument>
#include <QGraphicsSceneDragDropEvent>
#include <QGraphicsSceneMouseEvent>
#include <QKeyEvent>
#include <QTimer>
#include <QMimeData>
#include <QPainter>
#include <QPointer>
#include <QUndoStack>
#include <QtMath>
#include <cmath>
#include <optional>

namespace netd {

DiagramScene::DiagramScene(QUndoStack *undo, QObject *parent)
    : QGraphicsScene(parent), m_undo(undo)
{
    m_shapeStyle = makeAnnotation(QStringLiteral("shape")).style;
    m_pathStyle = makeAnnotation(QStringLiteral("path")).style;
    setSceneRect(-2000, -2000, 4000, 4000);
    setBackgroundBrush(QColor(0xf8, 0xfa, 0xfc));
    connect(this, &QGraphicsScene::selectionChanged, this, &DiagramScene::syncGroupSelection);
    // Shapes moved, resized or added can block other routes: re-route once
    // per burst of changes.
    m_rerouteTimer = new QTimer(this);
    m_rerouteTimer->setSingleShot(true);
    m_rerouteTimer->setInterval(0);
    connect(m_rerouteTimer, &QTimer::timeout, this, &DiagramScene::rerouteAll);
    connect(this, &DiagramScene::documentChanged, m_rerouteTimer, qOverload<>(&QTimer::start));
    m_relationsTimer = new QTimer(this);
    m_relationsTimer->setSingleShot(true);
    m_relationsTimer->setInterval(0);
    connect(m_relationsTimer, &QTimer::timeout, this, &DiagramScene::refreshRelations);
    connect(this, &DiagramScene::documentChanged, m_relationsTimer, qOverload<>(&QTimer::start));
    // Connection points edited in the Shapes panel: links follow at once.
    connect(&StencilLibrary::instance(), &StencilLibrary::portsChanged, this, [this](const QString &id) {
        bool any = false;
        for (QGraphicsItem *it : items())
            if (it->type() == NodeItem::Type && static_cast<NodeItem *>(it)->data().stencilId == id) {
                it->update();
                any = true;
            }
        if (any)
            m_rerouteTimer->start();
    });
}

DiagramScene::~DiagramScene()
{
    // QGraphicsScene's destructor deletes the items, which emits selection
    // changes while they are half destroyed: stop reacting before that.
    disconnect();
    m_syncingSelection = true;
}

NodeItem *DiagramScene::createNode(const Node &n)
{
    auto *item = new NodeItem(n);
    item->setShowPorts(m_mode == Mode::Connect);
    item->setFlag(QGraphicsItem::ItemIsMovable, m_mode == Mode::Select && !item->isLocked());
    // Group outlines are drawn in the foreground: repaint them as members move.
    auto refresh = [this, item] {
        if (!item->group().isEmpty() && item->isSelected())
            update();
        for (QGraphicsItem *it : items())
            if (it->type() == AnnotationItem::Type && static_cast<AnnotationItem *>(it)->target() == item->id())
                static_cast<AnnotationItem *>(it)->targetChanged();
    };
    connect(item, &QGraphicsObject::xChanged, this, refresh);
    connect(item, &QGraphicsObject::yChanged, this, refresh);
    return item;
}

QList<NodeItem *> DiagramScene::allNodes() const
{
    QList<NodeItem *> out;
    for (QGraphicsItem *it : items())
        if (it->type() == NodeItem::Type)
            out << static_cast<NodeItem *>(it);
    return out;
}

QPointF DiagramScene::snapPoint(const QPointF &p) const
{
    if (!m_snap)
        return p;
    return {qRound(p.x() / kGrid) * kGrid, qRound(p.y() / kGrid) * kGrid};
}

qreal DiagramScene::viewZoom() const
{
    const QList<QGraphicsView *> vs = views();
    return vs.isEmpty() ? 1.0 : vs.first()->transform().m11();
}

QPointF DiagramScene::constrainDrag(const QGraphicsItem *node, const QPointF &proposed) const
{
    // Only interactive drags are constrained; programmatic moves (load, undo,
    // align) keep exact positions.
    if (!m_dragAnchor || !m_pressPositions.contains(const_cast<QGraphicsItem *>(node)))
        return proposed;
    const QPointF start = m_pressPositions.value(const_cast<QGraphicsItem *>(node));
    const QPointF raw = proposed - start;
    if (raw == m_cacheRaw)
        return start + m_cacheDelta;

    // Grid: the grabbed shape snaps, the others follow by the same offset.
    const QPointF anchorStart = m_pressPositions.value(m_dragAnchor);
    QPointF delta = snapPoint(anchorStart + raw) - anchorStart;
    m_snapLines.clear();

    if (m_smartGuides || m_guidesVisible) {
        // Dynamic guides: edges and centres of the moving box against those
        // of the other shapes and the ruler guides. Beats the grid when close.
        const QRectF box = m_pressBounds.translated(raw);
        const qreal tol = 6.0 / qMax(viewZoom(), 0.05);
        QList<QRectF> others;
        if (m_smartGuides)
            for (QGraphicsItem *it : items())
                if ((it->type() == NodeItem::Type || it->type() == AnnotationItem::Type) && it->isVisible()
                    && !m_pressPositions.contains(it) && !m_carried.contains(it))
                    others << itemRect(it);
        QList<qreal> guideX, guideY;
        if (m_guidesVisible)
            for (GuideItem *g : guideItems())
                (g->orientation() == Qt::Vertical ? guideX : guideY) << g->position();

        auto best = [&](bool horiz) {
            const qreal mine[3] = {horiz ? box.left() : box.top(), horiz ? box.center().x() : box.center().y(),
                                   horiz ? box.right() : box.bottom()};
            qreal bestDist = tol + 1, bestShift = 0, bestAt = 0;
            QRectF bestRect;
            auto consider = [&](qreal target, const QRectF &r) {
                for (qreal m : mine) {
                    const qreal d = qAbs(target - m);
                    if (d < bestDist) { bestDist = d; bestShift = target - m; bestAt = target; bestRect = r; }
                }
            };
            for (const QRectF &r : others) {
                if (horiz) { consider(r.left(), r); consider(r.center().x(), r); consider(r.right(), r); }
                else       { consider(r.top(), r); consider(r.center().y(), r); consider(r.bottom(), r); }
            }
            for (qreal g : (horiz ? guideX : guideY))
                consider(g, QRectF());
            if (bestDist > tol)
                return false;
            if (horiz) {
                delta.setX(raw.x() + bestShift);
                const QRectF b = box.translated(bestShift, 0);
                const QRectF span = bestRect.isNull() ? b : b.united(bestRect);
                m_snapLines << QLineF(bestAt, span.top() - 8, bestAt, span.bottom() + 8);
            } else {
                delta.setY(raw.y() + bestShift);
                const QRectF b = box.translated(0, bestShift);
                const QRectF span = bestRect.isNull() ? b : b.united(bestRect);
                m_snapLines << QLineF(span.left() - 8, bestAt, span.right() + 8, bestAt);
            }
            return true;
        };
        best(true);
        best(false);
        // Lines are drawn in the foreground, which Qt does not repaint by itself.
        const_cast<DiagramScene *>(this)->update();
    }
    m_cacheRaw = raw;
    m_cacheDelta = delta;
    return start + delta;
}

void DiagramScene::clearInteraction()
{
    if (m_rubberLine) {
        delete m_rubberLine;
        m_rubberLine = nullptr;
        showAllPorts(m_mode == Mode::Connect);
    }
    // Qt keeps moving the items it grabbed at press: without our press
    // positions that movement could not be undone.
    if (QGraphicsItem *g = mouseGrabberItem(); g && m_pressPositions.contains(g))
        g->ungrabMouse();
    m_connectFrom = nullptr;
    m_connectFromPort = -1;
    m_handleNode = nullptr;
    m_handle = -1;
    m_annDrag = nullptr;
    m_annHandle = -1;
    m_linkDrag = nullptr;
    m_linkHandleKind = 0;
    m_linkHandleIndex = -1;
    m_linkMoved = false;
    m_pressPositions.clear();
    m_dragAnchor = nullptr;
    m_dragMoved = false;
    m_carried.clear();
    m_carrier = nullptr;
    if (!m_snapLines.isEmpty()) {
        m_snapLines.clear();
        update();
    }
}

void DiagramScene::cancelInteraction()
{
    NodeItem *node = m_handleNode;
    AnnotationItem *ann = m_annDrag;
    LinkItem *link = m_linkDrag;
    QHash<QGraphicsItem *, QPointF> back;
    if (m_dragMoved) {
        back = m_pressPositions;
        back.insert(m_carried);
    }
    clearInteraction();   // first: positions set during a drag are snapped
    if (node)
        node->setState(m_handleStart);
    if (ann)
        ann->setData(m_annStart);
    if (link)
        link->setData(m_linkOriginal, link->fromNode(), link->toNode());
    for (auto it = back.cbegin(); it != back.cend(); ++it)
        it.key()->setPos(it.value());
}

void DiagramScene::finishInteraction()
{
    if (m_annDrag)
        commitAnnotationDrag();
    if (m_handleNode)
        commitHandleDrag();
    if (m_linkDrag && m_linkHandleKind != LinkItem::Handle::FromEnd && m_linkHandleKind != LinkItem::Handle::ToEnd)
        finishLinkDrag({});
    if (m_dragMoved)
        commitMove();
    clearInteraction();
}

void DiagramScene::releaseItems(const QList<NodeItem *> &nodes, const QList<LinkItem *> &links,
                                const QList<AnnotationItem *> &anns)
{
    auto held = [this](QGraphicsItem *it) { return m_pressPositions.contains(it) || m_carried.contains(it); };
    bool hit = false;
    for (NodeItem *n : nodes) {
        hit |= n == m_connectFrom || n == m_handleNode || held(n)
               || (m_linkDrag && (n == m_linkDrag->fromNode() || n == m_linkDrag->toNode()));
        if (n == m_primary)
            m_primary = nullptr;
    }
    for (LinkItem *l : links)
        hit |= l == m_linkDrag;
    for (AnnotationItem *a : anns)
        hit |= a == m_annDrag || held(a);
    if (hit)
        cancelInteraction();
}

// Whether bringing the page to `target` changes or removes what the user is dragging.
bool DiagramScene::touchesInteraction(const Document &target) const
{
    QSet<QGraphicsItem *> held;
    for (auto it = m_pressPositions.cbegin(); it != m_pressPositions.cend(); ++it) held.insert(it.key());
    for (auto it = m_carried.cbegin(); it != m_carried.cend(); ++it) held.insert(it.key());
    if (m_handleNode) held.insert(m_handleNode);
    if (m_annDrag) held.insert(m_annDrag);
    if (m_connectFrom) held.insert(m_connectFrom);
    for (QGraphicsItem *item : std::as_const(held)) {
        bool same = false;
        if (item->type() == NodeItem::Type) {
            auto *n = static_cast<NodeItem *>(item);
            for (const Node &t : target.nodes)
                if (t.id == n->id()) {
                    const NodeState now = n->state();
                    NodeState then = now;
                    then.pos = t.pos;
                    then.size = t.size;
                    then.rotation = t.rotation;
                    then.flipH = t.flipH;
                    then.flipV = t.flipV;
                    then.locked = t.locked;
                    same = now == then;
                    break;
                }
        } else if (item->type() == AnnotationItem::Type) {
            const Annotation now = static_cast<AnnotationItem *>(item)->data();
            for (const Annotation &t : target.annotations)
                if (t.id == now.id) {
                    same = t.text == now.text && t.rect == now.rect && t.points == now.points && t.style == now.style
                           && t.z == now.z && t.target == now.target;
                    break;
                }
        }
        if (!same)
            return true;
    }
    if (!m_linkDrag)
        return false;
    const Link now = m_linkDrag->data();
    auto hasNode = [&target](const QString &id) {
        return std::any_of(target.nodes.cbegin(), target.nodes.cend(), [&id](const Node &n) { return n.id == id; });
    };
    for (const Link &t : target.links)
        if (t.id == now.id)
            return !(hasNode(now.fromNode) && hasNode(now.toNode) && t.label == now.label
                     && t.properties == now.properties && t.notes == now.notes && t.route == now.route
                     && t.waypoints == now.waypoints && t.style == now.style && t.labelT == now.labelT
                     && t.labelSide == now.labelSide && t.fromIfAt == now.fromIfAt && t.toIfAt == now.toIfAt
                     && t.fromPort == now.fromPort && t.toPort == now.toPort);
    return true;
}

void DiagramScene::commitAnnotationDrag()
{
    AnnotationItem *a = m_annDrag;
    m_annDrag = nullptr;
    const Annotation now = a->data();
    if (now.rect != m_annStart.rect || now.points != m_annStart.points)
        m_undo->push(new AnnotationStateCommand({{a, m_annStart}}, {{a, now}}, tr("Resize"), true));
    emit documentChanged();
}

void DiagramScene::commitHandleDrag()
{
    NodeItem *n = m_handleNode;
    m_handleNode = nullptr;
    const NodeState now = n->state();
    if (!(now == m_handleStart))
        m_undo->push(new GeometryCommand({{n, m_handleStart}}, {{n, now}},
                                         m_handle == NodeItem::Rotate ? tr("Rotate") : tr("Resize"), true));
    emit documentChanged();
}

void DiagramScene::commitMove()
{
    QHash<QGraphicsItem *, QPointF> before = m_pressPositions, after;
    before.insert(m_carried);
    bool moved = false;
    for (auto it = before.cbegin(); it != before.cend(); ++it) {
        after.insert(it.key(), it.key()->pos());
        moved |= it.key()->pos() != it.value();
    }
    if (moved) {
        m_undo->push(new MoveNodesCommand(before, after));
        emit documentChanged();
    }
}

void DiagramScene::setMode(Mode m)
{
    finishInteraction();
    if (m_drawing)
        cancelDrawing();
    m_mode = m;
    if (isDrawingMode(m)) {
        const QCursor cross(Qt::CrossCursor);
        setViewCursor(&cross);
        m_handleCursor = false;
    } else {
        setViewCursor(nullptr);
    }
    showAllPorts(m == Mode::Connect);
    for (QGraphicsItem *it : items())
        if (it->type() == NodeItem::Type)
            it->setFlag(QGraphicsItem::ItemIsMovable,
                        m == Mode::Select && !static_cast<NodeItem *>(it)->isLocked());
    updateHandles();
}

void DiagramScene::showAllPorts(bool show)
{
    for (QGraphicsItem *it : items())
        if (it->type() == NodeItem::Type)
            static_cast<NodeItem *>(it)->setShowPorts(show);
}

void DiagramScene::drawBackground(QPainter *p, const QRectF &rect)
{
    if (m_drawingAsBackground) {
        // Drawn behind another page: only the items count, and its map.
        MapTiles::instance().paint(p, rect, m_page.map, viewScale(p), !m_printMode);
        return;
    }
    if (m_printMode) {
        p->fillRect(rect, Qt::white);
        MapTiles::instance().paint(p, rect, m_page.map, viewScale(p), false);
    } else {
        const QSizeF paper = m_page.setup.size();
        if (!paper.isEmpty()) {
            // The sheet: white paper on a grey desk.
            p->fillRect(rect, QColor(0xe2, 0xe8, 0xf0));
            const QRectF sheet(QPointF(0, 0), paper);
            p->fillRect(sheet.translated(4, 4), QColor(0, 0, 0, 30));
            p->fillRect(sheet, QColor(0xf8, 0xfa, 0xfc));
            p->setPen(QPen(QColor(0x94, 0xa3, 0xb8), 0));
            p->drawRect(sheet);
        } else {
            QGraphicsScene::drawBackground(p, rect);
        }
        MapTiles::instance().paint(p, rect, m_page.map, viewScale(p));
        constexpr qreal step = 20;
        // No dot grid over a map, and none when too zoomed out (it would be noise).
        if (!m_page.map.enabled && step * p->worldTransform().m11() >= 6) {   // too zoomed out: the grid would be noise
            p->setPen(QPen(QColor(0xcb, 0xd5, 0xe1), 0));
            const qreal left = std::floor(rect.left() / step) * step;
            const qreal top = std::floor(rect.top() / step) * step;
            // Counted first: far from the origin x + step may round back to x.
            const qreal nx = std::ceil((rect.right() - left) / step), ny = std::ceil((rect.bottom() - top) / step);
            QVector<QPointF> dots;
            if (nx > 0 && ny > 0 && nx * ny <= 4e6) {
                dots.reserve(qsizetype(nx * ny));
                for (int i = 0; i < int(nx); ++i)
                    for (int j = 0; j < int(ny); ++j)
                        dots.append({left + i * step, top + j * step});
            }
            p->drawPoints(dots.constData(), int(dots.size()));
        }
    }
    if (m_bgScene && m_bgScene != this) {
        // The background page shows through, faded a little on screen.
        p->save();
        if (!m_printMode)
            p->setOpacity(0.55);
        const bool wasPrint = m_bgScene->m_printMode;
        m_bgScene->setPrintMode(m_printMode);
        m_bgScene->m_drawingAsBackground = true;
        m_bgScene->render(p, rect, rect, Qt::IgnoreAspectRatio);
        m_bgScene->m_drawingAsBackground = false;
        m_bgScene->setPrintMode(wasPrint);
        p->restore();
    }
}


NodeItem *DiagramScene::addNodeFromStencil(const QString &stencilId, const QPointF &center)
{
    const Stencil *s = StencilLibrary::instance().find(stencilId);
    Node n;
    n.id = Document::newId();
    n.stencilId = stencilId;
    n.size = s ? s->defaultSize : QSizeF(64, 64);
    n.label = (s ? s->name : QStringLiteral("Node")) + QString::number(++m_nodeCounter);
    n.pos = snapPoint(center - QPointF(n.size.width() / 2, n.size.height() / 2));
    n.layer = m_activeLayer;
    if (s) {
        // The shape's metadata comes along as the device's fields: vendor and
        // model into their own fields, the rest as custom fields.
        for (auto it = s->metadata.cbegin(); it != s->metadata.cend(); ++it) {
            const QString key = it.key().toLower(), value = it.value().toString().trimmed();
            if (value.isEmpty())
                continue;
            QString target = it.key();
            if (key == QLatin1String("vendor") || key == QLatin1String("manufacturer") || key == QLatin1String("produttore"))
                target = QStringLiteral("vendor");
            else if (key == QLatin1String("model") || key == QLatin1String("modello") || key == QLatin1String("product number"))
                target = QStringLiteral("model");
            if (!n.properties.contains(target))
                n.properties.insert(target, value);
        }
    }
    qreal top = 0;
    for (NodeItem *other : allNodes())
        top = qMax(top, other->zValue());
    n.z = top + 1;
    NodeItem *item = createNode(n);
    m_undo->push(new AddItemsCommand(this, {item}, {}, tr("Add %1").arg(s ? s->name : "node")));
    clearSelection();
    item->setSelected(true);
    return item;
}

void DiagramScene::dragEnterEvent(QGraphicsSceneDragDropEvent *e)
{
    e->setAccepted(e->mimeData()->hasFormat(StencilLibrary::kMimeType));
}

void DiagramScene::dragMoveEvent(QGraphicsSceneDragDropEvent *e)
{
    e->setAccepted(e->mimeData()->hasFormat(StencilLibrary::kMimeType));
}

void DiagramScene::dropEvent(QGraphicsSceneDragDropEvent *e)
{
    const QString id = QString::fromUtf8(e->mimeData()->data(StencilLibrary::kMimeType));
    addNodeFromStencil(id, e->scenePos());
    e->setDropAction(Qt::CopyAction);   // the palette keeps its shape
    e->accept();
}

NodeItem *DiagramScene::nodeAt(const QPointF &scenePos) const
{
    for (QGraphicsItem *it : items(scenePos))
        if (it->type() == NodeItem::Type)
            return static_cast<NodeItem *>(it);
    return nullptr;
}

NodeItem *DiagramScene::linkTargetAt(const QPointF &scenePos, int *port, const NodeItem *exclude) const
{
    NodeItem *under = nodeAt(scenePos);
    const bool onBody = under && under->bodySceneRect().contains(scenePos);
    NodeItem *best = nullptr;
    qreal bestDist = 12.0 / qMax(viewZoom(), 0.05);
    *port = -1;
    for (NodeItem *n : allNodes()) {
        if (n == exclude || !n->isVisible())
            continue;
        // Points covered by the body of the shape under the pointer do not count.
        if (onBody && n != under && n->zValue() <= under->zValue())
            continue;
        const int p = n->nearestPort(scenePos);
        const qreal d = p >= 0 ? n->portDistance(p, scenePos) : bestDist + 1;
        if (d < bestDist || (d <= bestDist && (!best || n == under))) {
            bestDist = d;
            best = n;
            *port = p;
        }
    }
    return best ? best : under;
}

void DiagramScene::mousePressEvent(QGraphicsSceneMouseEvent *e)
{
    if (isDrawingMode(m_mode)) {
        const QPointF pt = drawPoint(e->scenePos(), e->modifiers());
        if (m_mode == Mode::Polyline) {
            if (e->button() == Qt::RightButton) {
                finishPolyline();
            } else if (e->button() == Qt::LeftButton) {
                if (!m_drawing) {
                    m_drawing = true;
                    m_drawPoints = {pt};
                } else if (m_drawPoints.size() >= 3
                           && QLineF(m_drawPoints.first(), e->scenePos()).length() <= 8 / qMax(viewZoom(), 0.05)) {
                    // Back on the first corner: a closed polygon.
                    const QList<QPointF> pts = m_drawPoints;
                    m_drawing = false;
                    m_previewOn = false;
                    m_drawPoints.clear();
                    addPath(pts, true, false);
                    endDrawingMode();
                    return;
                } else if (QLineF(m_drawPoints.last(), pt).length() > 0.5) {
                    m_drawPoints << pt;
                }
                updateDrawPreview(e->scenePos(), e->modifiers());
            }
            e->accept();
            return;
        }
        if (e->button() == Qt::LeftButton) {
            m_drawing = true;
            m_drawStart = m_mode == Mode::Freehand ? e->scenePos() : pt;
            m_drawPoints = {m_drawStart};
            updateDrawPreview(e->scenePos(), e->modifiers());
        } else if (e->button() == Qt::RightButton) {
            cancelDrawing();
            endDrawingMode();
        }
        e->accept();
        return;
    }
    if (m_mode == Mode::Text && e->button() == Qt::LeftButton) {
        AnnotationItem *a = addAnnotation(QStringLiteral("text"), snapPoint(e->scenePos()));
        emit editAnnotationRequested(a);
        return;
    }
    if (m_mode == Mode::Connect && e->button() == Qt::LeftButton) {
        m_connectFrom = linkTargetAt(e->scenePos(), &m_connectFromPort);
        if (m_connectFrom) {
            if (m_connectFromPort < 0)
                m_connectFromPort = m_connectFrom->nearestPort(e->scenePos());
            const QPointF start = m_connectFrom->portScenePos(m_connectFromPort);
            m_rubberLine = addLine(QLineF(start, e->scenePos()),
                                   QPen(QColor(0x25, 0x63, 0xeb), 1.5, Qt::DashLine));
            m_rubberLine->setZValue(10);
        }
        return;
    }
    // Resize / rotate handles of the single selected node come first.
    if (e->button() == Qt::LeftButton) {
        for (NodeItem *n : selectedNodes()) {
            const int h = n->handleAt(e->scenePos(), viewZoom());
            if (h != NodeItem::NoHandle) {
                beginHandleDrag(n, h, e->scenePos());
                e->accept();
                return;
            }
        }
        for (AnnotationItem *a : selectedAnnotations()) {
            const int h = a->handleAt(e->scenePos(), viewZoom());
            if (h >= 0) {
                m_annDrag = a;
                m_annHandle = h;
                m_annStart = a->data();
                e->accept();
                return;
            }
        }
        for (LinkItem *l : selectedLinks()) {
            const LinkItem::Handle h = l->handleAt(e->scenePos(), viewZoom());
            if (h.kind != LinkItem::Handle::None) {
                m_linkDrag = l;
                m_linkHandleKind = h.kind;
                m_linkHandleIndex = h.index;
                m_linkStart = l->data();
                m_linkOriginal = m_linkStart;
                m_linkMoved = false;
                m_linkStartPoints = l->points();
                e->accept();
                return;
            }
        }
    }
    m_dragAnchor = nullptr;
    m_dragMoved = false;
    QGraphicsScene::mousePressEvent(e);
    m_pressPositions.clear();
    m_carried.clear();
    m_carrier = nullptr;
    m_pressBounds = QRectF();
    for (QGraphicsItem *it : selectedItems()) {
        if ((it->type() != NodeItem::Type && it->type() != AnnotationItem::Type) || itemLocked(it))
            continue;
        m_pressPositions.insert(it, it->pos());
        m_pressBounds = m_pressBounds.isNull() ? itemRect(it) : m_pressBounds.united(itemRect(it));
    }
    // Containers carry what lies inside them.
    for (auto it = m_pressPositions.cbegin(); it != m_pressPositions.cend(); ++it)
        if (it.key()->type() == AnnotationItem::Type && static_cast<AnnotationItem *>(it.key())->isContainer()) {
            m_carrier = static_cast<AnnotationItem *>(it.key());
            for (QGraphicsItem *m : containerMembers(m_carrier))
                if (!m_pressPositions.contains(m) && !itemLocked(m))
                    m_carried.insert(m, m->pos());
        }
    m_guidesAtPress = guides();
    m_cacheRaw = QPointF(qQNaN(), qQNaN());
    if (e->button() == Qt::LeftButton) {
        NodeItem *under = nodeAt(e->scenePos());
        if (under)
            m_primary = under;
        if (under && m_pressPositions.contains(under))
            m_dragAnchor = under;
        else if (QGraphicsItem *g = mouseGrabberItem(); g && m_pressPositions.contains(g))
            m_dragAnchor = g;
    }
}

void DiagramScene::mouseMoveEvent(QGraphicsSceneMouseEvent *e)
{
    if (isDrawingMode(m_mode)) {
        if (m_drawing)
            updateDrawPreview(e->scenePos(), e->modifiers());
        return;
    }
    if (e->buttons() == Qt::NoButton)
        updateHoverCursor(e->scenePos());
    if (m_linkDrag) {
        updateLinkDrag(e->scenePos());
        return;
    }
    if (m_rubberLine) {
        QLineF l = m_rubberLine->line();
        l.setP2(e->scenePos());
        m_rubberLine->setLine(l);
        return;
    }
    if (m_handleNode) {
        updateHandleDrag(e->scenePos(), e->modifiers());
        return;
    }
    if (m_annDrag) {
        updateAnnotationDrag(e->scenePos(), e->modifiers());
        return;
    }
    QGraphicsScene::mouseMoveEvent(e);
    m_dragMoved = e->buttons() != Qt::NoButton && !m_pressPositions.isEmpty();
    if (m_carrier && !m_carried.isEmpty()) {
        const QPointF d = m_carrier->pos() - m_pressPositions.value(m_carrier);
        for (auto it = m_carried.cbegin(); it != m_carried.cend(); ++it)
            it.key()->setPos(it.value() + d);
    }
}

void DiagramScene::mouseReleaseEvent(QGraphicsSceneMouseEvent *e)
{
    if (isDrawingMode(m_mode)) {
        if (m_drawing && m_mode != Mode::Polyline && e->button() == Qt::LeftButton)
            finishDrawing(e->scenePos(), e->modifiers());
        return;
    }
    if (m_annDrag) {
        commitAnnotationDrag();
        return;
    }
    if (m_linkDrag) {
        finishLinkDrag(e->scenePos());
        return;
    }
    if (m_rubberLine) {
        delete m_rubberLine;
        m_rubberLine = nullptr;
        NodeItem *from = m_connectFrom;
        m_connectFrom = nullptr;
        int toPort = -1;
        NodeItem *to = linkTargetAt(e->scenePos(), &toPort, from);
        if (from && from->scene() == this && to && to != from) {
            Link l;
            l.id = Document::newId();
            l.fromNode = from->id();
            l.fromPort = m_connectFromPort;
            l.toNode = to->id();
            l.toPort = toPort >= 0 ? toPort : to->nearestPort(e->scenePos());
            l.layer = m_activeLayer;
            // Ports with a name (drawn on a switch, say) fill in the interfaces.
            if (const QString n = from->portName(l.fromPort); !n.isEmpty())
                l.properties.insert(QStringLiteral("fromIf"), n);
            if (const QString n = to->portName(l.toPort); !n.isEmpty())
                l.properties.insert(QStringLiteral("toIf"), n);
            auto *link = new LinkItem(l, from, to);
            m_undo->push(new AddItemsCommand(this, {}, {link}, tr("Connect")));
        }
        return;
    }
    if (m_handleNode) {
        commitHandleDrag();
        return;
    }
    QGraphicsScene::mouseReleaseEvent(e);

    commitMove();
    m_dragMoved = false;
    m_carried.clear();
    m_carrier = nullptr;
    const QList<Guide> nowGuides = guides();
    bool guidesMoved = nowGuides.size() == m_guidesAtPress.size();
    if (guidesMoved) {
        guidesMoved = false;
        for (int i = 0; i < nowGuides.size(); ++i)
            guidesMoved |= nowGuides[i].pos != m_guidesAtPress[i].pos;
    }
    if (guidesMoved)
        m_undo->push(new GuidesCommand(this, m_guidesAtPress, nowGuides, tr("Move guide"), true));
    m_pressPositions.clear();
    m_dragAnchor = nullptr;
    if (!m_snapLines.isEmpty()) {
        m_snapLines.clear();
        update();
    }
}

namespace {
// The resize cursor for a handle that pulls `item` along `dir` (item
// coordinates): rotation and flips of the item turn it on screen.
Qt::CursorShape resizeCursor(const QGraphicsItem *item, const QPointF &dir)
{
    const QTransform t = item->sceneTransform();
    const QPointF v = t.map(dir) - t.map(QPointF(0, 0));
    qreal deg = qRadiansToDegrees(std::atan2(v.y(), v.x()));
    deg = std::fmod(deg + 180.0 + 22.5, 180.0);   // 0..180, buckets of 45° around 0, 45, 90, 135
    switch (int(deg / 45.0)) {
    case 0: return Qt::SizeHorCursor;
    case 1: return Qt::SizeFDiagCursor;    // towards bottom right (y grows downwards)
    case 2: return Qt::SizeVerCursor;
    default: return Qt::SizeBDiagCursor;
    }
}

// Handles 0..7 of nodes and text boxes: corners and edge middles, clockwise from top left.
QPointF handleDirection(int h)
{
    static const QPointF dirs[8] = {{-1, -1}, {0, -1}, {1, -1}, {1, 0}, {1, 1}, {0, 1}, {-1, 1}, {-1, 0}};
    return h >= 0 && h < 8 ? dirs[h] : QPointF();
}

const QCursor &rotateCursor()
{
    static const QCursor cursor = [] {
        QPixmap pm(24, 24);
        pm.fill(Qt::transparent);
        QPainter p(&pm);
        p.setRenderHint(QPainter::Antialiasing);
        QPainterPath arc;
        arc.arcMoveTo(QRectF(4, 4, 16, 16), 120);
        arc.arcTo(QRectF(4, 4, 16, 16), 120, 270);
        // Arrow head where the arc ends (at 30°), pointing along it.
        const QPointF end = arc.currentPosition();
        const QPointF t(-0.5, -0.866), n(0.866, -0.5);
        QPolygonF head;
        head << end + t * 4.5 << end - t * 1.5 + n * 4 << end - t * 1.5 - n * 4;
        for (const auto &[color, width] : {std::pair{QColor(Qt::white), 4.0}, std::pair{QColor(Qt::black), 1.6}}) {
            p.setPen(QPen(color, width, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p.setBrush(Qt::NoBrush);
            p.drawPath(arc);
            p.setBrush(color);
            p.drawPolygon(head);
        }
        return QCursor(pm, 12, 12);
    }();
    return cursor;
}
} // namespace

void DiagramScene::updateHoverCursor(const QPointF &scenePos)
{
    std::optional<QCursor> cursor;
    if (m_mode == Mode::Select) {
        const qreal zoom = viewZoom();
        for (NodeItem *n : selectedNodes()) {
            const int h = n->handleAt(scenePos, zoom);
            if (h == NodeItem::Rotate)
                cursor = rotateCursor();
            else if (h != NodeItem::NoHandle)
                cursor = QCursor(resizeCursor(n, handleDirection(h)));
            if (cursor)
                break;
        }
        if (!cursor)
            for (AnnotationItem *a : selectedAnnotations()) {
                const int h = a->handleAt(scenePos, zoom);
                if (h >= 0 && h < 8)
                    cursor = QCursor(resizeCursor(a, handleDirection(h)));
                else if (h >= 8)
                    cursor = QCursor(Qt::SizeAllCursor);   // a callout's leader point
                if (cursor)
                    break;
            }
        if (!cursor)
            for (LinkItem *l : selectedLinks()) {
                const LinkItem::Handle h = l->handleAt(scenePos, zoom);
                if (h.kind == LinkItem::Handle::None)
                    continue;
                Qt::CursorShape shape = Qt::SizeAllCursor;
                const QList<QPointF> &pts = l->points();
                if (h.kind == LinkItem::Handle::Segment && h.index >= 0 && h.index + 1 < pts.size()) {
                    // An orthogonal segment moves across itself.
                    const QPointF d = pts[h.index + 1] - pts[h.index];
                    if (qAbs(d.y()) < 0.5)
                        shape = Qt::SizeVerCursor;
                    else if (qAbs(d.x()) < 0.5)
                        shape = Qt::SizeHorCursor;
                }
                cursor = QCursor(shape);
                break;
            }
    }
    if (cursor) {
        setViewCursor(&*cursor);
        m_handleCursor = true;
    } else if (m_handleCursor) {
        setViewCursor(nullptr);
        m_handleCursor = false;
    }
}

void DiagramScene::setViewCursor(const QCursor *cursor)
{
    for (QGraphicsView *v : views()) {
        if (cursor)
            v->viewport()->setCursor(*cursor);
        else
            v->viewport()->unsetCursor();
    }
}

void DiagramScene::mouseDoubleClickEvent(QGraphicsSceneMouseEvent *e)
{
    if (isDrawingMode(m_mode)) {
        if (m_mode == Mode::Polyline && m_drawing && e->button() == Qt::LeftButton)
            finishPolyline();
        return;
    }
    // Lines and polygons: double-click a corner to remove it, a side to add one.
    for (AnnotationItem *a : selectedAnnotations()) {
        if (!a->hasVertexHandles() || a->isLocked())
            continue;
        Annotation d = a->data();
        const int h = a->handleAt(e->scenePos(), viewZoom());
        if (h >= AnnotationItem::kVertex) {
            if (d.points.size() <= 2)
                return;
            d.points.removeAt(h - AnnotationItem::kVertex);
            if (d.points.size() < 3)
                d.closed = false;
            normalizePath(d);
            m_undo->push(new AnnotationStateCommand({{a, a->data()}}, {{a, d}}, tr("Remove point")));
            return;
        }
        const QPointF local = e->scenePos() - d.rect.topLeft();
        const int n = int(d.points.size());
        int best = -1;
        qreal bestDist = 6 / qMax(viewZoom(), 0.05) + d.style.lineWidth / 2;
        for (int i = 0; i < (d.closed ? n : n - 1); ++i) {
            const QPointF p0 = d.points[i], p1 = d.points[(i + 1) % n];
            const QPointF v = p1 - p0;
            const qreal len2 = QPointF::dotProduct(v, v);
            const qreal t = len2 > 0 ? qBound(0.0, QPointF::dotProduct(local - p0, v) / len2, 1.0) : 0;
            const qreal dist = QLineF(p0 + v * t, local).length();
            if (dist < bestDist) {
                bestDist = dist;
                best = i;
            }
        }
        if (best >= 0) {
            d.points.insert(best + 1, snapPoint(e->scenePos()) - d.rect.topLeft());
            normalizePath(d);
            m_undo->push(new AnnotationStateCommand({{a, a->data()}}, {{a, d}}, tr("Add point")));
            return;
        }
    }
    for (LinkItem *l : selectedLinks()) {
        const LinkItem::Handle h = l->handleAt(e->scenePos(), viewZoom());
        if (h.kind == LinkItem::Handle::Waypoint) {
            Link d = l->data();
            d.waypoints.removeAt(h.index);
            setLinksData({{l, d}}, tr("Remove bend"));
            return;
        }
    }
    QGraphicsScene::mouseDoubleClickEvent(e);
    for (QGraphicsItem *it : items(e->scenePos()))
        if (it->type() == AnnotationItem::Type) {
            auto *a = static_cast<AnnotationItem *>(it);
            if (a->kind() == "pageref") {
                emit pageLinkActivated(a->target());
                return;
            }
            if (a->isCallout() && a->data().noteIndex >= 0) {
                // Shows a note: edit it where it lives.
                QGraphicsItem *t = nodeById(a->target());
                if (!t) t = linkById(a->target());
                if (t) {
                    clearSelection();
                    t->setSelected(true);
                    emit notesRequested();
                }
                return;
            }
            if (a->isPath())
                return;   // lines carry no text
            emit editAnnotationRequested(a);
            return;
        }
    for (QGraphicsItem *it : items(e->scenePos()))
        if (it->type() == NodeItem::Type || it->type() == LinkItem::Type) {
            clearSelection();
            it->setSelected(true);
            emit notesRequested();
            return;
        }
}

void DiagramScene::keyPressEvent(QKeyEvent *e)
{
    if (isDrawingMode(m_mode)) {
        if (m_mode == Mode::Polyline && m_drawing) {
            if (e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter || e->key() == Qt::Key_Escape) {
                finishPolyline();
                e->accept();
                return;
            }
            if (e->key() == Qt::Key_Backspace) {
                if (m_drawPoints.size() > 1) {
                    m_drawPoints.removeLast();
                    updateDrawPreview(m_preview.points.isEmpty() ? m_drawPoints.last()
                                                                 : m_preview.rect.topLeft() + m_preview.points.last(), {});
                } else {
                    cancelDrawing();
                }
                e->accept();
                return;
            }
        }
        if (e->key() == Qt::Key_Escape) {
            cancelDrawing();
            endDrawingMode();
            e->accept();
            return;
        }
    }
    if (!focusItem() && !arrangeUnits().isEmpty()) {
        const qreal step = (e->modifiers() & Qt::ShiftModifier) ? kGrid * 5
                         : (e->modifiers() & Qt::AltModifier)   ? 1.0
                                                                : kGrid;
        QPointF d;
        switch (e->key()) {
        case Qt::Key_Left:  d = {-step, 0}; break;
        case Qt::Key_Right: d = {step, 0}; break;
        case Qt::Key_Up:    d = {0, -step}; break;
        case Qt::Key_Down:  d = {0, step}; break;
        default: break;
        }
        if (!d.isNull()) {
            nudgeSelection(d);
            e->accept();
            return;
        }
    }
    QGraphicsScene::keyPressEvent(e);
}

void DiagramScene::deleteSelection()
{
    QList<NodeItem *> nodes;
    QList<LinkItem *> links;
    QList<AnnotationItem *> anns;
    for (QGraphicsItem *it : selectedItems()) {
        if (it->type() == NodeItem::Type)
            nodes << static_cast<NodeItem *>(it);
        else if (it->type() == LinkItem::Type)
            links << static_cast<LinkItem *>(it);
        else if (it->type() == AnnotationItem::Type)
            anns << static_cast<AnnotationItem *>(it);
    }
    QList<Guide> keep;
    bool guideSelected = false;
    for (GuideItem *g : guideItems()) {
        if (g->isSelected())
            guideSelected = true;
        else
            keep << g->data();
    }
    const bool items = !nodes.isEmpty() || !links.isEmpty() || !anns.isEmpty();
    if (items && guideSelected)
        m_undo->beginMacro(tr("Delete"));
    if (items)
        m_undo->push(new DeleteItemsCommand(this, nodes, links, anns));
    if (guideSelected)
        m_undo->push(new GuidesCommand(this, guides(), keep, tr("Delete guide")));
    if (items && guideSelected)
        m_undo->endMacro();
}

Document DiagramScene::toDocument() const
{
    Document doc;
    for (QGraphicsItem *it : items(Qt::AscendingOrder)) {
        if (it->type() == NodeItem::Type)
            doc.nodes << static_cast<NodeItem *>(it)->data();
        else if (it->type() == LinkItem::Type)
            doc.links << static_cast<LinkItem *>(it)->data();
        else if (it->type() == AnnotationItem::Type)
            doc.annotations << static_cast<AnnotationItem *>(it)->data();
    }
    // Save only groups that still hold something (deleted nodes leave them empty).
    QSet<QString> used;
    for (const Node &n : doc.nodes)
        for (QString g = n.group; !g.isEmpty() && !used.contains(g); g = m_groups.value(g).parent)
            used.insert(g);
    for (const Group &g : m_groups)
        if (used.contains(g.id))
            doc.groups << g;
    std::sort(doc.groups.begin(), doc.groups.end(),
              [](const Group &a, const Group &b) { return a.id < b.id; });
    doc.guides = guides();
    doc.settings = m_settings;
    doc.pageId = m_page.pageId;
    doc.pageName = m_page.pageName;
    doc.isBackground = m_page.isBackground;
    doc.backgroundPage = m_page.backgroundPage;
    doc.setup = m_page.setup;
    doc.map = m_page.map;
    doc.layers = m_page.layers;
    return doc;
}

void DiagramScene::clearDiagram()
{
    emit aboutToClear();
    clearInteraction();
    m_primary = nullptr;
    m_undo->clear();
    m_syncingSelection = true;  // items die one by one: don't regroup the selection
    clear();
    m_relationsItem = nullptr;   // deleted by clear()
    m_syncingSelection = false;
    m_groups.clear();
    m_fullySelectedGroups.clear();
    m_nodeCounter = 0;
    emit documentChanged();
}

void DiagramScene::loadDocument(const Document &doc)
{
    clearDiagram();
    QHash<QString, NodeItem *> byId;
    for (const Group &g : doc.groups)
        m_groups.insert(g.id, g);
    int index = 0;
    for (Node n : doc.nodes) {
        ++index;
        if (n.z <= 0)
            n.z = index;  // older files: keep the order they were saved in
        NodeItem *item = createNode(n);
        addItem(item);
        byId.insert(n.id, item);
    }
    for (const Link &l : doc.links) {
        NodeItem *a = byId.value(l.fromNode), *b = byId.value(l.toNode);
        if (!a || !b)
            continue;
        auto *link = new LinkItem(l, a, b);
        addItem(link);
        link->attach();
    }
    setGuides(doc.guides);
    m_settings = doc.settings;
    setPageInfo(doc);
    for (const Annotation &a : doc.annotations)
        addItem(createAnnotationItem(a));
    notifyCallouts();
    m_nodeCounter = int(doc.nodes.size());
    setMode(m_mode);
    emit documentChanged();
    refreshRelations();   // now, for pictures drawn right after loading
}

void DiagramScene::applyDocument(const Document &target, const QString &text)
{
    // An assistant may work while the user drags: the drag goes on, unless the
    // change is about the very items being dragged.
    if (touchesInteraction(target))
        finishInteraction();
    QHash<QString, NodeItem *> nodes;
    QHash<QString, LinkItem *> links;
    QHash<QString, AnnotationItem *> anns;
    for (QGraphicsItem *it : items()) {
        if (it->type() == NodeItem::Type) nodes.insert(static_cast<NodeItem *>(it)->id(), static_cast<NodeItem *>(it));
        else if (it->type() == LinkItem::Type) links.insert(static_cast<LinkItem *>(it)->data().id, static_cast<LinkItem *>(it));
        else if (it->type() == AnnotationItem::Type) anns.insert(static_cast<AnnotationItem *>(it)->data().id, static_cast<AnnotationItem *>(it));
    }
    QSet<QString> keepNodes, keepLinks, keepAnns;
    for (const Node &n : target.nodes) keepNodes.insert(n.id);
    for (const Link &l : target.links) keepLinks.insert(l.id);
    for (const Annotation &a : target.annotations) keepAnns.insert(a.id);

    m_undo->beginMacro(text);
    // Removed.
    QList<NodeItem *> delNodes;
    QList<LinkItem *> delLinks;
    QList<AnnotationItem *> delAnns;
    for (auto it = nodes.cbegin(); it != nodes.cend(); ++it)
        if (!keepNodes.contains(it.key())) delNodes << it.value();
    for (auto it = links.cbegin(); it != links.cend(); ++it)
        if (!keepLinks.contains(it.key()) || !keepNodes.contains(it.value()->data().fromNode)
            || !keepNodes.contains(it.value()->data().toNode))
            delLinks << it.value();
    for (auto it = anns.cbegin(); it != anns.cend(); ++it)
        if (!keepAnns.contains(it.key())) delAnns << it.value();
    if (!delNodes.isEmpty() || !delLinks.isEmpty() || !delAnns.isEmpty())
        m_undo->push(new DeleteItemsCommand(this, delNodes, delLinks, delAnns));
    for (NodeItem *n : delNodes) nodes.remove(n->id());
    for (LinkItem *l : delLinks) links.remove(l->data().id);

    // Changed.
    QHash<NodeItem *, NodeState> geoBefore, geoAfter;
    for (const Node &n : target.nodes) {
        NodeItem *item = nodes.value(n.id);
        if (!item) continue;
        const Node cur = item->data();
        if (cur.label != n.label || cur.properties != n.properties)
            m_undo->push(new EditItemCommand(item, nullptr, n.label, n.properties));
        if (cur.notes != n.notes)
            m_undo->push(new EditNotesCommand(item, nullptr, n.notes, false));
        const NodeState before = item->state();
        NodeState after = before;
        after.pos = n.pos;
        after.size = n.size;
        after.rotation = n.rotation;
        after.flipH = n.flipH;
        after.flipV = n.flipV;
        after.locked = n.locked;
        if (!(before == after)) {
            geoBefore.insert(item, before);
            geoAfter.insert(item, after);
        }
    }
    if (!geoAfter.isEmpty())
        m_undo->push(new GeometryCommand(geoBefore, geoAfter, text));
    QHash<LinkItem *, Link> linkBefore, linkAfter;
    for (const Link &l : target.links) {
        LinkItem *item = links.value(l.id);
        if (!item) continue;
        const Link cur = item->data();
        if (cur.label != l.label || cur.properties != l.properties)
            m_undo->push(new EditItemCommand(nullptr, item, l.label, l.properties));
        if (cur.notes != l.notes)
            m_undo->push(new EditNotesCommand(nullptr, item, l.notes, false));
        // The link as it is now (label, fields and notes just changed): the
        // state command restores whole links and must not bring back old text.
        const Link now = item->data();
        Link shape = now;
        shape.route = l.route;
        shape.waypoints = l.waypoints;
        shape.style = l.style;
        shape.labelT = l.labelT;
        shape.labelSide = l.labelSide;
        shape.fromIfAt = l.fromIfAt;
        shape.toIfAt = l.toIfAt;
        shape.fromPort = l.fromPort;
        shape.toPort = l.toPort;
        if (shape.route != now.route || shape.waypoints != now.waypoints || !(shape.style == now.style)
            || shape.labelT != now.labelT || shape.labelSide != now.labelSide || shape.fromIfAt != now.fromIfAt
            || shape.toIfAt != now.toIfAt || shape.fromPort != now.fromPort || shape.toPort != now.toPort) {
            linkBefore.insert(item, now);
            linkAfter.insert(item, shape);
        }
    }
    if (!linkAfter.isEmpty())
        m_undo->push(new LinkStateCommand(this, linkBefore, linkAfter, text));
    QHash<AnnotationItem *, Annotation> annBefore, annAfter;
    for (const Annotation &a : target.annotations) {
        AnnotationItem *item = anns.value(a.id);
        if (!item) continue;
        const Annotation cur = item->data();
        if (cur.text != a.text || cur.rect != a.rect || !(cur.style == a.style) || cur.z != a.z || cur.target != a.target
            || cur.noteIndex != a.noteIndex || cur.locked != a.locked || cur.layer != a.layer || cur.shape != a.shape
            || cur.rotation != a.rotation || cur.flipH != a.flipH || cur.flipV != a.flipV || cur.points != a.points
            || cur.closed != a.closed || cur.smooth != a.smooth) {
            annBefore.insert(item, cur);
            annAfter.insert(item, a);
        }
    }
    if (!annAfter.isEmpty())
        m_undo->push(new AnnotationStateCommand(annBefore, annAfter, text));

    // Added.
    QList<NodeItem *> newNodes;
    QList<LinkItem *> newLinks;
    QList<AnnotationItem *> newAnns;
    for (const Node &n : target.nodes)
        if (!nodes.contains(n.id)) {
            NodeItem *item = createNode(n);
            nodes.insert(n.id, item);
            newNodes << item;
        }
    for (const Link &l : target.links) {
        if (links.contains(l.id)) continue;
        NodeItem *a = nodes.value(l.fromNode), *b = nodes.value(l.toNode);
        if (a && b) newLinks << new LinkItem(l, a, b);
    }
    for (const Annotation &a : target.annotations)
        if (!anns.contains(a.id)) newAnns << createAnnotationItem(a);
    if (!newNodes.isEmpty() || !newLinks.isEmpty() || !newAnns.isEmpty())
        m_undo->push(new AddItemsCommand(this, newNodes, newLinks, text, newAnns));
    m_undo->endMacro();
}

// --- Arrange -----------------------------------------------------------------

QList<NodeItem *> DiagramScene::selectedNodes() const
{
    QList<NodeItem *> out;
    for (QGraphicsItem *it : selectedItems())
        if (it->type() == NodeItem::Type)
            out << static_cast<NodeItem *>(it);
    return out;
}

QHash<QString, QString> DiagramScene::groupParents() const
{
    QHash<QString, QString> parents;
    for (const Group &g : m_groups)
        parents.insert(g.id, g.parent);
    return parents;
}

QString DiagramScene::outermostGroupOf(const NodeItem *node) const
{
    if (node->group().isEmpty())
        return {};
    return outermostGroup(groupParents(), node->group());
}

QList<QList<NodeItem *>> DiagramScene::selectedUnits() const
{
    const QHash<QString, QString> parents = groupParents();
    QList<QList<NodeItem *>> units;
    QHash<QString, int> unitOfGroup;
    QList<NodeItem *> nodes = selectedNodes();
    // Stable order (by position) so repeated runs give the same result.
    std::sort(nodes.begin(), nodes.end(), [](NodeItem *a, NodeItem *b) {
        return std::pair(a->pos().y(), a->pos().x()) < std::pair(b->pos().y(), b->pos().x());
    });
    for (NodeItem *n : nodes) {
        const QString g = n->group().isEmpty() ? QString() : outermostGroup(parents, n->group());
        if (g.isEmpty()) {
            units.append({n});
        } else if (unitOfGroup.contains(g)) {
            units[unitOfGroup.value(g)].append(n);
        } else {
            unitOfGroup.insert(g, int(units.size()));
            units.append({n});
        }
    }
    return units;
}

int DiagramScene::selectedUnitCount() const { return int(arrangeUnits().size()); }

QRectF DiagramScene::itemRect(const QGraphicsItem *it)
{
    if (it->type() == NodeItem::Type)
        return static_cast<const NodeItem *>(it)->bodySceneRect();
    if (it->type() == AnnotationItem::Type)
        return static_cast<const AnnotationItem *>(it)->boxSceneRect();
    return it->sceneBoundingRect();
}

bool DiagramScene::itemLocked(const QGraphicsItem *it)
{
    if (it->type() == NodeItem::Type)
        return static_cast<const NodeItem *>(it)->isLocked();
    if (it->type() == AnnotationItem::Type)
        return static_cast<const AnnotationItem *>(it)->isLocked();
    return false;
}

QList<QGraphicsItem *> DiagramScene::containerMembers(const AnnotationItem *container) const
{
    QList<QGraphicsItem *> out;
    const QRectF box = container->boxSceneRect();
    for (QGraphicsItem *it : items(box)) {
        if (it == container || (it->type() != NodeItem::Type && it->type() != AnnotationItem::Type))
            continue;
        if (it->type() == AnnotationItem::Type && static_cast<AnnotationItem *>(it)->isContainer()
            && it->zValue() < container->zValue())
            continue;  // a container behind this one is not inside it
        const QRectF r = itemRect(it);
        if (box.contains(r.center()) && r.width() <= box.width() && r.height() <= box.height())
            out << it;
    }
    return out;
}

QList<QList<QGraphicsItem *>> DiagramScene::arrangeUnits() const
{
    QList<QList<QGraphicsItem *>> units;
    for (const QList<NodeItem *> &u : selectedUnits()) {
        QList<QGraphicsItem *> g;
        for (NodeItem *n : u)
            g << n;
        units << g;
    }
    QList<QGraphicsItem *> anns;
    for (QGraphicsItem *it : selectedItems())
        if (it->type() == AnnotationItem::Type)
            anns << it;
    std::sort(anns.begin(), anns.end(), [](QGraphicsItem *a, QGraphicsItem *b) {
        return std::pair(a->pos().y(), a->pos().x()) < std::pair(b->pos().y(), b->pos().x());
    });
    for (QGraphicsItem *a : anns)
        units.append({a});
    return units;
}

QRectF DiagramScene::unitRect(const QList<NodeItem *> &unit)
{
    QRectF r;
    for (NodeItem *n : unit)
        r = r.isNull() ? n->bodySceneRect() : r.united(n->bodySceneRect());
    return r;
}

void DiagramScene::applyOffsets(const QList<QList<QGraphicsItem *>> &units, const QList<QPointF> &offsets,
                                const QString &text)
{
    QHash<QGraphicsItem *, QPointF> before, after;
    for (int i = 0; i < units.size(); ++i) {
        if (offsets.value(i).isNull())
            continue;
        if (std::any_of(units[i].begin(), units[i].end(), [](QGraphicsItem *n) { return itemLocked(n); }))
            continue;  // locked shapes don't move (a locked member pins its group)
        QList<QGraphicsItem *> moving = units[i];
        for (QGraphicsItem *n : units[i])
            if (n->type() == AnnotationItem::Type && static_cast<AnnotationItem *>(n)->isContainer())
                moving << containerMembers(static_cast<AnnotationItem *>(n));
        for (QGraphicsItem *n : moving) {
            if (before.contains(n) || itemLocked(n))
                continue;
            before.insert(n, n->pos());
            after.insert(n, n->pos() + offsets[i]);
        }
    }
    if (after.isEmpty())
        return;
    m_undo->push(new MoveNodesCommand(before, after, text, false));
    update();
    emit documentChanged();
}

static QRectF rectOf(const QList<QGraphicsItem *> &unit)
{
    QRectF r;
    for (QGraphicsItem *n : unit)
        r = r.isNull() ? DiagramScene::itemRect(n) : r.united(DiagramScene::itemRect(n));
    return r;
}

void DiagramScene::alignSelection(Align how)
{
    const auto units = arrangeUnits();
    if (units.size() < 2)
        return;
    QList<QRectF> rects;
    for (const auto &u : units)
        rects << rectOf(u);
    applyOffsets(units, alignOffsets(rects, how), tr("Align"));
}

void DiagramScene::distributeSelection(Distribute how)
{
    const auto units = arrangeUnits();
    if (units.size() < 3)
        return;
    QList<QRectF> rects;
    for (const auto &u : units)
        rects << rectOf(u);
    applyOffsets(units, distributeOffsets(rects, how), tr("Distribute"));
}

void DiagramScene::nudgeSelection(const QPointF &delta)
{
    const auto units = arrangeUnits();
    applyOffsets(units, QList<QPointF>(units.size(), delta), tr("Nudge"));
}

void DiagramScene::restackSelection(Restack how)
{
    // Devices and drawing shapes share one stacking order. Shapes below every
    // device also go below the links, so a coloured area can sit behind a network.
    QList<QGraphicsItem *> items;
    for (NodeItem *n : allNodes())
        items << n;
    for (AnnotationItem *a : allAnnotations())
        if (a->isDrawing())
            items << a;
    std::stable_sort(items.begin(), items.end(),
                     [](QGraphicsItem *a, QGraphicsItem *b) { return a->zValue() < b->zValue(); });
    QList<int> order;
    QSet<int> selected;
    for (int i = 0; i < items.size(); ++i) {
        order << i;
        if (items[i]->isSelected())
            selected.insert(i);
    }
    if (selected.isEmpty())
        return;
    const QList<int> newOrder = restack(order, selected, how);
    int firstNode = 0;
    while (firstNode < newOrder.size() && items[newOrder[firstNode]]->type() != NodeItem::Type)
        ++firstNode;
    if (firstNode == newOrder.size())
        firstNode = 0;   // only shapes: keep them above the links
    QHash<QGraphicsItem *, qreal> before, after;
    for (int pos = 0; pos < newOrder.size(); ++pos) {
        QGraphicsItem *it = items[newOrder[pos]];
        before.insert(it, it->zValue());
        // Nodes stay above links (z 0); shapes under the lowest node go below 0.
        after.insert(it, pos < firstNode ? pos - firstNode : pos - firstNode + 1);
    }
    if (before == after)
        return;
    static const char *names[] = {QT_TR_NOOP("Bring to front"), QT_TR_NOOP("Bring forward"),
                                  QT_TR_NOOP("Send backward"), QT_TR_NOOP("Send to back")};
    m_undo->push(new RestackCommand(before, after, tr(names[int(how)])));
}

GroupingState DiagramScene::groupingState() const
{
    GroupingState s;
    for (NodeItem *n : allNodes())
        s.nodeGroup.insert(n, n->group());
    s.groups = m_groups;
    return s;
}

void DiagramScene::setGroupingState(const GroupingState &state)
{
    for (auto it = state.nodeGroup.cbegin(); it != state.nodeGroup.cend(); ++it)
        it.key()->setGroup(it.value());
    m_groups = state.groups;
    m_fullySelectedGroups.clear();
    syncGroupSelection();
    update();
    emit documentChanged();
}

bool DiagramScene::canUngroup() const
{
    for (NodeItem *n : selectedNodes())
        if (!n->group().isEmpty())
            return true;
    return false;
}

void DiagramScene::groupSelection()
{
    const auto units = selectedUnits();
    if (units.size() < 2)
        return;
    const GroupingState before = groupingState();
    GroupingState after = before;
    const Group g{Document::newId(), {}, {}};
    after.groups.insert(g.id, g);
    const QHash<QString, QString> parents = groupParents();
    for (const auto &unit : units) {
        const NodeItem *first = unit.first();
        if (first->group().isEmpty())
            after.nodeGroup[unit.first()] = g.id;
        else
            after.groups[outermostGroup(parents, first->group())].parent = g.id;
    }
    m_undo->push(new GroupingCommand(this, before, after, tr("Group")));
}

void DiagramScene::ungroupSelection()
{
    const GroupingState before = groupingState();
    GroupingState after = before;
    const QHash<QString, QString> parents = groupParents();
    QSet<QString> dissolve;
    for (NodeItem *n : selectedNodes())
        if (!n->group().isEmpty())
            dissolve.insert(outermostGroup(parents, n->group()));
    if (dissolve.isEmpty())
        return;
    // Remove only the outermost level: nested groups survive as groups.
    for (auto it = after.nodeGroup.begin(); it != after.nodeGroup.end(); ++it)
        if (dissolve.contains(it.value()))
            it.value().clear();
    for (auto it = after.groups.begin(); it != after.groups.end(); ++it)
        if (dissolve.contains(it->parent))
            it->parent.clear();
    for (const QString &g : dissolve)
        after.groups.remove(g);
    m_undo->push(new GroupingCommand(this, before, after, tr("Ungroup")));
}

void DiagramScene::syncGroupSelection()
{
    if (m_syncingSelection)
        return;
    m_syncingSelection = true;
    const QHash<QString, QString> parents = groupParents();
    QHash<QString, QList<NodeItem *>> members;
    for (NodeItem *n : allNodes())
        if (!n->group().isEmpty())
            members[outermostGroup(parents, n->group())].append(n);

    QSet<QString> full;
    for (auto it = members.cbegin(); it != members.cend(); ++it) {
        int selected = 0;
        for (NodeItem *n : it.value())
            selected += n->isSelected();
        if (selected == 0)
            continue;
        // Partly selected: a click on one member picks the whole group, while
        // deselecting one member of a selected group releases all of it.
        const bool select = selected == it.value().size() || !m_fullySelectedGroups.contains(it.key());
        for (NodeItem *n : it.value())
            n->setSelected(select);
        if (select)
            full.insert(it.key());
    }
    const bool outlinesChanged = full != m_fullySelectedGroups;
    m_fullySelectedGroups = full;
    m_syncingSelection = false;
    updateHandles();
    if (outlinesChanged)
        update();
}

void DiagramScene::drawForeground(QPainter *p, const QRectF &rect)
{
    QGraphicsScene::drawForeground(p, rect);
    if (m_previewOn) {
        p->save();
        p->setRenderHint(QPainter::Antialiasing);
        p->setOpacity(0.75);
        p->translate(m_preview.rect.topLeft());
        AnnotationItem::paintDrawing(p, m_preview, QRectF(QPointF(0, 0), m_preview.rect.size()));
        if (m_mode == Mode::Polyline) {
            // Corners placed so far; the first one closes the polygon.
            const qreal z = qMax(p->worldTransform().m11(), 0.05);
            p->setOpacity(1);
            p->setPen(QPen(QColor(0x25, 0x63, 0xeb), 1.0 / z));
            p->setBrush(Qt::white);
            for (int i = 0; i + 1 < m_preview.points.size(); ++i)
                p->drawRect(QRectF(m_preview.points[i] - QPointF(3 / z, 3 / z), QSizeF(6 / z, 6 / z)));
        }
        p->restore();
    }
    if (!m_snapLines.isEmpty() || m_guidePreviewOn) {
        QPen pen(QColor(0xec, 0x48, 0x99), 0);
        pen.setCosmetic(true);
        p->setPen(pen);
        for (const QLineF &l : m_snapLines)
            p->drawLine(l);
        if (m_guidePreviewOn) {
            pen.setColor(QColor(0x06, 0xb6, 0xd4));
            pen.setStyle(Qt::DashLine);
            p->setPen(pen);
            if (m_guidePreviewOrientation == Qt::Vertical)
                p->drawLine(QLineF(m_guidePreviewPos, rect.top(), m_guidePreviewPos, rect.bottom()));
            else
                p->drawLine(QLineF(rect.left(), m_guidePreviewPos, rect.right(), m_guidePreviewPos));
        }
    }
    if (m_fullySelectedGroups.isEmpty())
        return;
    QHash<QString, QRectF> boxes;
    const QHash<QString, QString> parents = groupParents();
    for (NodeItem *n : selectedNodes()) {
        const QString g = n->group().isEmpty() ? QString() : outermostGroup(parents, n->group());
        if (!m_fullySelectedGroups.contains(g))
            continue;
        QRectF &b = boxes[g];
        b = b.isNull() ? n->bodySceneRect() : b.united(n->bodySceneRect());
    }
    p->setRenderHint(QPainter::Antialiasing);
    p->setPen(QPen(QColor(0x7c, 0x3a, 0xed), 1.2, Qt::DashDotLine));
    p->setBrush(Qt::NoBrush);
    for (const QRectF &b : boxes)
        p->drawRoundedRect(b.adjusted(-10, -10, 10, 28), 6, 6);  // room for labels
}

// --- Shape tools -------------------------------------------------------------

QList<NodeItem *> DiagramScene::selectedMovableNodes() const
{
    QList<NodeItem *> out;
    for (NodeItem *n : selectedNodes())
        if (!n->isLocked())
            out << n;
    return out;
}

void DiagramScene::updateHandles()
{
    // Handles only for one loose, unlocked node in select mode.
    const QList<NodeItem *> sel = selectedNodes();
    NodeItem *target = nullptr;
    const int total = int(selectedItems().size());
    if (m_mode == Mode::Select && sel.size() == 1 && total == 1 && sel.first()->group().isEmpty())
        target = sel.first();
    for (NodeItem *n : allNodes())
        n->setShowHandles(n == target);
    const QList<AnnotationItem *> anns = selectedAnnotations();
    AnnotationItem *annTarget = (m_mode == Mode::Select && anns.size() == 1 && total == 1) ? anns.first() : nullptr;
    for (AnnotationItem *a : allAnnotations())
        a->setShowHandles(a == annTarget);
}

void DiagramScene::beginHandleDrag(NodeItem *node, int handle, const QPointF &)
{
    m_handleNode = node;
    m_handle = handle;
    m_handleStart = node->state();
}

void DiagramScene::updateHandleDrag(const QPointF &scenePos, Qt::KeyboardModifiers mods)
{
    NodeItem *n = m_handleNode;
    NodeState st = m_handleStart;
    const QRectF v0 = NodeItem::visualRectFor(m_handleStart);

    if (m_handle == NodeItem::Rotate) {
        const QPointF c = v0.center();
        qreal a = qRadiansToDegrees(std::atan2(scenePos.y() - c.y(), scenePos.x() - c.x())) + 90.0;
        if (!(mods & Qt::AltModifier))
            a = qRound(a / 15.0) * 15.0;   // Alt: free rotation
        a = std::fmod(a + 360.0, 360.0);
        st.rotation = a;
        n->setState(st);
        return;
    }

    const QPointF m = (mods & Qt::AltModifier) ? scenePos : snapPoint(scenePos);
    qreal l = v0.left(), t = v0.top(), r = v0.right(), b = v0.bottom();
    switch (m_handle) {
    case NodeItem::TopLeft:     l = m.x(); t = m.y(); break;
    case NodeItem::Top:         t = m.y(); break;
    case NodeItem::TopRight:    r = m.x(); t = m.y(); break;
    case NodeItem::Right:       r = m.x(); break;
    case NodeItem::BottomRight: r = m.x(); b = m.y(); break;
    case NodeItem::Bottom:      b = m.y(); break;
    case NodeItem::BottomLeft:  l = m.x(); b = m.y(); break;
    case NodeItem::Left:        l = m.x(); break;
    default: return;
    }
    constexpr qreal kMin = 8.0;
    qreal w = qMax(kMin, r - l), h = qMax(kMin, b - t);
    const bool corner = m_handle % 2 == 0;
    if (corner && !(mods & Qt::ShiftModifier)) {
        // Corners keep proportions (Shift: free).
        const qreal s = qMax(w / qMax(0.01, v0.width()), h / qMax(0.01, v0.height()));
        w = v0.width() * s;
        h = v0.height() * s;
    }
    // Anchor: the edge/corner opposite the handle stays put.
    const bool movesLeft = m_handle == NodeItem::TopLeft || m_handle == NodeItem::Left || m_handle == NodeItem::BottomLeft;
    const bool movesTop = m_handle == NodeItem::TopLeft || m_handle == NodeItem::Top || m_handle == NodeItem::TopRight;
    const QRectF target(movesLeft ? v0.right() - w : v0.left(), movesTop ? v0.bottom() - h : v0.top(), w, h);

    qreal sx = w / qMax(0.01, v0.width()), sy = h / qMax(0.01, v0.height());
    const qreal rot = std::fmod(std::fmod(m_handleStart.rotation, 180.0) + 180.0, 180.0);
    if (qAbs(rot - 90.0) < 0.01)
        std::swap(sx, sy);            // body axes are turned a quarter
    else if (qAbs(rot) > 0.01)
        sx = sy = (sx + sy) / 2;      // any other angle: scale evenly
    st.size = QSizeF(qMax(kMin, m_handleStart.size.width() * sx), qMax(kMin, m_handleStart.size.height() * sy));
    st.pos = m_handleStart.pos;
    const QRectF v1 = NodeItem::visualRectFor(st);
    st.pos += target.topLeft() - v1.topLeft();
    n->setState(st);
}

void DiagramScene::rotateSelection(qreal degrees)
{
    QHash<NodeItem *, NodeState> before, after;
    for (const auto &unit : selectedUnits()) {
        if (std::any_of(unit.begin(), unit.end(), [](NodeItem *n) { return n->isLocked(); }))
            continue;
        const QPointF c = unitRect(unit).center();
        QTransform t;
        t.translate(c.x(), c.y());
        t.rotate(degrees);
        t.translate(-c.x(), -c.y());
        for (NodeItem *n : unit) {
            NodeState st = n->state();
            before.insert(n, st);
            const QPointF oldC = n->bodySceneCenter();
            st.pos += t.map(oldC) - oldC;
            st.rotation = std::fmod(st.rotation + degrees + 360.0, 360.0);
            after.insert(n, st);
        }
    }
    // Drawing shapes and lines turn in quarter turns around their own centre.
    QHash<AnnotationItem *, Annotation> ab, aa;
    if (std::fmod(std::abs(degrees), 90.0) < 0.01)
        for (AnnotationItem *a : selectedAnnotations())
            if (a->isDrawing() && !a->isLocked()) {
                Annotation d = a->data();
                ab.insert(a, d);
                rotateDrawing(d, qRound(degrees));
                aa.insert(a, d);
            }
    if (after.isEmpty() && aa.isEmpty())
        return;
    m_undo->beginMacro(tr("Rotate"));
    if (!after.isEmpty())
        m_undo->push(new GeometryCommand(before, after, tr("Rotate")));
    if (!aa.isEmpty())
        m_undo->push(new AnnotationStateCommand(ab, aa, tr("Rotate")));
    m_undo->endMacro();
}

void DiagramScene::flipSelection(Qt::Orientation axis)
{
    // Qt::Horizontal flips left-right (mirror across a vertical axis).
    QHash<NodeItem *, NodeState> before, after;
    for (const auto &unit : selectedUnits()) {
        if (std::any_of(unit.begin(), unit.end(), [](NodeItem *n) { return n->isLocked(); }))
            continue;
        const QPointF c = unitRect(unit).center();
        for (NodeItem *n : unit) {
            NodeState st = n->state();
            before.insert(n, st);
            const QPointF oldC = n->bodySceneCenter();
            QPointF newC = oldC;
            if (axis == Qt::Horizontal) {
                newC.setX(2 * c.x() - oldC.x());
                st.flipH = !st.flipH;
            } else {
                newC.setY(2 * c.y() - oldC.y());
                st.flipV = !st.flipV;
            }
            st.rotation = std::fmod(360.0 - st.rotation, 360.0);  // mirroring reverses the turn
            st.pos += newC - oldC;
            after.insert(n, st);
        }
    }
    QHash<AnnotationItem *, Annotation> ab, aa;
    for (AnnotationItem *a : selectedAnnotations())
        if (a->isDrawing() && !a->isLocked()) {
            Annotation d = a->data();
            ab.insert(a, d);
            flipDrawing(d, axis);
            aa.insert(a, d);
        }
    if (after.isEmpty() && aa.isEmpty())
        return;
    m_undo->beginMacro(tr("Flip"));
    if (!after.isEmpty())
        m_undo->push(new GeometryCommand(before, after, tr("Flip")));
    if (!aa.isEmpty())
        m_undo->push(new AnnotationStateCommand(ab, aa, tr("Flip")));
    m_undo->endMacro();
}

void DiagramScene::matchSizeSelection(MatchSize how)
{
    const QList<NodeItem *> sel = selectedMovableNodes();
    if (sel.size() < 2)
        return;
    NodeItem *ref = sel.contains(m_primary) ? m_primary : sel.first();
    QHash<NodeItem *, NodeState> before, after;
    for (NodeItem *n : sel) {
        if (n == ref)
            continue;
        NodeState st = n->state();
        before.insert(n, st);
        const QPointF c = n->bodySceneCenter();
        if (how != MatchSize::Height) st.size.setWidth(ref->size().width());
        if (how != MatchSize::Width) st.size.setHeight(ref->size().height());
        st.pos = c - QPointF(st.size.width() / 2, st.size.height() / 2);  // keep the centre
        after.insert(n, st);
    }
    m_undo->push(new GeometryCommand(before, after, tr("Same size")));
}

void DiagramScene::spaceSelection(Distribute how, qreal gap)
{
    const auto units = arrangeUnits();
    if (units.size() < 2)
        return;
    QList<QRectF> rects;
    for (const auto &u : units)
        rects << rectOf(u);
    applyOffsets(units, spacingOffsets(rects, how, gap), tr("Space evenly"));
}

bool DiagramScene::selectionHasLocked() const
{
    for (NodeItem *n : selectedNodes())
        if (n->isLocked())
            return true;
    return false;
}

void DiagramScene::setSelectionLocked(bool locked)
{
    QHash<NodeItem *, NodeState> before, after;
    for (NodeItem *n : selectedNodes()) {
        if (n->isLocked() == locked)
            continue;
        NodeState st = n->state();
        before.insert(n, st);
        st.locked = locked;
        after.insert(n, st);
    }
    if (!after.isEmpty())
        m_undo->push(new GeometryCommand(before, after, locked ? tr("Lock") : tr("Unlock")));
    updateHandles();
}

// --- Clipboard -----------------------------------------------------------------

QByteArray DiagramScene::selectionFragment() const
{
    Document frag;
    QSet<QString> ids;
    QList<QGraphicsItem *> sel = selectedItems();
    std::sort(sel.begin(), sel.end(), [](QGraphicsItem *a, QGraphicsItem *b) { return a->zValue() < b->zValue(); });
    for (QGraphicsItem *it : sel)
        if (it->type() == NodeItem::Type) {
            frag.nodes << static_cast<NodeItem *>(it)->data();
            ids.insert(frag.nodes.last().id);
        } else if (it->type() == AnnotationItem::Type) {
            frag.annotations << static_cast<AnnotationItem *>(it)->data();
        }
    if (frag.nodes.isEmpty() && frag.annotations.isEmpty())
        return {};
    for (QGraphicsItem *it : items())
        if (it->type() == LinkItem::Type) {
            const Link l = static_cast<LinkItem *>(it)->data();
            if (ids.contains(l.fromNode) && ids.contains(l.toNode))
                frag.links << l;
        }
    QSet<QString> used;
    for (const Node &n : frag.nodes)
        for (QString g = n.group; !g.isEmpty() && !used.contains(g); g = m_groups.value(g).parent)
            used.insert(g);
    for (const QString &g : used)
        frag.groups << m_groups.value(g);
    return QJsonDocument(frag.toJson()).toJson(QJsonDocument::Compact);
}

void DiagramScene::pasteFragment(const QByteArray &fragment, const QPointF &offset)
{
    QString err;
    const Document frag = Document::fromJson(QJsonDocument::fromJson(fragment).object(), &err);
    if (!err.isEmpty() || (frag.nodes.isEmpty() && frag.annotations.isEmpty()))
        return;

    QHash<QString, QString> newId;
    for (const Group &g : frag.groups)
        newId.insert("g:" + g.id, Document::newId());
    QList<Group> groups;
    for (const Group &g : frag.groups) {
        const QString pid = g.parent.isEmpty() ? QString() : newId.value("g:" + g.parent);
        groups << Group{newId.value("g:" + g.id), pid, g.name};
    }
    // Layers of another page or drawing are not here: the active one instead.
    auto layerHere = [this](const QString &id) {
        return std::any_of(m_page.layers.begin(), m_page.layers.end(), [&](const Layer &l) { return l.id == id; })
            ? id : m_activeLayer;
    };
    qreal top = 0;
    for (NodeItem *other : allNodes())
        top = qMax(top, other->zValue());

    QList<NodeItem *> nodes;
    QHash<QString, NodeItem *> byOldId;
    for (Node n : frag.nodes) {
        const QString old = n.id;
        n.id = Document::newId();
        n.pos += offset;
        n.z = ++top;
        n.group = n.group.isEmpty() ? QString() : newId.value("g:" + n.group);
        n.layer = layerHere(n.layer);
        NodeItem *item = createNode(n);
        nodes << item;
        byOldId.insert(old, item);
    }
    QList<LinkItem *> links;
    for (Link l : frag.links) {
        NodeItem *a = byOldId.value(l.fromNode), *b = byOldId.value(l.toNode);
        if (!a || !b)
            continue;
        l.id = Document::newId();
        for (QPointF &w : l.waypoints)
            w += offset;
        l.fromNode = a->id();
        l.toNode = b->id();
        l.layer = layerHere(l.layer);
        links << new LinkItem(l, a, b);
    }
    QList<AnnotationItem *> anns;
    for (Annotation a : frag.annotations) {
        a.id = Document::newId();
        a.rect.translate(offset);
        a.layer = layerHere(a.layer);
        if (NodeItem *t = byOldId.value(a.target))
            a.target = t->id();  // the callout's device was copied too: follow the copy
        anns << createAnnotationItem(a);
    }
    m_undo->beginMacro(tr("Paste"));
    if (!groups.isEmpty())
        m_undo->push(new FunctionCommand(tr("Paste"),
                                         [this, groups] { for (const Group &g : groups) m_groups.insert(g.id, g); },
                                         [this, groups] { for (const Group &g : groups) m_groups.remove(g.id); }));
    m_undo->push(new AddItemsCommand(this, nodes, links, tr("Paste"), anns));
    m_undo->endMacro();
    applyLayers();
    clearSelection();
    for (NodeItem *n : nodes)
        n->setSelected(true);
    for (AnnotationItem *a : anns)
        a->setSelected(true);
    notifyCallouts();
}

// --- Connectors ------------------------------------------------------------------

void DiagramScene::scheduleRelations()
{
    m_relationsTimer->start();
}

void DiagramScene::refreshRelations()
{
    if (!m_relationsItem) {
        m_relationsItem = new RelationsItem;
        addItem(m_relationsItem);
    }
    m_relationsItem->rebuild(this);
}

void DiagramScene::setSettings(const DocSettings &s)
{
    m_settings = s;
    update();
    emit documentChanged();
}

NodeItem *DiagramScene::nodeById(const QString &id) const
{
    for (QGraphicsItem *it : items())
        if (it->type() == NodeItem::Type && static_cast<NodeItem *>(it)->id() == id)
            return static_cast<NodeItem *>(it);
    return nullptr;
}

QGraphicsItem *DiagramScene::itemById(const QString &id) const
{
    for (QGraphicsItem *it : items()) {
        if (it->type() == NodeItem::Type && static_cast<NodeItem *>(it)->id() == id) return it;
        if (it->type() == LinkItem::Type && static_cast<LinkItem *>(it)->id() == id) return it;
        if (it->type() == AnnotationItem::Type && static_cast<AnnotationItem *>(it)->id() == id) return it;
    }
    return nullptr;
}

void DiagramScene::autoLayout(bool selectionOnly)
{
    QList<NodeItem *> nodes = selectionOnly ? selectedNodes() : QList<NodeItem *>();
    if (nodes.size() < 2) {
        nodes.clear();
        for (QGraphicsItem *it : items())
            if (it->type() == NodeItem::Type)
                nodes << static_cast<NodeItem *>(it);
    }
    nodes.erase(std::remove_if(nodes.begin(), nodes.end(), [](NodeItem *n) { return n->isLocked(); }), nodes.end());
    if (nodes.size() < 2)
        return;
    std::sort(nodes.begin(), nodes.end(), [](NodeItem *a, NodeItem *b) {
        return a->pos().y() != b->pos().y() ? a->pos().y() < b->pos().y() : a->pos().x() < b->pos().x();
    });
    QList<LayoutNode> ln;
    QSet<QString> ids;
    QRectF box;
    for (NodeItem *n : nodes) {
        ln << LayoutNode{n->id(), n->data().size, typeRank(n->data().stencilId)};
        ids.insert(n->id());
        box = box.isNull() ? QRectF(n->pos(), n->data().size) : box.united(QRectF(n->pos(), n->data().size));
    }
    QList<QPair<QString, QString>> edges;
    for (QGraphicsItem *it : items())
        if (it->type() == LinkItem::Type) {
            const Link &l = static_cast<LinkItem *>(it)->data();
            if (ids.contains(l.fromNode) && ids.contains(l.toNode))
                edges << qMakePair(l.fromNode, l.toNode);
        }
    const QHash<QString, QPointF> pos = layeredLayout(ln, edges, snapPoint(box.topLeft()));
    QHash<QGraphicsItem *, QPointF> before, after;
    for (NodeItem *n : nodes) {
        const QPointF p = snapPoint(pos.value(n->id(), n->pos()));
        if (p != n->pos()) {
            before.insert(n, n->pos());
            after.insert(n, p);
        }
    }
    if (after.isEmpty())
        return;
    // The links take new routes: tidy their labels in the same undo step.
    m_undo->beginMacro(tr("Auto layout"));
    m_undo->push(new MoveNodesCommand(before, after, tr("Auto layout"), false));
    QStringList linkIds;
    for (NodeItem *n : nodes)
        for (LinkItem *l : n->links())
            linkIds << l->id();
    linkIds.removeDuplicates();
    if (!linkIds.isEmpty())
        arrangeLabels(linkIds);
    m_undo->endMacro();
}

QList<LinkItem *> DiagramScene::selectedLinks() const
{
    QList<LinkItem *> out;
    for (QGraphicsItem *it : selectedItems())
        if (it->type() == LinkItem::Type)
            out << static_cast<LinkItem *>(it);
    return out;
}

void DiagramScene::setLinksData(const QHash<LinkItem *, Link> &after, const QString &text)
{
    QHash<LinkItem *, Link> before;
    for (auto it = after.cbegin(); it != after.cend(); ++it)
        before.insert(it.key(), it.key()->data());
    if (!after.isEmpty())
        m_undo->push(new LinkStateCommand(this, before, after, text));
}

void DiagramScene::resetSelectedRoutes()
{
    QHash<LinkItem *, Link> after;
    for (LinkItem *l : selectedLinks()) {
        Link d = l->data();
        const Link def;
        if (d.waypoints.isEmpty() && d.labelT == def.labelT && d.labelSide == def.labelSide
            && d.fromIfAt == def.fromIfAt && d.toIfAt == def.toIfAt)
            continue;
        d.waypoints.clear();
        d.labelT = def.labelT;
        d.labelSide = def.labelSide;
        d.fromIfAt = def.fromIfAt;
        d.toIfAt = def.toIfAt;
        after.insert(l, d);
    }
    setLinksData(after, tr("Reset route"));
}

int DiagramScene::arrangeSelectedLabels()
{
    QSet<QString> ids;
    for (LinkItem *l : selectedLinks())
        ids.insert(l->id());
    for (NodeItem *n : selectedNodes())
        for (LinkItem *l : n->links())
            ids.insert(l->id());
    return arrangeLabels(QStringList(ids.cbegin(), ids.cend()));
}

int DiagramScene::arrangeLabels(const QStringList &linkIds)
{
    const QSet<QString> only(linkIds.cbegin(), linkIds.cend());
    QList<LinkItem *> links;
    LabelProblem pb;
    for (QGraphicsItem *it : items()) {
        if (!it->isVisible())
            continue;
        if (it->type() == LinkItem::Type) {
            links << static_cast<LinkItem *>(it);
        } else if (it->type() == NodeItem::Type) {
            auto *n = static_cast<NodeItem *>(it);
            pb.obstacles << n->bodySceneRect();
            if (const QRectF r = n->labelSceneRect(); !r.isEmpty())
                pb.obstacles << r;
        } else if (it->type() == AnnotationItem::Type) {
            auto *a = static_cast<AnnotationItem *>(it);
            const QString kind = a->data().kind;
            const QRectF box = a->boxSceneRect();
            if (kind == QLatin1String("container"))
                pb.obstacles << QRectF(box.left(), box.top(), box.width(), a->titleHeight());
            else if (kind == QLatin1String("text") || kind == QLatin1String("callout") || kind == QLatin1String("pageref"))
                pb.obstacles << box;
        }
    }
    // A stable order, so the same page always gets the same layout.
    std::sort(links.begin(), links.end(), [](LinkItem *a, LinkItem *b) { return a->id() < b->id(); });

    struct Slot {
        LinkItem *link;
        int what;                   // 0 label, 1 from-end name, 2 to-end name
        QList<QPointF> params;      // per candidate: (t, side) or the IfAt value
    };
    QList<Slot> places;
    const bool ifNames = m_settings.interfaceLabels;
    for (int i = 0; i < links.size(); ++i) {
        LinkItem *l = links[i];
        const Link &d = l->data();
        // Lines that labels should leave visible.
        if (d.route == QLatin1String("curved")) {
            QPointF prev = l->path().pointAtPercent(0);
            for (int k = 1; k <= 24; ++k) {
                const QPointF p = l->path().pointAtPercent(k / 24.0);
                pb.lines << QLineF(prev, p);
                pb.lineOwner << i;
                prev = p;
            }
        } else {
            for (int k = 0; k + 1 < l->points().size(); ++k) {
                pb.lines << QLineF(l->points()[k], l->points()[k + 1]);
                pb.lineOwner << i;
            }
        }
        const bool movable = only.isEmpty() || only.contains(d.id);
        // Between devices close together the texts don't fit along the line:
        // let them move away from it too, above or below the icons. The cost
        // keeps them by the line whenever there is a free spot.
        qreal texts = l->labelSceneRect().width();
        if (ifNames)
            texts += l->ifLabelSceneRect(true).width() + l->ifLabelSceneRect(false).width();
        const bool cramped = l->path().length() < texts + 40;
        const QList<int> outwards = cramped ? QList<int>{12, 24, 36, 48, 60, 76, 92, 108, 124} : QList<int>{};
        auto outCost = [](int out) { return 45 + out * 0.4; };
        if (!l->labelSceneRect().isEmpty()) {
            Slot s{l, 0, {}};
            LabelToPlace lab;
            lab.owner = i;
            if (!movable) {
                lab.candidates << LabelCandidate{l->labelSceneRect(), 0};
                s.params << QPointF(d.labelT, d.labelSide);
            } else {
                // Middle of the line first, then further out, on the line or beside it.
                for (int k = 0; k <= 14; ++k) {
                    const qreal t = 0.5 + (k % 2 ? 1 : -1) * ((k + 1) / 2) * 0.05;
                    for (int side : {0, 1, -1}) {
                        lab.candidates << LabelCandidate{l->labelRectAt(t, side), qAbs(t - 0.5) * 40 + (side ? 6 : 0)};
                        s.params << QPointF(t, side);
                    }
                }
                QList<int> outside = outwards;
                if (cramped && ifNames && qAbs(l->points().first().x() - l->points()[1].x()) < 0.01)
                    for (bool fromEnd : {true, false})   // vertical link: past a name beside it
                        outside << int(std::ceil(l->ifLabelSceneRect(fromEnd).width())) + 6;
                for (int out : outside)
                    for (int side : {1 + out, -1 - out}) {
                        lab.candidates << LabelCandidate{l->labelRectAt(0.5, side), outCost(out)};
                        s.params << QPointF(0.5, side);
                    }
            }
            pb.labels << lab;
            places << s;
        }
        for (int end : {1, 2}) {
            const bool fromEnd = end == 1;
            if (!ifNames || l->ifLabelSceneRect(fromEnd).isEmpty())
                continue;
            Slot s{l, end, {}};
            LabelToPlace lab;
            lab.owner = i;
            if (!movable) {
                lab.candidates << LabelCandidate{l->ifLabelSceneRect(fromEnd), 0};
                s.params << (fromEnd ? d.fromIfAt : d.toIfAt);
            } else {
                // On a very short link a name can end up nearer to the other
                // device, and then it says the wrong thing: as bad as a hidden one.
                auto area = [](NodeItem *n) { return n->bodySceneRect().united(n->labelSceneRect()); };
                auto distance = [](const QPointF &p, const QRectF &r) {
                    return std::hypot(std::max({r.left() - p.x(), p.x() - r.right(), 0.0}),
                                      std::max({r.top() - p.y(), p.y() - r.bottom(), 0.0}));
                };
                const QRectF own = area(fromEnd ? l->fromNode() : l->toNode());
                const QRectF other = area(fromEnd ? l->toNode() : l->fromNode());
                auto misleading = [&](const QRectF &r) {
                    return cramped && distance(r.center(), own) > distance(r.center(), other) ? 500.0 : 0.0;
                };
                for (qreal along : {4.0, 14.0, 26.0, 40.0, 56.0})
                    for (int side : {1, -1}) {
                        const QPointF at(along, side);
                        const QRectF r = l->ifLabelRectAt(fromEnd, at);
                        lab.candidates << LabelCandidate{r, along * 0.15 + (side < 0 ? 0.5 : 0) + misleading(r)};
                        s.params << at;
                    }
                // Placed by the middle of the text, so that it works for any
                // font and length of the names.
                const QList<QPointF> &pts = l->points();
                const QLineF first = fromEnd ? QLineF(pts.first(), pts[1]) : QLineF(pts.last(), pts[pts.size() - 2]);
                const QSizeF size = l->ifLabelSceneRect(fromEnd).size();
                const qreal extent = (qAbs(first.dx()) * size.width() + qAbs(first.dy()) * size.height()) / first.length();
                for (int out : outwards)
                    for (qreal middle : {-60.0, -45.0, -30.0, -15.0, 0.0, 15.0, 30.0, 45.0, 60.0})
                        for (int side : {1, -1}) {
                            const QPointF at(middle - extent / 2, side * (1 + out));
                            const QRectF r = l->ifLabelRectAt(fromEnd, at);
                            lab.candidates << LabelCandidate{
                                r, outCost(out) + qAbs(middle + 10) * 0.1 + (side < 0 ? 0.5 : 0) + misleading(r)};
                            s.params << at;
                        }
            }
            pb.labels << lab;
            places << s;
        }
    }
    if (pb.labels.isEmpty())
        return 0;

    const QList<int> choice = placeLabels(pb);
    QHash<LinkItem *, Link> after;
    for (int k = 0; k < places.size(); ++k) {
        const Slot &s = places[k];
        if (!after.contains(s.link))
            after.insert(s.link, s.link->data());
        Link &d = after[s.link];
        const QPointF v = s.params[choice[k]];
        if (s.what == 0) {
            d.labelT = v.x();
            d.labelSide = int(v.y());
        } else if (s.what == 1) {
            d.fromIfAt = v;
        } else {
            d.toIfAt = v;
        }
    }
    for (auto it = after.begin(); it != after.end();) {
        const Link cur = it.key()->data();
        if (qFuzzyCompare(1 + cur.labelT, 1 + it->labelT) && cur.labelSide == it->labelSide
            && cur.fromIfAt == it->fromIfAt && cur.toIfAt == it->toIfAt)
            it = after.erase(it);
        else
            ++it;
    }
    setLinksData(after, tr("Arrange labels"));
    return int(after.size());
}

void DiagramScene::rerouteAll()
{
    for (QGraphicsItem *it : items())
        if (it->type() == LinkItem::Type)
            static_cast<LinkItem *>(it)->updatePath();
    notifyCallouts();
}

void DiagramScene::updateLinkDrag(const QPointF &scenePos)
{
    LinkItem *l = m_linkDrag;
    m_linkMoved = true;
    Link d = m_linkStart;
    const QPointF sp = snapPoint(scenePos);
    switch (m_linkHandleKind) {
    case LinkItem::Handle::Waypoint:
        if (m_linkHandleIndex < 0 || m_linkHandleIndex >= d.waypoints.size())
            return;
        d.waypoints[m_linkHandleIndex] = sp;
        break;
    case LinkItem::Handle::Segment:
        if (d.route != QLatin1String("straight") && d.route != QLatin1String("curved")) {
            const QList<QPointF> pts = LinkItem::movedSegment(m_linkStartPoints, m_linkHandleIndex, sp);
            if (pts.size() >= 2)
                d.waypoints = pts.mid(1, pts.size() - 2);
        } else {
            // Straight: grabbing a segment's middle creates a new bend there.
            if (m_linkHandleIndex < 0 || m_linkHandleIndex > d.waypoints.size())
                return;
            d.waypoints.insert(m_linkHandleIndex, sp);
            m_linkStart = d;
            m_linkHandleKind = LinkItem::Handle::Waypoint;
        }
        break;
    case LinkItem::Handle::Label:
        d.labelT = l->nearestT(scenePos);
        break;
    case LinkItem::Handle::FromEnd:
    case LinkItem::Handle::ToEnd: {
        const QPointF other = m_linkHandleKind == LinkItem::Handle::FromEnd ? m_linkStartPoints.last()
                                                                            : m_linkStartPoints.first();
        if (!m_rubberLine) {
            m_rubberLine = addLine(QLineF(other, scenePos), QPen(QColor(0x25, 0x63, 0xeb), 1.5, Qt::DashLine));
            m_rubberLine->setZValue(10);
        }
        m_rubberLine->setLine(QLineF(other, scenePos));
        showAllPorts(true);
        return;
    }
    default:
        return;
    }
    l->setData(d, l->fromNode(), l->toNode());
}

void DiagramScene::finishLinkDrag(const QPointF &scenePos)
{
    LinkItem *l = m_linkDrag;
    m_linkDrag = nullptr;
    Link d = l->data();
    if (m_linkHandleKind == LinkItem::Handle::FromEnd || m_linkHandleKind == LinkItem::Handle::ToEnd) {
        delete m_rubberLine;
        m_rubberLine = nullptr;
        showAllPorts(m_mode == Mode::Connect);
        const bool fromEnd = m_linkHandleKind == LinkItem::Handle::FromEnd;
        NodeItem *other = fromEnd ? l->toNode() : l->fromNode();
        int port = -1;
        NodeItem *target = m_linkMoved ? linkTargetAt(scenePos, &port, other) : nullptr;
        if (!target || target == other)
            return;
        // Dropped on a port: glue to it. Elsewhere on the shape: automatic side.
        if (fromEnd) { d.fromNode = target->id(); d.fromPort = port; }
        else         { d.toNode = target->id(); d.toPort = port; }
        if (const QString n = target->portName(port); !n.isEmpty())
            d.properties.insert(fromEnd ? QStringLiteral("fromIf") : QStringLiteral("toIf"), n);
        d.waypoints.clear();  // old bends rarely fit the new end
        if (d.fromNode == m_linkOriginal.fromNode && d.toNode == m_linkOriginal.toNode
            && d.fromPort == m_linkOriginal.fromPort && d.toPort == m_linkOriginal.toPort)
            return;
        m_undo->push(new LinkStateCommand(this, {{l, m_linkOriginal}}, {{l, d}}, tr("Reconnect")));
        return;
    }
    if (d.waypoints == m_linkOriginal.waypoints && d.labelT == m_linkOriginal.labelT)
        return;
    m_undo->push(new LinkStateCommand(this, {{l, m_linkOriginal}}, {{l, d}},
                                      m_linkHandleKind == LinkItem::Handle::Label ? tr("Move label") : tr("Edit route"),
                                      true));
}

// --- Text, containers, callouts, formatting -----------------------------------

LinkItem *DiagramScene::linkById(const QString &id) const
{
    for (QGraphicsItem *it : items())
        if (it->type() == LinkItem::Type && static_cast<LinkItem *>(it)->id() == id)
            return static_cast<LinkItem *>(it);
    return nullptr;
}

QList<AnnotationItem *> DiagramScene::allAnnotations() const
{
    QList<AnnotationItem *> out;
    for (QGraphicsItem *it : items())
        if (it->type() == AnnotationItem::Type)
            out << static_cast<AnnotationItem *>(it);
    return out;
}

QList<AnnotationItem *> DiagramScene::selectedAnnotations() const
{
    QList<AnnotationItem *> out;
    for (QGraphicsItem *it : selectedItems())
        if (it->type() == AnnotationItem::Type)
            out << static_cast<AnnotationItem *>(it);
    return out;
}

AnnotationItem *DiagramScene::createAnnotationItem(const Annotation &a)
{
    auto *item = new AnnotationItem(a);
    item->setFlag(QGraphicsItem::ItemIsMovable, !a.locked);
    return item;
}

void DiagramScene::notifyCallouts()
{
    for (AnnotationItem *a : allAnnotations())
        a->targetChanged();
}

AnnotationItem *DiagramScene::addAnnotation(const QString &kind, const QPointF &topLeft, const QString &text)
{
    Annotation a = makeAnnotation(kind);
    a.rect.moveTopLeft(topLeft);
    a.layer = m_activeLayer;
    if (!text.isNull())
        a.text = text;
    // Containers stay behind everything; text and callouts above the devices.
    qreal lo = -1000, hi = 100000;
    for (AnnotationItem *o : allAnnotations()) {
        if (o->isContainer()) lo = qMin(lo, o->zValue());
        else hi = qMax(hi, o->zValue());
    }
    a.z = kind == "container" ? lo - 1 : hi + 1;
    AnnotationItem *item = createAnnotationItem(a);
    m_undo->push(new AddItemsCommand(this, {}, {}, kind == "container" ? tr("Add container")
                                                   : kind == "callout" ? tr("Add callout") : tr("Add text"),
                                     {item}));
    clearSelection();
    item->setSelected(true);
    return item;
}

void DiagramScene::setDrawShape(const QString &shape)
{
    if (isDrawShape(shape))
        m_drawShape = shape;
}

AnnotationItem *DiagramScene::addDrawing(Annotation a, const QString &text)
{
    a.layer = m_activeLayer;
    // On top of the devices and other shapes, below text and callouts.
    qreal top = 0;
    for (QGraphicsItem *it : items())
        if (it->type() == NodeItem::Type
            || (it->type() == AnnotationItem::Type && static_cast<AnnotationItem *>(it)->isDrawing()))
            top = qMax(top, it->zValue());
    a.z = top + 1;
    AnnotationItem *item = createAnnotationItem(a);
    m_undo->push(new AddItemsCommand(this, {}, {}, text, {item}));
    clearSelection();
    item->setSelected(true);
    return item;
}

AnnotationItem *DiagramScene::addShape(const QString &shape, const QRectF &rect)
{
    Annotation a = makeAnnotation(QStringLiteral("shape"));
    a.shape = isDrawShape(shape) ? shape : QStringLiteral("rect");
    a.rect = rect.normalized();
    a.style = m_shapeStyle;
    return addDrawing(a, tr("Add %1").arg(drawShapeName(a.shape).toLower()));
}

AnnotationItem *DiagramScene::addPath(const QList<QPointF> &scenePoints, bool closed, bool smooth)
{
    if (scenePoints.size() < 2)
        return nullptr;
    Annotation a = makeAnnotation(QStringLiteral("path"));
    a.rect = QRectF();
    a.points = scenePoints;
    a.closed = closed && scenePoints.size() >= 3;
    a.smooth = smooth;
    a.style = m_pathStyle;
    if (a.closed && a.style.fill.isEmpty())
        a.style.fill = m_shapeStyle.fill;   // a polygon gets the shapes' fill
    normalizePath(a);
    return addDrawing(a, a.closed ? tr("Add polygon") : smooth ? tr("Add freehand line") : tr("Add line"));
}

QPointF DiagramScene::drawPoint(const QPointF &scenePos, Qt::KeyboardModifiers mods) const
{
    return (mods & Qt::AltModifier) || m_mode == Mode::Freehand ? scenePos : snapPoint(scenePos);
}

void DiagramScene::updateDrawPreview(const QPointF &scenePos, Qt::KeyboardModifiers mods)
{
    QPointF pt = drawPoint(scenePos, mods);
    m_previewOn = true;
    switch (m_mode) {
    case Mode::Shape: {
        Annotation a = makeAnnotation(QStringLiteral("shape"));
        a.shape = m_drawShape;
        a.style = m_shapeStyle;
        QPointF d = pt - m_drawStart;
        if (mods & Qt::ControlModifier) {   // square / circle
            const qreal side = qMax(qAbs(d.x()), qAbs(d.y()));
            d = QPointF(d.x() < 0 ? -side : side, d.y() < 0 ? -side : side);
        }
        a.rect = (mods & Qt::ShiftModifier) ? QRectF(m_drawStart - d, m_drawStart + d).normalized()   // from the centre
                                            : QRectF(m_drawStart, m_drawStart + d).normalized();
        m_preview = a;
        break;
    }
    case Mode::Line: {
        if (mods & Qt::ControlModifier) {   // multiples of 15°
            QLineF l(m_drawStart, scenePos);
            l.setAngle(qRound(l.angle() / 15.0) * 15.0);
            pt = l.p2();
        }
        Annotation a = makeAnnotation(QStringLiteral("path"));
        a.style = m_pathStyle;
        a.rect = QRectF();
        a.points = {m_drawStart, pt};
        normalizePath(a);
        m_preview = a;
        break;
    }
    case Mode::Freehand:
    case Mode::Polyline: {
        if (m_mode == Mode::Freehand) {
            if (m_drawPoints.isEmpty() || QLineF(m_drawPoints.last(), scenePos).length() >= 1.0 / qMax(viewZoom(), 0.05))
                m_drawPoints << scenePos;
        } else if ((mods & Qt::ControlModifier) && !m_drawPoints.isEmpty()) {
            QLineF l(m_drawPoints.last(), scenePos);
            l.setAngle(qRound(l.angle() / 15.0) * 15.0);
            pt = l.p2();
        }
        Annotation a = makeAnnotation(QStringLiteral("path"));
        a.style = m_pathStyle;
        a.rect = QRectF();
        a.points = m_drawPoints;
        if (m_mode == Mode::Polyline)
            a.points << pt;
        if (a.points.size() < 2)
            a.points << a.points.first();
        normalizePath(a);
        m_preview = a;
        break;
    }
    default:
        m_previewOn = false;
        break;
    }
    update();
}

void DiagramScene::finishDrawing(const QPointF &scenePos, Qt::KeyboardModifiers mods)
{
    updateDrawPreview(scenePos, mods);
    const Annotation a = m_preview;
    const Mode mode = m_mode;
    const QList<QPointF> stroke = m_drawPoints;
    m_drawing = false;
    m_previewOn = false;
    m_drawPoints.clear();
    update();
    const qreal tiny = 4 / qMax(viewZoom(), 0.05);
    if (mode == Mode::Shape) {
        QRectF r = a.rect;
        if (r.width() < tiny && r.height() < tiny)   // a click: default size
            r = QRectF(m_drawStart, QSizeF(120, 80));
        else
            r.setSize(r.size().expandedTo(QSizeF(4, 4)));
        addShape(m_drawShape, r);
    } else if (mode == Mode::Line) {
        if (QLineF(a.rect.topLeft() + a.points.first(), a.rect.topLeft() + a.points.last()).length() >= tiny)
            addPath({a.rect.topLeft() + a.points.first(), a.rect.topLeft() + a.points.last()}, false, false);
    } else if (mode == Mode::Freehand) {
        QList<QPointF> pts = simplifyPolyline(stroke, 1.2 / qMax(viewZoom(), 0.05));
        QRectF bounds;
        for (const QPointF &p : pts)
            bounds |= QRectF(p, QSizeF(0.01, 0.01));
        if (pts.size() >= 2 && (bounds.width() >= tiny || bounds.height() >= tiny)) {
            // Ending where it began closes the shape.
            const bool closed = pts.size() >= 4 && QLineF(pts.first(), pts.last()).length() <= 8 / qMax(viewZoom(), 0.05)
                && qMin(bounds.width(), bounds.height()) > 3 * tiny;
            if (closed)
                pts.removeLast();
            addPath(pts, closed, true);
        }
    }
    endDrawingMode();
}

void DiagramScene::finishPolyline()
{
    if (!m_drawing || m_mode != Mode::Polyline)
        return;
    const QList<QPointF> pts = m_drawPoints;
    m_drawing = false;
    m_previewOn = false;
    m_drawPoints.clear();
    update();
    if (pts.size() >= 2)
        addPath(pts, false, false);
    endDrawingMode();
}

void DiagramScene::copyDrawingDefaults(const DiagramScene *other)
{
    if (!other || other == this)
        return;
    m_drawShape = other->m_drawShape;
    m_shapeStyle = other->m_shapeStyle;
    m_pathStyle = other->m_pathStyle;
}

void DiagramScene::cancelDrawing()
{
    m_drawing = false;
    m_previewOn = false;
    m_drawPoints.clear();
    update();
}

void DiagramScene::endDrawingMode()
{
    setMode(Mode::Select);
    emit modeChanged();
}

void DiagramScene::addContainerAroundSelection()
{
    QRectF box;
    for (QGraphicsItem *it : selectedItems())
        if (it->type() == NodeItem::Type || it->type() == AnnotationItem::Type) {
            QRectF r = itemRect(it);
            if (it->type() == NodeItem::Type)
                r = r.adjusted(0, 0, 0, 22);  // room for the label
            box = box.isNull() ? r : box.united(r);
        }
    if (box.isNull()) {
        const QList<QGraphicsView *> vs = views();
        const QPointF c = vs.isEmpty() ? QPointF() : vs.first()->mapToScene(vs.first()->viewport()->rect().center());
        AnnotationItem *a = addAnnotation(QStringLiteral("container"), snapPoint(c - QPointF(160, 110)));
        emit editAnnotationRequested(a);
        return;
    }
    const QFontMetricsF fm(AnnotationItem::fontFor(makeAnnotation("container").style));
    box = box.adjusted(-20, -20 - fm.height() - 8, 20, 20);
    AnnotationItem *a = addAnnotation(QStringLiteral("container"), box.topLeft());
    Annotation d = a->data();
    d.rect = box;
    a->setData(d);
    emit editAnnotationRequested(a);
}

void DiagramScene::addCalloutForNote(int noteIndex)
{
    QGraphicsItem *target = nullptr;
    QString id;
    const auto sel = selectedItems();
    if (sel.size() == 1 && sel.first()->type() == NodeItem::Type) {
        target = sel.first();
        id = static_cast<NodeItem *>(target)->id();
    } else if (sel.size() == 1 && sel.first()->type() == LinkItem::Type) {
        target = sel.first();
        id = static_cast<LinkItem *>(target)->id();
    }
    if (!target)
        return;
    const QRectF tr_ = itemRect(target);
    AnnotationItem *a = addAnnotation(QStringLiteral("callout"), snapPoint(tr_.topRight() + QPointF(60, -40)));
    Annotation d = a->data();
    d.target = id;
    d.noteIndex = noteIndex;
    a->setData(d);
    notifyCallouts();
}

void DiagramScene::setAnnotationText(AnnotationItem *a, const QString &text)
{
    Annotation before = a->data(), after = before;
    if (after.text == text)
        return;
    after.text = text;
    m_undo->push(new AnnotationStateCommand({{a, before}}, {{a, after}}, tr("Edit text")));
}

void DiagramScene::updateAnnotationDrag(const QPointF &scenePos, Qt::KeyboardModifiers mods)
{
    const QPointF m = (mods & Qt::AltModifier) ? scenePos : snapPoint(scenePos);
    if (m_annHandle >= AnnotationItem::kVertex) {
        Annotation d = m_annStart;
        const int i = m_annHandle - AnnotationItem::kVertex;
        if (i >= d.points.size())
            return;
        QPointF target = m;
        // Ctrl: keep the side to the neighbouring corner at a multiple of 15°.
        if ((mods & Qt::ControlModifier) && d.points.size() >= 2) {
            const QPointF anchor = d.rect.topLeft() + d.points[i == 0 ? 1 : i - 1];
            QLineF l(anchor, scenePos);
            l.setAngle(qRound(l.angle() / 15.0) * 15.0);
            target = l.p2();
        }
        d.points[i] = target - d.rect.topLeft();
        normalizePath(d);
        m_annDrag->setData(d);
        return;
    }
    QRectF r = m_annStart.rect;
    switch (m_annHandle) {
    case 0: r.setTopLeft(m); break;
    case 1: r.setTop(m.y()); break;
    case 2: r.setTopRight(m); break;
    case 3: r.setRight(m.x()); break;
    case 4: r.setBottomRight(m); break;
    case 5: r.setBottom(m.y()); break;
    case 6: r.setBottomLeft(m); break;
    case 7: r.setLeft(m.x()); break;
    default: return;
    }
    r = r.normalized();
    Annotation d = m_annStart;
    if (d.kind == QLatin1String("path")) {
        resizePath(d, r);
        m_annDrag->setData(d);
        return;
    }
    const QSizeF minSize = d.kind == QLatin1String("shape") ? QSizeF(4, 4) : QSizeF(20, 16);
    if (r.width() < minSize.width()) r.setWidth(minSize.width());
    if (r.height() < minSize.height()) r.setHeight(minSize.height());
    d.rect = r;
    m_annDrag->setData(d);
}

void DiagramScene::editTextStyle(const std::function<void(ShapeStyle &)> &edit, const QString &text)
{
    QHash<NodeItem *, ShapeStyle> nb, na;
    for (NodeItem *n : selectedNodes()) {
        ShapeStyle st = n->data().labelStyle;
        nb.insert(n, st);
        edit(st);
        na.insert(n, st);
    }
    QHash<AnnotationItem *, Annotation> ab, aa;
    for (AnnotationItem *a : selectedAnnotations()) {
        Annotation d = a->data();
        ab.insert(a, d);
        edit(d.style);
        aa.insert(a, d);
    }
    if (nb.isEmpty() && ab.isEmpty())
        return;
    m_undo->beginMacro(text);
    if (!nb.isEmpty())
        m_undo->push(new FunctionCommand(text,
            [this, na] { for (auto it = na.cbegin(); it != na.cend(); ++it) it.key()->setLabelStyle(it.value()); emit documentChanged(); },
            [this, nb] { for (auto it = nb.cbegin(); it != nb.cend(); ++it) it.key()->setLabelStyle(it.value()); emit documentChanged(); }));
    if (!ab.isEmpty())
        m_undo->push(new AnnotationStateCommand(ab, aa, text));
    m_undo->endMacro();
}

void DiagramScene::editShapeStyle(const std::function<void(ShapeStyle &)> &edit, const QString &text)
{
    QHash<AnnotationItem *, Annotation> ab, aa;
    for (AnnotationItem *a : selectedAnnotations()) {
        Annotation d = a->data();
        ab.insert(a, d);
        edit(d.style);
        aa.insert(a, d);
        // The next shape or line drawn looks like this one.
        if (d.kind == QLatin1String("shape"))
            m_shapeStyle = d.style;
        else if (d.kind == QLatin1String("path"))
            m_pathStyle = d.style;
    }
    if (!ab.isEmpty())
        m_undo->push(new AnnotationStateCommand(ab, aa, text));
}

void DiagramScene::editAnnotations(const std::function<void(Annotation &)> &edit, const QString &text)
{
    QHash<AnnotationItem *, Annotation> ab, aa;
    for (AnnotationItem *a : selectedAnnotations()) {
        Annotation d = a->data();
        const Annotation old = d;
        edit(d);
        if (d.kind == QLatin1String("path"))
            normalizePath(d);
        if (d.shape == old.shape && d.closed == old.closed && d.smooth == old.smooth && d.points == old.points
            && d.rect == old.rect && d.style == old.style && d.text == old.text)
            continue;
        ab.insert(a, old);
        aa.insert(a, d);
    }
    if (!ab.isEmpty())
        m_undo->push(new AnnotationStateCommand(ab, aa, text));
}

void DiagramScene::copyFormat()
{
    const auto sel = selectedItems();
    if (sel.isEmpty())
        return;
    FormatClip c;
    QGraphicsItem *it = sel.first();
    if (it->type() == LinkItem::Type) {
        c.hasLine = true;
        c.line = static_cast<LinkItem *>(it)->data().style;
        c.route = static_cast<LinkItem *>(it)->data().route;
    } else if (it->type() == NodeItem::Type) {
        c.shape = static_cast<NodeItem *>(it)->data().labelStyle;
    } else if (it->type() == AnnotationItem::Type) {
        c.hasShape = true;
        c.shape = static_cast<AnnotationItem *>(it)->data().style;
    } else {
        return;
    }
    c.valid = true;
    m_formatClip = c;
}

void DiagramScene::pasteFormat()
{
    if (!m_formatClip.valid)
        return;
    const FormatClip c = m_formatClip;
    m_undo->beginMacro(tr("Paste format"));
    if (c.hasLine) {
        QHash<LinkItem *, Link> after;
        for (LinkItem *l : selectedLinks()) {
            Link d = l->data();
            d.style = c.line;
            if (d.route != c.route) d.waypoints.clear();
            d.route = c.route;
            after.insert(l, d);
        }
        setLinksData(after, tr("Paste format"));
    } else {
        // Text look goes to devices and annotations; fill and outline to annotations.
        editTextStyle([c](ShapeStyle &s) {
            s.textColor = c.shape.textColor; s.fontSize = c.shape.fontSize;
            s.bold = c.shape.bold; s.italic = c.shape.italic;
        }, tr("Paste format"));
        if (c.hasShape)
            editShapeStyle([c](ShapeStyle &s) {
                s.fill = c.shape.fill; s.line = c.shape.line; s.lineWidth = c.shape.lineWidth;
                s.dash = c.shape.dash; s.align = c.shape.align;
                s.fillOpacity = c.shape.fillOpacity; s.lineOpacity = c.shape.lineOpacity;
                s.arrowStart = c.shape.arrowStart; s.arrowEnd = c.shape.arrowEnd;
            }, tr("Paste format"));
    }
    m_undo->endMacro();
}

QList<DiagramScene::Theme> DiagramScene::themes()
{
    return {
        {tr("Slate (default)"), "#475569", "#3b82f6", "#eff6ff", "#1f2937", "#fffbeb", "#d97706"},
        {tr("Ocean"), "#0e7490", "#0891b2", "#ecfeff", "#164e63", "#f0f9ff", "#0284c7"},
        {tr("Forest"), "#3f6212", "#16a34a", "#f0fdf4", "#14532d", "#fefce8", "#ca8a04"},
        {tr("Graphite"), "#27272a", "#52525b", "#f4f4f5", "#18181b", "#fafafa", "#71717a"},
        {tr("High contrast"), "#000000", "#000000", "#ffffff", "#000000", "#ffffff", "#000000"},
    };
}

void DiagramScene::applyTheme(const Theme &t)
{
    // A theme recolours the whole diagram: lines, containers, callouts, text.
    m_undo->beginMacro(tr("Apply theme %1").arg(t.name));
    QHash<LinkItem *, Link> links;
    for (QGraphicsItem *it : items())
        if (it->type() == LinkItem::Type) {
            Link d = static_cast<LinkItem *>(it)->data();
            d.style.color = t.link;
            links.insert(static_cast<LinkItem *>(it), d);
        }
    setLinksData(links, tr("Apply theme"));
    QHash<AnnotationItem *, Annotation> ab, aa;
    for (AnnotationItem *a : allAnnotations()) {
        Annotation d = a->data();
        ab.insert(a, d);
        d.style.textColor = t.text;
        if (a->isContainer()) { d.style.line = t.container; d.style.fill = t.containerFill; }
        else if (a->isCallout()) { d.style.line = t.calloutLine; d.style.fill = t.calloutFill; }
        aa.insert(a, d);
    }
    if (!ab.isEmpty())
        m_undo->push(new AnnotationStateCommand(ab, aa, tr("Apply theme")));
    QHash<NodeItem *, ShapeStyle> nb, na;
    for (NodeItem *n : allNodes()) {
        ShapeStyle st = n->data().labelStyle;
        nb.insert(n, st);
        st.textColor = t.text;
        na.insert(n, st);
    }
    if (!nb.isEmpty())
        m_undo->push(new FunctionCommand(tr("Apply theme"),
            [this, na] { for (auto it = na.cbegin(); it != na.cend(); ++it) it.key()->setLabelStyle(it.value()); emit documentChanged(); },
            [this, nb] { for (auto it = nb.cbegin(); it != nb.cend(); ++it) it.key()->setLabelStyle(it.value()); emit documentChanged(); }));
    m_undo->endMacro();
}

// --- Pages, layers, printing -------------------------------------------------------

void DiagramScene::setPageInfo(const Document &info)
{
    m_page = Document();
    m_page.pageId = info.pageId;
    m_page.pageName = info.pageName;
    m_page.isBackground = info.isBackground;
    m_page.backgroundPage = info.backgroundPage;
    m_page.setup = info.setup;
    m_page.map = info.map;
    m_page.layers = info.layers;
    if (m_page.map.enabled && !m_mapConnected) {
        // Tiles arrive one by one: repaint as they come.
        m_mapConnected = true;
        connect(&MapTiles::instance(), &MapTiles::tileReady, this, [this] {
            if (showsMap())
                update();
        });
    }
    applyLayers();
    update();
    emit mapChanged();
}

bool DiagramScene::showsMap() const
{
    return m_page.map.enabled || (m_bgScene && m_bgScene->m_page.map.enabled);
}

qreal DiagramScene::viewScale(const QPainter *p)
{
    const QTransform t = p->worldTransform();
    return std::sqrt(std::abs(t.determinant()));
}

void DiagramScene::setBackgroundScene(DiagramScene *bg)
{
    m_bgScene = bg == this ? nullptr : bg;
    if (m_bgScene && m_bgScene->m_page.map.enabled && !m_mapConnected) {
        m_mapConnected = true;
        connect(&MapTiles::instance(), &MapTiles::tileReady, this, [this] {
            if (showsMap())
                update();
        });
    }
    update();
    emit mapChanged();
}

void DiagramScene::setPrintMode(bool on)
{
    if (m_printMode == on)
        return;
    m_printMode = on;
    for (GuideItem *g : guideItems())
        g->setVisible(!on && m_guidesVisible);
    applyLayers();
}

QRectF DiagramScene::contentRect() const
{
    QRectF r;
    for (QGraphicsItem *it : items())
        if (it->isVisible() && it->type() != GuideItem::Type && it->type() > QGraphicsItem::UserType)
            r = r.isNull() ? it->sceneBoundingRect() : r.united(it->sceneBoundingRect());
    return r;
}

QRectF DiagramScene::printRect() const
{
    const QSizeF paper = m_page.setup.size();
    if (!paper.isEmpty())
        return QRectF(QPointF(0, 0), paper);
    QRectF r;
    auto addItems = [&r](const DiagramScene *s) {
        for (QGraphicsItem *it : s->items())
            if (it->isVisible() && it->type() != GuideItem::Type && it->type() > QGraphicsItem::UserType)
                r = r.isNull() ? it->sceneBoundingRect() : r.united(it->sceneBoundingRect());
    };
    addItems(this);
    if (m_bgScene)
        addItems(m_bgScene);
    return r.isNull() ? QRectF(0, 0, 400, 300) : r.adjusted(-20, -20, 20, 20);
}

void DiagramScene::renderPage(QPainter *p, const QRectF &target)
{
    QStringList selIds;
    for (QGraphicsItem *it : selectedItems()) {
        if (it->type() == NodeItem::Type) selIds << static_cast<NodeItem *>(it)->id();
        else if (it->type() == LinkItem::Type) selIds << static_cast<LinkItem *>(it)->data().id;
        else if (it->type() == AnnotationItem::Type) selIds << static_cast<AnnotationItem *>(it)->data().id;
    }
    clearSelection();
    const bool wasPrint = m_printMode;
    setPrintMode(true);
    const QRectF src = printRect();
    const QPointer<DiagramScene> self(this);
    const QPointer<DiagramScene> bg(m_bgScene);
    if (showsMap() && MapTiles::instance().online()) {
        // Printouts and exports wait (a little) for the tiles they show.
        const qreal scale = std::min(target.width() / std::max(1.0, src.width()),
                                     target.height() / std::max(1.0, src.height()))
            * std::sqrt(std::abs(p->worldTransform().determinant()));
        if (m_page.map.enabled) {
            MapTiles::instance().fetchAndWait(src, m_page.map, scale, 15000);
            if (!self)
                return;
        }
        if (bg && bg->m_page.map.enabled) {
            MapTiles::instance().fetchAndWait(src, bg->m_page.map, scale, 15000);
            if (!self)
                return;
        }
    }
    render(p, target, src, Qt::KeepAspectRatio);
    if (showsMap()) {
        // The map's licence wants the attribution on every copy.
        const qreal s = std::min(target.width() / std::max(1.0, src.width()),
                                 target.height() / std::max(1.0, src.height()));
        const QSizeF used = src.size() * s;
        const QRectF area(target.topLeft() + QPointF((target.width() - used.width()) / 2,
                                                     (target.height() - used.height()) / 2), used);
        p->save();
        QFont f = p->font();
        f.setPixelSize(std::max(6, int(std::round(9 * s))));
        p->setFont(f);
        const QString text = MapTiles::instance().attribution();
        const QFontMetricsF fm(f);
        const qreal pad = 3 * s;
        QRectF box(0, 0, fm.horizontalAdvance(text) + 2 * pad, fm.height() + pad);
        box.moveBottomRight(area.bottomRight());
        p->fillRect(box, QColor(255, 255, 255, 200));
        p->setPen(QColor(0x33, 0x33, 0x33));
        p->drawText(box, Qt::AlignCenter, text);
        p->restore();
    }
    setPrintMode(wasPrint);
    for (const QString &id : std::as_const(selIds))
        if (QGraphicsItem *it = itemById(id))
            it->setSelected(true);
}

QString DiagramScene::itemLayer(const QGraphicsItem *it)
{
    if (it->type() == NodeItem::Type) return static_cast<const NodeItem *>(it)->data().layer;
    if (it->type() == LinkItem::Type) return static_cast<const LinkItem *>(it)->data().layer;
    if (it->type() == AnnotationItem::Type) return static_cast<const AnnotationItem *>(it)->data().layer;
    return {};
}

void DiagramScene::setItemLayer(QGraphicsItem *it, const QString &id)
{
    if (it->type() == NodeItem::Type) {
        static_cast<NodeItem *>(it)->setLayer(id);
    } else if (it->type() == LinkItem::Type) {
        auto *l = static_cast<LinkItem *>(it);
        Link d = l->data();
        d.layer = id;
        l->setData(d, l->fromNode(), l->toNode());
    } else if (it->type() == AnnotationItem::Type) {
        auto *a = static_cast<AnnotationItem *>(it);
        Annotation d = a->data();
        d.layer = id;
        a->setData(d);
    }
}

void DiagramScene::applyLayers()
{
    QHash<QString, Layer> byId;
    for (const Layer &l : m_page.layers)
        byId.insert(l.id, l);
    auto shown = [&](const QString &layer) {
        if (layer.isEmpty() || !byId.contains(layer))
            return true;
        const Layer &l = byId[layer];
        return l.visible && (!m_printMode || l.printable);
    };
    auto locked = [&](const QString &layer) { return byId.contains(layer) && byId[layer].locked; };
    for (QGraphicsItem *it : items()) {
        const int t = it->type();
        if (t != NodeItem::Type && t != LinkItem::Type && t != AnnotationItem::Type)
            continue;
        const QString layer = itemLayer(it);
        bool visible = shown(layer);
        if (t == LinkItem::Type) {
            // A link whose device is hidden would dangle: hide it too.
            auto *l = static_cast<LinkItem *>(it);
            visible = visible && shown(l->fromNode()->data().layer) && shown(l->toNode()->data().layer);
        }
        it->setVisible(visible);
        const bool lock = locked(layer);
        if (lock && it->isSelected())
            it->setSelected(false);
        it->setFlag(QGraphicsItem::ItemIsSelectable, !lock);
        if (t == NodeItem::Type)
            it->setFlag(QGraphicsItem::ItemIsMovable,
                        !lock && m_mode == Mode::Select && !static_cast<NodeItem *>(it)->isLocked());
        else if (t == AnnotationItem::Type)
            it->setFlag(QGraphicsItem::ItemIsMovable, !lock && !static_cast<AnnotationItem *>(it)->isLocked());
    }
    update();
}

void DiagramScene::setLayers(const QList<Layer> &layers)
{
    const QList<Layer> before = m_page.layers;
    // Items on a removed layer go back to "no layer".
    QHash<QGraphicsItem *, QString> orphanBefore;
    QSet<QString> keep;
    for (const Layer &l : layers)
        keep.insert(l.id);
    for (QGraphicsItem *it : items()) {
        const QString id = itemLayer(it);
        if (!id.isEmpty() && !keep.contains(id))
            orphanBefore.insert(it, id);
    }
    auto apply = [this](const QList<Layer> &ls) {
        m_page.layers = ls;
        if (!m_activeLayer.isEmpty()
            && std::none_of(ls.begin(), ls.end(), [this](const Layer &l) { return l.id == m_activeLayer; }))
            m_activeLayer.clear();
        applyLayers();
        emit layersChanged();
        emit documentChanged();
    };
    m_undo->push(new FunctionCommand(tr("Change layers"),
        [this, layers, orphanBefore, apply] {
            for (auto it = orphanBefore.cbegin(); it != orphanBefore.cend(); ++it)
                setItemLayer(it.key(), QString());
            apply(layers);
        },
        [this, before, orphanBefore, apply] {
            for (auto it = orphanBefore.cbegin(); it != orphanBefore.cend(); ++it)
                setItemLayer(it.key(), it.value());
            apply(before);
        }));
}

void DiagramScene::assignSelectionToLayer(const QString &id)
{
    QHash<QGraphicsItem *, QString> before;
    for (QGraphicsItem *it : selectedItems())
        if (it->type() == NodeItem::Type || it->type() == LinkItem::Type || it->type() == AnnotationItem::Type)
            if (itemLayer(it) != id)
                before.insert(it, itemLayer(it));
    if (before.isEmpty())
        return;
    m_undo->push(new FunctionCommand(tr("Move to layer"),
        [this, before, id] {
            for (auto it = before.cbegin(); it != before.cend(); ++it)
                setItemLayer(it.key(), id);
            applyLayers();
            emit documentChanged();
        },
        [this, before] {
            for (auto it = before.cbegin(); it != before.cend(); ++it)
                setItemLayer(it.key(), it.value());
            applyLayers();
            emit documentChanged();
        }));
}

AnnotationItem *DiagramScene::addPageReference(const QString &pageId, const QPointF &topLeft)
{
    AnnotationItem *a = addAnnotation(QStringLiteral("pageref"), snapPoint(topLeft));
    Annotation d = a->data();
    d.target = pageId;
    a->setData(d);
    return a;
}

// --- Ruler guides ----------------------------------------------------------------

QList<GuideItem *> DiagramScene::guideItems() const
{
    QList<GuideItem *> out;
    for (QGraphicsItem *it : items(Qt::AscendingOrder))
        if (it->type() == GuideItem::Type)
            out << static_cast<GuideItem *>(it);
    return out;
}

QList<Guide> DiagramScene::guides() const
{
    QList<Guide> out;
    for (GuideItem *g : guideItems())
        out << g->data();
    std::sort(out.begin(), out.end(), [](const Guide &a, const Guide &b) { return a.id < b.id; });
    return out;
}

void DiagramScene::setGuides(const QList<Guide> &guides)
{
    for (GuideItem *g : guideItems()) {
        removeItem(g);
        delete g;
    }
    for (const Guide &g : guides) {
        auto *item = new GuideItem(g);
        item->setVisible(m_guidesVisible);
        addItem(item);
    }
    emit documentChanged();
}

void DiagramScene::addGuide(Qt::Orientation o, qreal pos)
{
    QList<Guide> after = guides();
    after << Guide{Document::newId(), o, m_snap ? qRound(pos / kGrid) * kGrid : pos};
    m_undo->push(new GuidesCommand(this, guides(), after, tr("Add guide")));
}

void DiagramScene::setGuidePreview(Qt::Orientation o, qreal pos)
{
    m_guidePreviewOn = true;
    m_guidePreviewOrientation = o;
    m_guidePreviewPos = pos;
    update();
}

void DiagramScene::clearGuidePreview()
{
    m_guidePreviewOn = false;
    update();
}

void DiagramScene::setGuidesVisible(bool on)
{
    m_guidesVisible = on;
    for (GuideItem *g : guideItems())
        g->setVisible(on);
}

} // namespace netd
