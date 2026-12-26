// SPDX-License-Identifier: GPL-3.0-or-later
#include "canvas/LinkItem.h"
#include "canvas/DiagramScene.h"
#include "canvas/NodeItem.h"
#include "core/Routing.h"

#include <QFontMetricsF>
#include <QPainter>
#include <QPainterPathStroker>
#include <QtMath>

namespace netd {

static constexpr qreal kStub = 16.0;   // straight segment leaving a port
static constexpr qreal kJump = 5.0;    // radius of a line jump

LinkItem::LinkItem(const Link &data, NodeItem *from, NodeItem *to)
    : m_data(data), m_from(from), m_to(to)
{
    setFlags(ItemIsSelectable);
    setZValue(0);
    updatePath();
    setNotes(m_data.notes);
}

void LinkItem::setLabel(const QString &label)
{
    prepareGeometryChange();
    m_data.label = label;
    updateLabelRects();
    update();
}

void LinkItem::setProperties(const QVariantMap &props)
{
    prepareGeometryChange();  // interface labels may change size
    m_data.properties = props;
    updateLabelRects();
    update();
}

void LinkItem::setNotes(const QList<Note> &notes)
{
    m_data.notes = notes;
    QStringList titles;
    for (const Note &n : notes)
        titles << n.title.toHtmlEscaped();
    // Always rich text: otherwise Qt shows the escaped "&amp;" as it is.
    setToolTip(titles.isEmpty() ? QString()
                                : QStringLiteral("<qt>%1</qt>").arg(QObject::tr("Notes: %1").arg(titles.join(", "))));
    update();
}

void LinkItem::setData(const Link &data, NodeItem *from, NodeItem *to)
{
    const bool reglue = from != m_from || to != m_to;
    if (reglue && scene())
        detach();
    m_data = data;
    m_from = from;
    m_to = to;
    if (reglue && scene())
        attach();
    setNotes(m_data.notes);
    updatePath();
}

void LinkItem::attach()
{
    m_from->attachLink(this);
    m_to->attachLink(this);
    updatePath();
}

void LinkItem::detach()
{
    m_from->detachLink(this);
    m_to->detachLink(this);
}

void LinkItem::resolvePorts(int *fp, int *tp) const
{
    // Explicit ports, or the closest pair when "auto" (-1).
    *fp = m_data.fromPort;
    *tp = m_data.toPort;
    if (*fp >= 0 && *tp >= 0)
        return;
    qreal best = std::numeric_limits<qreal>::max();
    for (int i = 0; i < m_from->portCount(); ++i)
        for (int j = 0; j < m_to->portCount(); ++j) {
            if (m_data.fromPort >= 0 && i != m_data.fromPort) continue;
            if (m_data.toPort >= 0 && j != m_data.toPort) continue;
            const qreal d = QLineF(m_from->portScenePos(i), m_to->portScenePos(j)).length();
            if (d < best) { best = d; *fp = i; *tp = j; }
        }
}

void LinkItem::updatePath()
{
    int fp, tp;
    resolvePorts(&fp, &tp);
    const QPointF a = m_from->portScenePos(fp), b = m_to->portScenePos(tp);
    const QPointF da = m_from->portDirection(fp), db = m_to->portDirection(tp);

    QList<QPointF> pts;
    if (m_data.route == "straight" || m_data.route == "curved") {
        pts << a << m_data.waypoints << b;
    } else if (!m_data.waypoints.isEmpty()) {
        QList<QPointF> raw{a, a + da * kStub};
        raw << m_data.waypoints << b + db * kStub << b;
        pts = orthogonalize(raw, da);
    } else {
        QList<QRectF> obstacles;
        if (scene())
            for (QGraphicsItem *it : scene()->items())
                if (it->type() == NodeItem::Type && it->isVisible())
                    obstacles << static_cast<NodeItem *>(it)->bodySceneRect();
        pts = routeOrthogonal(a, da, b, db, obstacles, kStub);
    }
    m_points = pts;

    QPainterPath path;
    if (m_data.route == "curved") {
        // Smooth curve through the points (Catmull-Rom as cubic Béziers).
        // Without bend points, leave and enter along the port directions.
        path.moveTo(a);
        if (m_data.waypoints.isEmpty()) {
            const qreal k = qMax(30.0, QLineF(a, b).length() / 3);
            path.cubicTo(a + da * k, b + db * k, b);
        } else {
            QList<QPointF> c{a - (pts[1] - a)};
            c << pts << b + (b - pts[pts.size() - 2]);
            for (int i = 1; i + 2 < c.size(); ++i)
                path.cubicTo(c[i] + (c[i + 1] - c[i - 1]) / 6, c[i + 1] - (c[i + 2] - c[i]) / 6, c[i + 1]);
        }
    } else {
        path.moveTo(pts.first());
        for (int i = 1; i < pts.size(); ++i)
            path.lineTo(pts[i]);
    }
    prepareGeometryChange();
    setPath(path);
    updateLabelRects();
}

QFont LinkItem::labelFont()
{
    return QFont();
}

QFont LinkItem::ifFont()
{
    QFont f;
    f.setPointSizeF(qMax(6.0, f.pointSizeF() - 1.5));
    return f;
}

QString LinkItem::ifName(bool fromEnd) const
{
    return m_data.properties.value(fromEnd ? QStringLiteral("fromIf") : QStringLiteral("toIf")).toString();
}

// Half the extent of a w x h box measured along unit vector v.
static qreal halfExtent(const QSizeF &s, const QPointF &v)
{
    return (qAbs(v.x()) * s.width() + qAbs(v.y()) * s.height()) / 2;
}

// Left of travel direction u, on screen (y grows downwards).
static QPointF leftOf(const QPointF &u)
{
    return QPointF(u.y(), -u.x());
}

static QPointF unit(const QPointF &v)
{
    const qreal len = std::hypot(v.x(), v.y());
    return len < 1e-9 ? QPointF(1, 0) : v / len;
}

QRectF LinkItem::labelRectAt(qreal t, int side) const
{
    if (m_data.label.isEmpty() || path().isEmpty())
        return {};
    const QFontMetricsF fm(labelFont());
    const QSizeF size = fm.size(0, m_data.label) + QSizeF(6, 2);
    t = qBound(0.0, t, 1.0);
    QPointF c = path().pointAtPercent(t);
    if (side != 0) {
        const QPointF u = unit(path().pointAtPercent(qMin(1.0, t + 0.002)) - path().pointAtPercent(qMax(0.0, t - 0.002)));
        const QPointF n = leftOf(u) * (side > 0 ? 1 : -1);
        c += n * (halfExtent(size, n) + m_data.style.width / 2 + 3 + (qAbs(side) - 1));
    }
    QRectF r(QPointF(), size);
    r.moveCenter(c);
    return r;
}

QRectF LinkItem::ifLabelRectAt(bool fromEnd, const QPointF &at) const
{
    const QString text = ifName(fromEnd);
    if (text.isEmpty() || m_points.size() < 2)
        return {};
    const QPointF end = fromEnd ? m_points.first() : m_points.last();
    const QPointF next = fromEnd ? m_points[1] : m_points[m_points.size() - 2];
    if (QLineF(end, next).length() < 0.01)
        return {};
    const QPointF u = unit(next - end);
    const QPointF n = leftOf(u) * (at.y() < 0 ? -1 : 1);
    const QFontMetricsF fm(ifFont());
    const QSizeF size = fm.size(0, text) + QSizeF(4, 0);
    QRectF r(QPointF(), size);
    const qreal extra = qMax(0.0, qAbs(at.y()) - 1);
    r.moveCenter(end + u * (at.x() + halfExtent(size, u))
                 + n * (halfExtent(size, n) + m_data.style.width / 2 + 2 + extra));
    return r;
}

void LinkItem::updateLabelRects()
{
    m_labelRect = labelRectAt(m_data.labelT, m_data.labelSide);
    m_fromIfRect = ifLabelRectAt(true, m_data.fromIfAt);
    m_toIfRect = ifLabelRectAt(false, m_data.toIfAt);
}

QList<QPointF> LinkItem::segmentMidpoints() const
{
    QList<QPointF> mids;
    for (int i = 0; i + 1 < m_points.size(); ++i)
        mids << (m_points[i] + m_points[i + 1]) / 2;
    return mids;
}

LinkItem::Handle LinkItem::handleAt(const QPointF &scenePos, qreal zoom) const
{
    if (!isSelected())
        return {};
    const qreal tol = 6.0 / qMax(zoom, 0.05);
    auto near = [&](const QPointF &p) { return qAbs(p.x() - scenePos.x()) <= tol && qAbs(p.y() - scenePos.y()) <= tol; };
    if (near(m_points.first())) return {Handle::FromEnd, -1};
    if (near(m_points.last())) return {Handle::ToEnd, -1};
    if (m_data.route != "orthogonal")
        for (int i = 0; i < m_data.waypoints.size(); ++i)
            if (near(m_data.waypoints[i])) return {Handle::Waypoint, i};
    const QList<QPointF> mids = segmentMidpoints();
    // Orthogonal: only interior runs can slide (the first/last leave the ports).
    const int first = m_data.route == "orthogonal" ? 1 : 0;
    const int last = m_data.route == "orthogonal" ? int(mids.size()) - 2 : int(mids.size()) - 1;
    if (m_data.route != "curved")
        for (int i = first; i <= last; ++i)
            if (near(mids[i])) return {Handle::Segment, i};
    if (!m_data.label.isEmpty() && m_labelRect.adjusted(-2, -2, 2, 2).contains(scenePos))
        return {Handle::Label, -1};
    return {};
}

QList<QPointF> LinkItem::movedSegment(QList<QPointF> pts, int seg, const QPointF &p)
{
    if (seg < 0 || seg + 1 >= pts.size())
        return pts;
    QPointF &u = pts[seg], &v = pts[seg + 1];
    if (qAbs(u.y() - v.y()) < 0.01) {        // horizontal run: slides up/down
        u.setY(p.y());
        v.setY(p.y());
    } else {                                  // vertical run: slides left/right
        u.setX(p.x());
        v.setX(p.x());
    }
    return pts;
}

qreal LinkItem::nearestT(const QPointF &scenePos) const
{
    qreal best = 0.5, bestD = std::numeric_limits<qreal>::max();
    for (int i = 0; i <= 100; ++i) {
        const qreal t = i / 100.0;
        const qreal d = QLineF(path().pointAtPercent(t), scenePos).length();
        if (d < bestD) { bestD = d; best = t; }
    }
    return best;
}

QPainterPath LinkItem::shape() const
{
    QPainterPathStroker s;
    s.setWidth(qMax(10.0, m_data.style.width + 6));
    QPainterPath p = s.createStroke(path());
    if (!m_labelRect.isEmpty())
        p.addRect(m_labelRect);
    return p;
}

QRectF LinkItem::boundingRect() const
{
    return QGraphicsPathItem::boundingRect()
        .adjusted(-kJump - 12, -kJump - 12, kJump + 12, kJump + 12)
        .united(m_labelRect.adjusted(-2, -12, 2, 2))
        .united(m_fromIfRect)
        .united(m_toIfRect);
}

QPainterPath LinkItem::buildPath(const QList<QPointF> &pts, bool jumps) const
{
    QPainterPath path(pts.first());
    // Vertical runs of other links that our horizontal runs may cross.
    QList<QLineF> verticals;
    if (jumps && scene())
        for (QGraphicsItem *it : scene()->items()) {
            if (it == this || it->type() != Type || !it->isVisible())
                continue;
            auto *o = static_cast<const LinkItem *>(it);
            if (o->m_data.route == "curved")
                continue;
            for (int i = 0; i + 1 < o->m_points.size(); ++i)
                if (qAbs(o->m_points[i].x() - o->m_points[i + 1].x()) < 0.01)
                    verticals << QLineF(o->m_points[i], o->m_points[i + 1]);
        }
    for (int i = 1; i < pts.size(); ++i) {
        const QPointF p = pts[i - 1], q = pts[i];
        if (verticals.isEmpty() || qAbs(p.y() - q.y()) > 0.01) {
            path.lineTo(q);
            continue;
        }
        // Collect crossings along this horizontal run, in travel order.
        QList<qreal> xs;
        const qreal lo = qMin(p.x(), q.x()), hi = qMax(p.x(), q.x());
        for (const QLineF &v : verticals) {
            const qreal x = v.x1();
            const qreal top = qMin(v.y1(), v.y2()), bottom = qMax(v.y1(), v.y2());
            if (x > lo + kJump && x < hi - kJump && p.y() > top + 0.5 && p.y() < bottom - 0.5)
                xs << x;
        }
        const qreal dir = q.x() >= p.x() ? 1 : -1;
        std::sort(xs.begin(), xs.end(), [dir](qreal a, qreal b) { return a * dir < b * dir; });
        for (qreal x : xs) {
            path.lineTo(x - dir * kJump, p.y());
            // Half circle over the crossing line.
            const QRectF arc(x - kJump, p.y() - kJump, 2 * kJump, 2 * kJump);
            path.arcTo(arc, dir > 0 ? 180 : 0, dir > 0 ? -180 : 180);
        }
        path.lineTo(q);
    }
    return path;
}

void LinkItem::drawArrow(QPainter *p, const QString &kind, const QPointF &tip, const QPointF &from) const
{
    if (kind == "none" || kind.isEmpty())
        return;
    const QLineF l(tip, from);
    if (l.length() < 0.01)
        return;
    const qreal size = 6 + m_data.style.width * 2;
    const QPointF u = (from - tip) / l.length();
    const QPointF n(-u.y(), u.x());
    const QPointF base = tip + u * size;
    p->save();
    p->setPen(QPen(p->pen().color(), m_data.style.width, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    if (kind == "dot") {
        p->setBrush(p->pen().color());
        p->drawEllipse(tip, size / 2.5, size / 2.5);
    } else if (kind == "open") {
        p->setBrush(Qt::NoBrush);
        p->drawPolyline(QPolygonF{base + n * size / 2, tip, base - n * size / 2});
    } else {
        p->setBrush(p->pen().color());
        p->drawPolygon(QPolygonF{tip, base + n * size / 2.2, base - n * size / 2.2});
    }
    p->restore();
}

void LinkItem::paint(QPainter *p, const QStyleOptionGraphicsItem *, QWidget *)
{
    p->setRenderHint(QPainter::Antialiasing);
    auto *ds = qobject_cast<DiagramScene *>(scene());
    const DocSettings settings = ds ? ds->settings() : DocSettings();

    static const QHash<QString, Qt::PenStyle> dashes{
        {"solid", Qt::SolidLine}, {"dash", Qt::DashLine}, {"dot", Qt::DotLine}, {"dashdot", Qt::DashDotLine}};
    const QColor accent(0x25, 0x63, 0xeb);
    QColor color(m_data.style.color);
    if (!color.isValid())
        color = QColor(0x47, 0x55, 0x69);
    QPen pn(isSelected() ? accent : color, m_data.style.width, dashes.value(m_data.style.dash, Qt::SolidLine),
            Qt::RoundCap, Qt::RoundJoin);
    p->setPen(pn);
    p->setBrush(Qt::NoBrush);
    if (m_data.route == "curved")
        p->drawPath(path());
    else
        p->drawPath(buildPath(m_points, settings.lineJumps));

    // Arrow heads follow the first/last segment (or the curve's tangent).
    if (m_points.size() >= 2) {
        const QPointF startRef = m_data.route == "curved" ? path().pointAtPercent(0.03) : m_points[1];
        const QPointF endRef = m_data.route == "curved" ? path().pointAtPercent(0.97) : m_points[m_points.size() - 2];
        drawArrow(p, m_data.style.arrowStart, m_points.first(), startRef);
        drawArrow(p, m_data.style.arrowEnd, m_points.last(), endRef);
    }

    if (settings.interfaceLabels) {
        // Interface names next to each end (where the label layout put them).
        p->setFont(ifFont());
        for (bool fromEnd : {true, false}) {
            const QRectF r = fromEnd ? m_fromIfRect : m_toIfRect;
            if (r.isEmpty())
                continue;
            p->setPen(Qt::NoPen);
            p->setBrush(QColor(255, 255, 255, 220));
            p->drawRoundedRect(r, 2, 2);
            p->setPen(QColor(0x33, 0x41, 0x55));
            p->drawText(r, Qt::AlignCenter | Qt::TextDontClip, ifName(fromEnd));
        }
    }

    if (!m_labelRect.isEmpty()) {
        // The box is measured on the text, so long labels are never cut.
        p->setFont(labelFont());
        p->setPen(Qt::NoPen);
        p->setBrush(Qt::white);
        p->drawRoundedRect(m_labelRect, 3, 3);
        p->setPen(QColor(0x1f, 0x29, 0x37));
        p->drawText(m_labelRect, Qt::AlignCenter | Qt::TextDontClip, m_data.label);
    }
    p->setFont(QFont());

    if (!m_data.notes.isEmpty()) {
        // Same badge colours as on devices, as a small dot beside the label.
        const QPointF at = m_labelRect.isEmpty() ? path().pointAtPercent(qBound(0.0, m_data.labelT, 1.0))
                                                 : QPointF(m_labelRect.center().x(), m_labelRect.top() - 5);
        p->setPen(QPen(QColor(0xb4, 0x53, 0x09), 1));
        p->setBrush(QColor(0xfe, 0xf3, 0xc7));
        p->drawEllipse(at, 4.5, 4.5);
    }

    if (isSelected() && m_points.size() >= 2) {
        const qreal z = qMax(p->worldTransform().m11(), 0.05);
        const qreal hs = 3.5 / z;
        p->setPen(QPen(accent, 1.0 / z));
        p->setBrush(Qt::white);
        for (const QPointF &e : {m_points.first(), m_points.last()})
            p->drawRect(QRectF(e - QPointF(hs, hs), QSizeF(2 * hs, 2 * hs)));
        if (m_data.route != "orthogonal") {
            p->setBrush(QColor(0xdb, 0xea, 0xfe));
            for (const QPointF &w : m_data.waypoints)
                p->drawEllipse(w, hs * 1.2, hs * 1.2);
        }
        if (m_data.route != "curved") {
            const QList<QPointF> mids = segmentMidpoints();
            const int first = m_data.route == "orthogonal" ? 1 : 0;
            const int last = m_data.route == "orthogonal" ? int(mids.size()) - 2 : int(mids.size()) - 1;
            p->setBrush(accent);
            for (int i = first; i <= last; ++i)
                p->drawEllipse(mids[i], hs * 0.8, hs * 0.8);
        }
    }
}

QVariant LinkItem::itemChange(GraphicsItemChange change, const QVariant &value)
{
    if (change == ItemSceneHasChanged && scene())
        updatePath();  // routing needs the other shapes
    return QGraphicsPathItem::itemChange(change, value);
}

} // namespace netd
