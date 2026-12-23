// SPDX-License-Identifier: GPL-3.0-or-later
#include "canvas/NodeItem.h"
#include "canvas/DiagramScene.h"
#include "canvas/LinkItem.h"
#include "stencils/StencilLibrary.h"

#include <QFontMetricsF>
#include <QPainter>
#include <QPainterPath>
#include <QStyleOptionGraphicsItem>
#include <QSvgRenderer>
#include <QtMath>

namespace netd {

static constexpr qreal kLabelHeight = 18.0;

NodeItem::NodeItem(const Node &data)
    : m_data(data)
    , m_stencil(StencilLibrary::instance().find(data.stencilId))
{
    setFlags(ItemIsSelectable | ItemIsMovable | ItemSendsGeometryChanges);
    setAcceptHoverEvents(true);
    setPos(data.pos);
    setZValue(data.z > 0 ? data.z : 1);
    if (data.locked)
        setFlag(ItemIsMovable, false);
    updateToolTip();
}

Node NodeItem::data() const
{
    Node n = m_data;
    n.pos = pos();
    n.z = zValue();
    return n;
}

void NodeItem::setLabel(const QString &label)
{
    prepareGeometryChange();
    m_data.label = label;
    update();
    updateLinks();
    emit changed();
}

void NodeItem::setProperties(const QVariantMap &props)
{
    m_data.properties = props;
    emit changed();
}

void NodeItem::setNotes(const QList<Note> &notes)
{
    m_data.notes = notes;
    updateToolTip();
    update();
    emit changed();
}

QRectF NodeItem::noteBadgeRect() const
{
    // A small folded-page badge on the top-right corner of the body.
    const QRectF vb = visualBodyRect();
    return QRectF(vb.right() - 6, vb.top() - 6, 12, 14);
}

void NodeItem::updateToolTip()
{
    QStringList parts;
    for (const Note &n : m_data.notes) {
        QStringList lines = n.body.split('\n');
        const bool more = lines.size() > 8;
        lines = lines.mid(0, 8);
        parts << QStringLiteral("<b>%1</b><pre>%2%3</pre>")
                     .arg(n.title.toHtmlEscaped(), lines.join('\n').toHtmlEscaped(),
                          more ? QStringLiteral("\n…") : QString());
    }
    setToolTip(parts.join(QString()));
}


QTransform NodeItem::transformFor(const QSizeF &size, qreal rotation, bool flipH, bool flipV)
{
    const QPointF c(size.width() / 2, size.height() / 2);
    QTransform t;
    t.translate(c.x(), c.y());
    t.rotate(rotation);
    t.scale(flipH ? -1 : 1, flipV ? -1 : 1);
    t.translate(-c.x(), -c.y());
    return t;
}

QTransform NodeItem::bodyTransform() const
{
    return transformFor(m_data.size, m_data.rotation, m_data.flipH, m_data.flipV);
}

QRectF NodeItem::visualRectFor(const NodeState &s)
{
    return transformFor(s.size, s.rotation, s.flipH, s.flipV)
        .mapRect(QRectF(QPointF(0, 0), s.size))
        .translated(s.pos);
}

NodeState NodeItem::state() const
{
    return {pos(), m_data.size, m_data.rotation, m_data.flipH, m_data.flipV, m_data.locked};
}

void NodeItem::setState(const NodeState &s)
{
    prepareGeometryChange();
    m_data.size = s.size;
    m_data.rotation = s.rotation;
    m_data.flipH = s.flipH;
    m_data.flipV = s.flipV;
    m_data.locked = s.locked;
    auto *ds = qobject_cast<DiagramScene *>(scene());
    setFlag(ItemIsMovable, !s.locked && (!ds || ds->mode() == DiagramScene::Mode::Select));
    if (pos() != s.pos)
        setPos(s.pos);       // updates links through itemChange
    else
        updateLinks();
    update();
    emit changed();
}

void NodeItem::updateLinks()
{
    for (LinkItem *l : m_links)
        l->updatePath();
}

void NodeItem::setShowHandles(bool show)
{
    if (show == m_showHandles)
        return;
    prepareGeometryChange();
    m_showHandles = show;
    update();
}

static constexpr qreal kRotateHandleOffset = 22.0;

QList<QPointF> NodeItem::handlePoints() const
{
    const QRectF r = visualBodyRect().adjusted(-3, -3, 3, 3);
    const qreal cx = r.center().x(), cy = r.center().y();
    return {r.topLeft(), {cx, r.top()}, r.topRight(), {r.right(), cy},
            r.bottomRight(), {cx, r.bottom()}, r.bottomLeft(), {r.left(), cy},
            {cx, r.top() - kRotateHandleOffset}};
}

NodeItem::Handle NodeItem::handleAt(const QPointF &scenePos, qreal zoom) const
{
    if (!m_showHandles || m_data.locked)
        return NoHandle;
    const QPointF p = mapFromScene(scenePos);
    const qreal tol = 6.0 / qMax(zoom, 0.05);
    const QList<QPointF> hs = handlePoints();
    for (int i = int(hs.size()) - 1; i >= 0; --i)
        if (qAbs(hs[i].x() - p.x()) <= tol && qAbs(hs[i].y() - p.y()) <= tol)
            return Handle(i);
    return NoHandle;
}

QFont NodeItem::labelFont() const
{
    QFont f;
    f.setPointSizeF(qMax(4.0, m_data.labelStyle.fontSize));
    f.setBold(m_data.labelStyle.bold);
    f.setItalic(m_data.labelStyle.italic);
    return f;
}

void NodeItem::setLabelStyle(const ShapeStyle &s)
{
    prepareGeometryChange();
    m_data.labelStyle = s;
    update();
    updateLinks();
}

QRectF NodeItem::labelRect() const
{
    const QFontMetricsF fm(labelFont());
    const QRectF vb = visualBodyRect();
    // The widest line sets the width; every line after the first adds its height.
    const QStringList lines = m_data.label.split('\n');
    qreal w = vb.width();
    for (const QString &line : lines)
        w = qMax(w, fm.horizontalAdvance(line) + 8);
    const qreal h = qMax(kLabelHeight, fm.height() + 2) + (lines.size() - 1) * fm.lineSpacing();
    return QRectF(vb.center().x() - w / 2, vb.bottom() + 2, w, h);
}

QRectF NodeItem::boundingRect() const
{
    QRectF r = visualBodyRect().united(labelRect()).adjusted(-8, -8, 8, 8);
    if (m_showHandles)
        r = r.united(visualBodyRect().adjusted(-10, -kRotateHandleOffset - 10, 10, 10));
    return r;
}

QPainterPath NodeItem::shape() const
{
    QPainterPath p;
    p.addRect(visualBodyRect().adjusted(-4, -4, 4, 4).united(labelRect()));
    return p;
}

void NodeItem::paint(QPainter *p, const QStyleOptionGraphicsItem *, QWidget *)
{
    p->setRenderHint(QPainter::Antialiasing);
    const QRectF body = bodyRect();

    p->save();
    p->setTransform(bodyTransform(), true);
    if (m_stencil && m_stencil->renderer)
        m_stencil->renderer->render(p, body);
    else {
        p->setPen(QPen(Qt::gray, 1.5, Qt::DashLine));
        p->drawRoundedRect(body, 6, 6);
        p->drawText(body, Qt::AlignCenter, QStringLiteral("?"));
    }
    p->restore();

    if (!m_data.label.isEmpty()) {
        QColor tc(m_data.labelStyle.textColor);
        p->setPen(tc.isValid() ? tc : QColor(0x1f, 0x29, 0x37));
        p->setFont(labelFont());
        p->drawText(labelRect(), Qt::AlignHCenter | Qt::AlignTop | Qt::TextDontClip, m_data.label);
        p->setFont(QFont());
    }

    const QRectF vb = visualBodyRect();
    // Badges are editing aids: not on paper, PDF or exported images.
    auto *ds = qobject_cast<DiagramScene *>(scene());
    const bool printing = ds && ds->printMode();
    if (!m_data.notes.isEmpty() && !printing) {
        const QRectF b = noteBadgeRect();
        const qreal fold = 4;
        QPainterPath page;
        page.moveTo(b.topLeft());
        page.lineTo(b.right() - fold, b.top());
        page.lineTo(b.right(), b.top() + fold);
        page.lineTo(b.bottomRight());
        page.lineTo(b.bottomLeft());
        page.closeSubpath();
        p->setPen(QPen(QColor(0xb4, 0x53, 0x09), 1));
        p->setBrush(QColor(0xfe, 0xf3, 0xc7));
        p->drawPath(page);
        for (int i = 0; i < 3; ++i) {
            const qreal y = b.top() + 5 + i * 3;
            p->drawLine(QPointF(b.left() + 2.5, y), QPointF(b.right() - 2.5, y));
        }
    }

    if (m_data.locked && !printing) {
        // Small padlock on the top-left corner.
        const QPointF o = vb.topLeft() + QPointF(-5, -6);
        p->setPen(QPen(QColor(0x47, 0x55, 0x69), 1.3));
        p->setBrush(Qt::NoBrush);
        p->drawArc(QRectF(o.x() + 2, o.y(), 6, 7), 0, 180 * 16);
        p->setBrush(QColor(0x94, 0xa3, 0xb8));
        p->drawRect(QRectF(o.x() + 0.5, o.y() + 4, 9, 7));
    }

    const QColor accent(0x25, 0x63, 0xeb);
    if (isSelected()) {
        p->setPen(QPen(m_data.locked ? QColor(0x94, 0xa3, 0xb8) : accent, 1.2, Qt::DashLine));
        p->setBrush(Qt::NoBrush);
        p->drawRect(vb.adjusted(-3, -3, 3, 3));
    }

    if (m_showHandles && !m_data.locked) {
        const qreal z = qMax(p->worldTransform().m11(), 0.05);
        const qreal hs = 3.5 / z;
        const QList<QPointF> hp = handlePoints();
        p->setPen(QPen(accent, 1.0 / z));
        p->drawLine(hp[Top], hp[Rotate]);
        p->setBrush(Qt::white);
        for (int i = 0; i < 8; ++i)
            p->drawRect(QRectF(hp[i] - QPointF(hs, hs), QSizeF(2 * hs, 2 * hs)));
        p->setBrush(QColor(0xdb, 0xea, 0xfe));
        p->drawEllipse(hp[Rotate], hs * 1.3, hs * 1.3);
    }

    if (m_showPorts || m_hover) {
        p->setPen(QPen(accent, 1.2));
        p->setBrush(Qt::white);
        for (int i = 0; i < portCount(); ++i)
            p->drawEllipse(mapFromScene(portScenePos(i)), 3.5, 3.5);
    }
}

QList<QPointF> NodeItem::ports() const
{
    if (m_stencil && !m_stencil->ports.isEmpty())
        return m_stencil->ports;
    return {{0.5, 0}, {1, 0.5}, {0.5, 1}, {0, 0.5}};
}

int NodeItem::portCount() const { return int(ports().size()); }

QPointF NodeItem::portBodyPos(int index) const
{
    const QPointF r = ports().value(index, QPointF(0.5, 0.5));
    return bodyTransform().map(QPointF(r.x() * m_data.size.width(), r.y() * m_data.size.height()));
}

QPointF NodeItem::portScenePos(int index) const
{
    const QList<QPointF> ps = ports();
    if (index < 0 || index >= ps.size())
        return mapToScene(bodyRect().center());
    const QPointF r = ps[index];
    QPointF pt = portBodyPos(index);
    if (r.y() >= 0.98 && portDirection(index).y() > 0 && !m_data.label.isEmpty())
        pt.ry() = qMax(pt.y(), labelRect().bottom());  // below the label so links don't cross it
    return mapToScene(pt);
}

QPointF NodeItem::portDirection(int index) const
{
    const QList<QPointF> ps = ports();
    if (index < 0 || index >= ps.size())
        return {0, 0};
    // Out through the nearest side of the body: ports drawn on a switch's front
    // panel leave up or down, not sideways.
    const QPointF r = ps[index];
    const qreal w = m_data.size.width(), h = m_data.size.height();
    const qreal left = r.x() * w, right = (1 - r.x()) * w, top = r.y() * h, bottom = (1 - r.y()) * h;
    const qreal m = std::min({left, right, top, bottom});
    QPointF local = m == top ? QPointF(0, -1) : m == bottom ? QPointF(0, 1) : m == left ? QPointF(-1, 0) : QPointF(1, 0);
    const QTransform t = bodyTransform();
    const QPointF d = t.map(local) - t.map(QPointF(0, 0));
    if (qAbs(d.x()) >= qAbs(d.y()))
        return {d.x() < 0 ? -1.0 : 1.0, 0};
    return {0, d.y() < 0 ? -1.0 : 1.0};
}

QString NodeItem::portName(int index) const
{
    return m_stencil && !m_stencil->ports.isEmpty() ? m_stencil->portNames.value(index) : QString();
}

qreal NodeItem::portDistance(int index, const QPointF &scenePos) const
{
    const QPointF a = mapToScene(portBodyPos(index)), b = portScenePos(index);
    const QPointF ab = b - a;
    const qreal len2 = QPointF::dotProduct(ab, ab);
    const qreal t = len2 > 0 ? qBound(0.0, QPointF::dotProduct(scenePos - a, ab) / len2, 1.0) : 0.0;
    return QLineF(scenePos, a + ab * t).length();
}

int NodeItem::nearestPort(const QPointF &scenePos) const
{
    int best = -1;
    qreal bestDist = std::numeric_limits<qreal>::max();
    for (int i = 0; i < portCount(); ++i) {
        const qreal d = portDistance(i, scenePos);
        if (d < bestDist) {
            bestDist = d;
            best = i;
        }
    }
    return best;
}

void NodeItem::setShowPorts(bool show)
{
    m_showPorts = show;
    update();
}

QVariant NodeItem::itemChange(GraphicsItemChange change, const QVariant &value)
{
    if (change == ItemPositionChange) {
        if (auto *ds = qobject_cast<DiagramScene *>(scene()))
            return ds->constrainDrag(this, value.toPointF());
    }
    if (change == ItemPositionHasChanged || change == ItemVisibleHasChanged) {
        updateLinks();
        if (auto *s = qobject_cast<DiagramScene *>(scene()))
            s->scheduleRelations();
    }
    return QGraphicsObject::itemChange(change, value);
}

void NodeItem::hoverEnterEvent(QGraphicsSceneHoverEvent *e)
{
    m_hover = true;
    update();
    QGraphicsObject::hoverEnterEvent(e);
}

void NodeItem::hoverLeaveEvent(QGraphicsSceneHoverEvent *e)
{
    m_hover = false;
    update();
    QGraphicsObject::hoverLeaveEvent(e);
}

} // namespace netd
