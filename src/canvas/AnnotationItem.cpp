// SPDX-License-Identifier: GPL-3.0-or-later
#include "canvas/AnnotationItem.h"
#include "canvas/DiagramScene.h"
#include "canvas/LinkItem.h"
#include "canvas/NodeItem.h"
#include "core/DrawShapes.h"

#include <QFontDatabase>
#include <QFontMetricsF>
#include <QPainter>
#include <QPainterPathStroker>
#include <QTextOption>
#include <QtMath>
#include <cmath>

namespace netd {

static const QHash<QString, Qt::PenStyle> &dashStyles()
{
    static const QHash<QString, Qt::PenStyle> d{
        {"solid", Qt::SolidLine}, {"dash", Qt::DashLine}, {"dot", Qt::DotLine}, {"dashdot", Qt::DashDotLine}};
    return d;
}

static QColor withOpacity(const QString &color, qreal opacity)
{
    QColor c(color);
    c.setAlphaF(qBound(0.0, c.alphaF() * opacity, 1.0));
    return c;
}

// Arrow, open arrow or dot at `tip`, pointing away from `from`.
static void drawLineEnd(QPainter *p, const QString &kind, const QPointF &tip, const QPointF &from, qreal width)
{
    if (kind.isEmpty() || kind == "none")
        return;
    const QLineF l(tip, from);
    if (l.length() < 0.01)
        return;
    const qreal size = 6 + width * 2;
    const QPointF u = (from - tip) / l.length();
    const QPointF n(-u.y(), u.x());
    const QPointF base = tip + u * size;
    p->save();
    const QColor c = p->pen().color();
    p->setPen(QPen(c, width, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    if (kind == "dot") {
        p->setBrush(c);
        p->drawEllipse(tip, size / 2.5, size / 2.5);
    } else if (kind == "open") {
        p->setBrush(Qt::NoBrush);
        p->drawPolyline(QPolygonF{base + n * size / 2, tip, base - n * size / 2});
    } else {
        p->setBrush(c);
        p->drawPolygon(QPolygonF{tip, base + n * size / 2.2, base - n * size / 2.2});
    }
    p->restore();
}

// Smooth curve through the points (Catmull-Rom as cubic Béziers).
static void addSmooth(QPainterPath &path, const QList<QPointF> &pts, bool closed)
{
    const int n = int(pts.size());
    auto at = [&](int i) {
        if (closed) return pts[(i % n + n) % n];
        return pts[qBound(0, i, n - 1)];
    };
    path.moveTo(pts.first());
    const int segments = closed ? n : n - 1;
    for (int i = 0; i < segments; ++i) {
        const QPointF p0 = at(i - 1), p1 = at(i), p2 = at(i + 1), p3 = at(i + 2);
        path.cubicTo(p1 + (p2 - p0) / 6.0, p2 - (p3 - p1) / 6.0, p2);
    }
    if (closed)
        path.closeSubpath();
}

void AnnotationItem::drawingPaths(const Annotation &a, QPainterPath *fill, QPainterPath *stroke)
{
    QPainterPath f, s;
    const QRectF box(QPointF(0, 0), a.rect.size());
    if (a.kind == "shape" && a.shape == "ellipse") {
        f.addEllipse(box);
        s = f;
    } else if (a.kind == "shape" && a.shape == "roundrect") {
        const qreal r = qMin(box.width(), box.height()) * 0.18;
        f.addRoundedRect(box, r, r);
        s = f;
    } else if (a.kind == "path" && a.smooth && a.points.size() >= 3) {
        addSmooth(s, a.points, a.closed);
        if (a.closed)
            f = s;
    } else {
        for (const ShapeOutline &o : annotationOutline(a)) {
            if (o.points.size() < 2)
                continue;
            QPainterPath piece;
            piece.addPolygon(QPolygonF(o.points));
            if (o.closed)
                piece.closeSubpath();
            s.addPath(piece);
            if (o.filled && o.closed)
                f.addPath(piece);
        }
    }
    if (fill) *fill = f;
    if (stroke) *stroke = s;
}

void AnnotationItem::paintDrawing(QPainter *p, const Annotation &a, const QRectF &box)
{
    const ShapeStyle &st = a.style;
    QPainterPath fill, stroke;
    drawingPaths(a, &fill, &stroke);
    if (!st.fill.isEmpty() && !fill.isEmpty())
        p->fillPath(fill, withOpacity(st.fill, st.fillOpacity));
    if (!st.line.isEmpty() && st.lineWidth > 0) {
        const bool path = a.kind == "path";
        QPen pen(withOpacity(st.line, st.lineOpacity), st.lineWidth, dashStyles().value(st.dash, Qt::SolidLine),
                 path ? Qt::RoundCap : Qt::SquareCap, path ? Qt::RoundJoin : Qt::MiterJoin);
        p->setPen(pen);
        p->setBrush(Qt::NoBrush);
        p->drawPath(stroke);
        if (path && !a.closed && a.points.size() >= 2) {
            const QList<QPointF> &pts = a.points;
            const QPointF startRef = a.smooth ? stroke.pointAtPercent(0.03) : pts[1];
            const QPointF endRef = a.smooth ? stroke.pointAtPercent(0.97) : pts[pts.size() - 2];
            drawLineEnd(p, st.arrowStart, pts.first(), startRef, st.lineWidth);
            drawLineEnd(p, st.arrowEnd, pts.last(), endRef, st.lineWidth);
        }
    }
    if (a.kind == "shape" && !a.text.isEmpty()) {
        p->setPen(QColor(st.textColor));
        p->setFont(fontFor(st));
        QTextOption opt;
        opt.setWrapMode(QTextOption::WordWrap);
        opt.setAlignment((st.align == "center" ? Qt::AlignHCenter : st.align == "right" ? Qt::AlignRight : Qt::AlignLeft)
                         | Qt::AlignVCenter);
        p->drawText(box.adjusted(6, 4, -6, -4), a.text, opt);
    }
}

bool AnnotationItem::hasVertexHandles() const
{
    return isPath() && !m_data.smooth && m_data.points.size() <= 64;
}

AnnotationItem::AnnotationItem(const Annotation &a) : m_data(a)
{
    setFlags(ItemIsSelectable | ItemIsMovable | ItemSendsGeometryChanges);
    setPos(a.rect.topLeft());
    setZValue(a.z != 0 ? a.z : a.kind == "container" ? -1000 : 100000);
    setFlag(ItemIsMovable, !a.locked);
}

Annotation AnnotationItem::data() const
{
    Annotation a = m_data;
    a.rect.moveTopLeft(pos());
    a.z = zValue();
    return a;
}

void AnnotationItem::setData(const Annotation &a)
{
    prepareGeometryChange();
    m_data = a;
    setPos(a.rect.topLeft());
    if (a.z != 0)
        setZValue(a.z);
    setFlag(ItemIsMovable, !a.locked);
    targetChanged();
    update();
}

QFont AnnotationItem::fontFor(const ShapeStyle &s, bool monospace)
{
    QFont f = monospace ? QFontDatabase::systemFont(QFontDatabase::FixedFont) : QFont();
    f.setPointSizeF(qMax(4.0, s.fontSize));
    f.setBold(s.bold);
    f.setItalic(s.italic);
    return f;
}

QSizeF AnnotationItem::textBoxSize(const Annotation &a, qreal width)
{
    // paint() leaves 6 px at the sides and 4 above and below. The spare pixels
    // keep a line whole when the screen or a printer measures it a bit wider.
    constexpr qreal marginX = 12, marginY = 8, spare = 4;
    constexpr qreal widest = 1200, unlimited = 100000;   // a whole paragraph on one line would be useless
    const qreal inner = width > 0 ? qMax(1.0, width - marginX) : widest;
    const QRectF r = QFontMetricsF(fontFor(a.style)).boundingRect(QRectF(0, 0, inner, unlimited),
                                                                Qt::AlignLeft | Qt::TextWordWrap, a.text);
    return {width > 0 ? width : std::ceil(qMax<qreal>(r.width(), 20) + marginX + spare),
            std::ceil(qMax(r.height(), QFontMetricsF(fontFor(a.style)).height()) + marginY)};
}

bool AnnotationItem::showsNote() const { return isCallout() && m_data.noteIndex >= 0; }

QString AnnotationItem::displayText() const
{
    if (m_data.kind == "pageref") {
        QString name;
        if (auto *ds = qobject_cast<DiagramScene *>(scene()); ds && ds->pageNameResolver)
            name = ds->pageNameResolver(m_data.target);
        if (name.isEmpty())
            name = QObject::tr("(missing page)");
        return m_data.text.isEmpty() ? name : m_data.text + "\n" + name;
    }
    if (showsNote()) {
        if (auto *ds = qobject_cast<DiagramScene *>(scene())) {
            QList<Note> notes;
            if (NodeItem *n = ds->nodeById(m_data.target))
                notes = n->notes();
            else if (LinkItem *l = ds->linkById(m_data.target))
                notes = l->notes();
            if (m_data.noteIndex < notes.size())
                return notes[m_data.noteIndex].title + "\n" + notes[m_data.noteIndex].body;
        }
        return QObject::tr("(note not found)");
    }
    return m_data.text;
}

qreal AnnotationItem::titleHeight() const
{
    return QFontMetricsF(fontFor(m_data.style)).height() + 8;
}

QPointF AnnotationItem::leaderEnd() const
{
    if (!isCallout() || m_data.target.isEmpty())
        return {qQNaN(), qQNaN()};
    auto *ds = qobject_cast<DiagramScene *>(scene());
    if (!ds)
        return {qQNaN(), qQNaN()};
    QRectF r;
    if (NodeItem *n = ds->nodeById(m_data.target); n && n->scene())
        r = n->bodySceneRect();
    else if (LinkItem *l = ds->linkById(m_data.target); l && l->scene())
        r = QRectF(l->path().pointAtPercent(0.5), QSizeF(0, 0));
    if (r.isNull() && r.topLeft().isNull())
        return {qQNaN(), qQNaN()};
    // Point on the target's box nearest to our centre.
    const QPointF c = boxSceneRect().center();
    const QPointF p(qBound(r.left(), c.x(), r.right()), qBound(r.top(), c.y(), r.bottom()));
    return mapFromScene(p);
}

void AnnotationItem::targetChanged()
{
    if (!isCallout())
        return;
    prepareGeometryChange();
    m_leader = leaderEnd();
    update();
}

QList<QPointF> AnnotationItem::handlePoints() const
{
    if (hasVertexHandles())
        return m_data.points;
    const QRectF r = box();
    const qreal cx = r.center().x(), cy = r.center().y();
    return {r.topLeft(), {cx, r.top()}, r.topRight(), {r.right(), cy},
            r.bottomRight(), {cx, r.bottom()}, r.bottomLeft(), {r.left(), cy}};
}

void AnnotationItem::setShowHandles(bool show)
{
    if (show == m_showHandles)
        return;
    prepareGeometryChange();
    m_showHandles = show;
    update();
}

int AnnotationItem::handleAt(const QPointF &scenePos, qreal zoom) const
{
    if (!m_showHandles || m_data.locked)
        return -1;
    const QPointF p = mapFromScene(scenePos);
    const qreal tol = 6.0 / qMax(zoom, 0.05);
    const QList<QPointF> hs = handlePoints();
    for (int i = int(hs.size()) - 1; i >= 0; --i)   // the last point of a line wins over the first
        if (qAbs(hs[i].x() - p.x()) <= tol && qAbs(hs[i].y() - p.y()) <= tol)
            return hasVertexHandles() ? kVertex + i : i;
    return -1;
}

QRectF AnnotationItem::boundingRect() const
{
    qreal m = 8;
    if (isDrawing())
        m += m_data.style.lineWidth + (isPath() ? 6 + m_data.style.lineWidth * 2 : 0);
    QRectF r = box().adjusted(-m, -m, m, m);
    if (!qIsNaN(m_leader.x()))
        r = r.united(QRectF(m_leader - QPointF(4, 4), QSizeF(8, 8)));
    return r;
}

QPainterPath AnnotationItem::shape() const
{
    QPainterPath p;
    if (isContainer()) {
        // Only the frame and title grab the mouse, so shapes inside stay clickable.
        QPainterPath outer, inner;
        outer.addRect(box().adjusted(-4, -4, 4, 4));
        inner.addRect(box().adjusted(6, titleHeight(), -6, -6));
        return outer.subtracted(inner);
    }
    if (isDrawing()) {
        QPainterPath fill, stroke;
        drawingPaths(m_data, &fill, &stroke);
        QPainterPathStroker ps;
        ps.setWidth(qMax(8.0, m_data.style.lineWidth + 6));
        ps.setCapStyle(Qt::RoundCap);
        QPainterPath hit = ps.createStroke(stroke);
        // Inside counts when filled (as in vector editors), or when the shape holds text.
        if (!m_data.style.fill.isEmpty() && !fill.isEmpty())
            hit = hit.united(fill);
        if (!isPath() && !m_data.text.isEmpty()) {
            QPainterPath b;
            b.addRect(box());
            hit = hit.united(b);
        }
        return hit;
    }
    p.addRect(box());
    return p;
}

void AnnotationItem::paint(QPainter *p, const QStyleOptionGraphicsItem *, QWidget *)
{
    p->setRenderHint(QPainter::Antialiasing);
    const ShapeStyle &st = m_data.style;
    const QRectF r = box();
    const QColor accent(0x25, 0x63, 0xeb);

    QPen outline = Qt::NoPen;
    if (!st.line.isEmpty())
        outline = QPen(withOpacity(st.line, st.lineOpacity), st.lineWidth, dashStyles().value(st.dash, Qt::SolidLine));
    const QBrush fill = st.fill.isEmpty() ? QBrush(Qt::NoBrush) : QBrush(withOpacity(st.fill, st.fillOpacity));

    if (isCallout() && !qIsNaN(m_leader.x())) {
        const QPointF c = r.center();
        const QPointF from(qBound(r.left(), m_leader.x(), r.right()), qBound(r.top(), m_leader.y(), r.bottom()));
        p->setPen(QPen(QColor(st.line.isEmpty() ? QStringLiteral("#d97706") : st.line), 1.2, Qt::DashLine));
        p->drawLine(r.contains(m_leader) ? c : from, m_leader);
        p->setBrush(p->pen().color());
        p->drawEllipse(m_leader, 2.5, 2.5);
    }

    p->setPen(outline);
    p->setBrush(fill);
    if (isDrawing()) {
        paintDrawing(p, m_data, r);
    } else if (isContainer()) {
        p->drawRoundedRect(r, 6, 6);
        // Title band.
        const QRectF band(r.left(), r.top(), r.width(), titleHeight());
        QColor bandColor = st.line.isEmpty() ? QColor(0x94, 0xa3, 0xb8) : QColor(st.line);
        bandColor.setAlpha(40);
        p->setPen(Qt::NoPen);
        p->setBrush(bandColor);
        QPainterPath bandPath;
        bandPath.addRoundedRect(band, 6, 6);
        p->drawPath(bandPath.intersected([&] { QPainterPath clip; clip.addRect(band); return clip; }()));
        p->setPen(QColor(st.textColor));
        p->setFont(fontFor(st));
        Qt::Alignment al = st.align == "center" ? Qt::AlignHCenter : st.align == "right" ? Qt::AlignRight : Qt::AlignLeft;
        p->drawText(band.adjusted(8, 0, -8, 0), al | Qt::AlignVCenter, m_data.text);
    } else if (m_data.kind == "pageref") {
        // An arrow-shaped tag pointing to the other page.
        const qreal tip = qMin(r.height() / 2, 18.0);
        QPolygonF tag{r.topLeft(), {r.right() - tip, r.top()}, {r.right(), r.center().y()},
                      {r.right() - tip, r.bottom()}, r.bottomLeft()};
        p->drawPolygon(tag);
        p->setPen(QColor(st.textColor));
        p->setFont(fontFor(st));
        p->drawText(r.adjusted(6, 2, -tip, -2), Qt::AlignCenter | Qt::TextWordWrap, displayText());
    } else {
        if (outline != Qt::NoPen || fill.style() != Qt::NoBrush)
            p->drawRoundedRect(r, isCallout() ? 4 : 2, isCallout() ? 4 : 2);
        p->setPen(QColor(st.textColor));
        p->setFont(fontFor(st, showsNote()));
        QTextOption opt;
        opt.setWrapMode(showsNote() ? QTextOption::NoWrap : QTextOption::WordWrap);
        opt.setAlignment(st.align == "center" ? Qt::AlignHCenter : st.align == "right" ? Qt::AlignRight : Qt::AlignLeft);
        p->save();
        p->setClipRect(r.adjusted(4, 4, -4, -4));
        const QString text = displayText();
        if (text.isEmpty() && isSelected()) {
            p->setPen(QColor(0x94, 0xa3, 0xb8));
            p->drawText(r.adjusted(6, 4, -6, -4), QObject::tr("Double-click to edit"), opt);
        } else {
            p->drawText(r.adjusted(6, 4, -6, -4), text, opt);
        }
        p->restore();
    }

    if (isSelected() && !(hasVertexHandles() && m_showHandles && !m_data.locked)) {   // a line shows its corners instead
        p->setPen(QPen(m_data.locked ? QColor(0x94, 0xa3, 0xb8) : accent, 1.2, Qt::DashLine));
        p->setBrush(Qt::NoBrush);
        p->drawRect(r.adjusted(-3, -3, 3, 3));
    }
    if (m_showHandles && !m_data.locked) {
        const qreal z = qMax(p->worldTransform().m11(), 0.05);
        const qreal hs = 3.5 / z;
        p->setPen(QPen(accent, 1.0 / z));
        p->setBrush(Qt::white);
        for (const QPointF &h : handlePoints())
            p->drawRect(QRectF(h - QPointF(hs, hs), QSizeF(2 * hs, 2 * hs)));
    }
}

QVariant AnnotationItem::itemChange(GraphicsItemChange change, const QVariant &value)
{
    if (change == ItemPositionChange) {
        if (auto *ds = qobject_cast<DiagramScene *>(scene()))
            return ds->constrainDrag(this, value.toPointF());
    }
    if (change == ItemPositionHasChanged || change == ItemSceneHasChanged)
        targetChanged();
    return QGraphicsItem::itemChange(change, value);
}

} // namespace netd
