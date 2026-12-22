// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/DrawShapes.h"

#include <QCoreApplication>
#include <QRectF>
#include <QtMath>

#include <algorithm>
#include <cmath>

namespace netd {

const QList<DrawShapeInfo> &drawShapes()
{
    static const QList<DrawShapeInfo> list{
        {QStringLiteral("rect"), QT_TRANSLATE_NOOP("DrawShapes", "Rectangle")},
        {QStringLiteral("roundrect"), QT_TRANSLATE_NOOP("DrawShapes", "Rounded rectangle")},
        {QStringLiteral("ellipse"), QT_TRANSLATE_NOOP("DrawShapes", "Ellipse")},
        {QStringLiteral("triangle"), QT_TRANSLATE_NOOP("DrawShapes", "Triangle")},
        {QStringLiteral("righttriangle"), QT_TRANSLATE_NOOP("DrawShapes", "Right triangle")},
        {QStringLiteral("diamond"), QT_TRANSLATE_NOOP("DrawShapes", "Diamond")},
        {QStringLiteral("parallelogram"), QT_TRANSLATE_NOOP("DrawShapes", "Parallelogram")},
        {QStringLiteral("trapezoid"), QT_TRANSLATE_NOOP("DrawShapes", "Trapezoid")},
        {QStringLiteral("pentagon"), QT_TRANSLATE_NOOP("DrawShapes", "Pentagon")},
        {QStringLiteral("hexagon"), QT_TRANSLATE_NOOP("DrawShapes", "Hexagon")},
        {QStringLiteral("octagon"), QT_TRANSLATE_NOOP("DrawShapes", "Octagon")},
        {QStringLiteral("star"), QT_TRANSLATE_NOOP("DrawShapes", "Star")},
        {QStringLiteral("arrow"), QT_TRANSLATE_NOOP("DrawShapes", "Arrow")},
        {QStringLiteral("doublearrow"), QT_TRANSLATE_NOOP("DrawShapes", "Double arrow")},
        {QStringLiteral("chevron"), QT_TRANSLATE_NOOP("DrawShapes", "Chevron")},
        {QStringLiteral("cross"), QT_TRANSLATE_NOOP("DrawShapes", "Cross")},
        {QStringLiteral("cylinder"), QT_TRANSLATE_NOOP("DrawShapes", "Cylinder")},
        {QStringLiteral("document"), QT_TRANSLATE_NOOP("DrawShapes", "Document")},
        {QStringLiteral("cloud"), QT_TRANSLATE_NOOP("DrawShapes", "Cloud")},
    };
    return list;
}

bool isDrawShape(const QString &id)
{
    return std::any_of(drawShapes().begin(), drawShapes().end(), [&](const DrawShapeInfo &s) { return s.id == id; });
}

QString drawShapeName(const QString &id)
{
    for (const DrawShapeInfo &s : drawShapes())
        if (s.id == id)
            return QCoreApplication::translate("DrawShapes", s.name);
    return id;
}

namespace {

// Regular polygon with `n` corners inscribed in the box, first corner at the top.
QList<QPointF> regular(int n, qreal w, qreal h, qreal startDeg = -90)
{
    QList<QPointF> pts;
    for (int i = 0; i < n; ++i) {
        const qreal a = qDegreesToRadians(startDeg + 360.0 * i / n);
        pts << QPointF(w / 2 + w / 2 * std::cos(a), h / 2 + h / 2 * std::sin(a));
    }
    return pts;
}

// Elliptic arc around (cx, cy) from angle a0 to a1 (degrees, y down), `steps` segments.
void arc(QList<QPointF> &pts, qreal cx, qreal cy, qreal rx, qreal ry, qreal a0, qreal a1, int steps)
{
    for (int i = 0; i <= steps; ++i) {
        const qreal a = qDegreesToRadians(a0 + (a1 - a0) * i / steps);
        pts << QPointF(cx + rx * std::cos(a), cy + ry * std::sin(a));
    }
}

QList<ShapeOutline> baseOutline(const QString &s, qreal w, qreal h)
{
    QList<QPointF> p;
    if (s == "roundrect") {
        const qreal r = std::min(w, h) * 0.18;
        arc(p, w - r, r, r, r, -90, 0, 8);
        arc(p, w - r, h - r, r, r, 0, 90, 8);
        arc(p, r, h - r, r, r, 90, 180, 8);
        arc(p, r, r, r, r, 180, 270, 8);
    } else if (s == "ellipse") {
        arc(p, w / 2, h / 2, w / 2, h / 2, 0, 360, 96);
        p.removeLast();
    } else if (s == "triangle") {
        p = {{w / 2, 0}, {w, h}, {0, h}};
    } else if (s == "righttriangle") {
        p = {{0, 0}, {w, h}, {0, h}};
    } else if (s == "diamond") {
        p = {{w / 2, 0}, {w, h / 2}, {w / 2, h}, {0, h / 2}};
    } else if (s == "parallelogram") {
        const qreal d = std::min(w * 0.25, h);
        p = {{d, 0}, {w, 0}, {w - d, h}, {0, h}};
    } else if (s == "trapezoid") {
        const qreal d = std::min(w * 0.2, h);
        p = {{d, 0}, {w - d, 0}, {w, h}, {0, h}};
    } else if (s == "pentagon") {
        p = regular(5, w, h);
    } else if (s == "hexagon") {
        const qreal d = std::min(w * 0.25, h * 0.5);
        p = {{d, 0}, {w - d, 0}, {w, h / 2}, {w - d, h}, {d, h}, {0, h / 2}};
    } else if (s == "octagon") {
        const qreal d = std::min(w, h) * 0.29;
        p = {{d, 0}, {w - d, 0}, {w, d}, {w, h - d}, {w - d, h}, {d, h}, {0, h - d}, {0, d}};
    } else if (s == "star") {
        for (int i = 0; i < 10; ++i) {
            const qreal a = qDegreesToRadians(-90 + 36.0 * i);
            const qreal k = i % 2 ? 0.4 : 1.0;
            p << QPointF(w / 2 + w / 2 * k * std::cos(a), h / 2 + h / 2 * k * std::sin(a));
        }
    } else if (s == "arrow") {
        const qreal hd = std::min(w * 0.45, h * 0.6);
        p = {{0, h * 0.28}, {w - hd, h * 0.28}, {w - hd, 0}, {w, h / 2},
             {w - hd, h}, {w - hd, h * 0.72}, {0, h * 0.72}};
    } else if (s == "doublearrow") {
        const qreal hd = std::min(w * 0.3, h * 0.6);
        p = {{0, h / 2}, {hd, 0}, {hd, h * 0.28}, {w - hd, h * 0.28}, {w - hd, 0}, {w, h / 2},
             {w - hd, h}, {w - hd, h * 0.72}, {hd, h * 0.72}, {hd, h}};
    } else if (s == "chevron") {
        const qreal d = std::min(w * 0.4, h * 0.5);
        p = {{0, 0}, {w - d, 0}, {w, h / 2}, {w - d, h}, {0, h}, {d, h / 2}};
    } else if (s == "cross") {
        const qreal a = w / 3, b = h / 3;
        p = {{a, 0}, {2 * a, 0}, {2 * a, b}, {w, b}, {w, 2 * b}, {2 * a, 2 * b},
             {2 * a, h}, {a, h}, {a, 2 * b}, {0, 2 * b}, {0, b}, {a, b}};
    } else if (s == "cylinder") {
        const qreal ry = std::min(h * 0.15, w * 0.5);
        // Body: back half of the top rim, right side, front of the bottom, left side.
        arc(p, w / 2, ry, w / 2, ry, 180, 360, 32);
        arc(p, w / 2, h - ry, w / 2, ry, 0, 180, 32);
        QList<QPointF> rim;
        arc(rim, w / 2, ry, w / 2, ry, 180, 0, 32);   // front half of the top rim
        return {{p, true, true}, {rim, false, false}};
    } else if (s == "document") {
        const qreal amp = std::min(h * 0.08, 12.0);
        p = {{0, 0}, {w, 0}, {w, h - amp}};
        const int steps = 32;
        for (int i = 1; i <= steps; ++i) {
            const qreal t = qreal(i) / steps;
            p << QPointF(w * (1 - t), h - amp - amp * std::sin(2 * M_PI * t));
        }
    } else if (s == "cloud") {
        // A scalloped ellipse: bumps all around.
        const int bumps = 9, per = 12;
        for (int i = 0; i < bumps * per; ++i) {
            const qreal t = 2 * M_PI * i / (bumps * per);
            const qreal k = 0.86 + 0.14 * std::abs(std::sin(bumps * t / 2));
            p << QPointF(w / 2 + w / 2 * k * std::cos(t), h / 2 + h / 2 * k * std::sin(t));
        }
    } else {   // rect and anything unknown
        p = {{0, 0}, {w, 0}, {w, h}, {0, h}};
    }
    return {{p, true, true}};
}

} // namespace

QList<ShapeOutline> drawShapeOutline(const QString &shape, const QSizeF &size, int rotation, bool flipH, bool flipV)
{
    const int rot = ((rotation / 90) % 4 + 4) % 4;
    const qreal W = std::max<qreal>(size.width(), 0), H = std::max<qreal>(size.height(), 0);
    // Drawn upright in the box it had before turning.
    const qreal w0 = rot % 2 ? H : W, h0 = rot % 2 ? W : H;
    QList<ShapeOutline> out = baseOutline(shape, w0, h0);
    for (ShapeOutline &o : out)
        for (QPointF &p : o.points) {
            qreal x = flipH ? w0 - p.x() : p.x();
            qreal y = flipV ? h0 - p.y() : p.y();
            // Clockwise quarter turns (y points down).
            for (int i = 0; i < rot; ++i) {
                const qreal nx = (i % 2 ? w0 : h0) - y;   // height of the box before this turn
                y = x;
                x = nx;
            }
            p = {x, y};
        }
    return out;
}

QList<ShapeOutline> annotationOutline(const Annotation &a)
{
    if (a.kind == QLatin1String("shape"))
        return drawShapeOutline(a.shape, a.rect.size(), a.rotation, a.flipH, a.flipV);
    if (a.kind == QLatin1String("path") && a.points.size() >= 2)
        return {{a.points, a.closed, a.closed}};
    return {};
}

void normalizePath(Annotation &a)
{
    if (a.points.isEmpty())
        return;
    qreal x0 = a.points.first().x(), y0 = a.points.first().y(), x1 = x0, y1 = y0;
    for (const QPointF &p : a.points) {
        x0 = std::min(x0, p.x()); y0 = std::min(y0, p.y());
        x1 = std::max(x1, p.x()); y1 = std::max(y1, p.y());
    }
    for (QPointF &p : a.points)
        p -= QPointF(x0, y0);
    a.rect = QRectF(a.rect.topLeft() + QPointF(x0, y0), QSizeF(x1 - x0, y1 - y0));
}

void resizePath(Annotation &a, const QRectF &newRect)
{
    const QSizeF old = a.rect.size();
    const qreal sx = old.width() > 0.01 ? newRect.width() / old.width() : 1;
    const qreal sy = old.height() > 0.01 ? newRect.height() / old.height() : 1;
    for (QPointF &p : a.points)
        p = {p.x() * sx, p.y() * sy};
    a.rect = newRect;
    normalizePath(a);
}

void rotateDrawing(Annotation &a, int degrees)
{
    const int q = ((degrees / 90) % 4 + 4) % 4;
    if (q == 0)
        return;
    const QPointF c = a.rect.center();
    if (a.kind == QLatin1String("path")) {
        for (QPointF &p : a.points) {
            QPointF r = p + a.rect.topLeft() - c;   // relative to the centre
            for (int i = 0; i < q; ++i)
                r = {-r.y(), r.x()};
            p = r + c - a.rect.topLeft();
        }
        normalizePath(a);
        return;
    }
    a.rotation = (a.rotation + 90 * q) % 360;
    if (q % 2) {
        const QSizeF s = a.rect.size().transposed();
        a.rect = QRectF(c - QPointF(s.width() / 2, s.height() / 2), s);
    }
}

void flipDrawing(Annotation &a, Qt::Orientation axis)
{
    if (a.kind == QLatin1String("path")) {
        const QSizeF s = a.rect.size();
        for (QPointF &p : a.points)
            p = axis == Qt::Horizontal ? QPointF(s.width() - p.x(), p.y()) : QPointF(p.x(), s.height() - p.y());
        return;
    }
    // Mirroring a turned shape on the page = mirroring it upright and turning back.
    if (axis == Qt::Horizontal)
        a.flipH = !a.flipH;
    else
        a.flipV = !a.flipV;
    a.rotation = (360 - a.rotation) % 360;
}

// Ramer–Douglas–Peucker. The pieces still to do are on a list, not on the stack:
// a long stroke can be split a point at a time.
static void rdp(const QList<QPointF> &pts, qreal tol, QList<bool> &keep)
{
    QList<std::pair<int, int>> todo{{0, int(pts.size()) - 1}};
    while (!todo.isEmpty()) {
        const auto [first, last] = todo.takeLast();
        if (last <= first + 1)
            continue;
        const QPointF a = pts[first], b = pts[last];
        const QPointF d = b - a;
        const qreal len = std::hypot(d.x(), d.y());
        qreal worst = -1;
        int index = -1;
        for (int i = first + 1; i < last; ++i) {
            const QPointF v = pts[i] - a;
            const qreal dist = len < 1e-9 ? std::hypot(v.x(), v.y()) : std::abs(d.x() * v.y() - d.y() * v.x()) / len;
            if (dist > worst) {
                worst = dist;
                index = i;
            }
        }
        if (worst > tol) {
            keep[index] = true;
            todo << std::pair{first, index} << std::pair{index, last};
        }
    }
}

QList<QPointF> simplifyPolyline(const QList<QPointF> &pts, qreal tolerance)
{
    if (pts.size() < 3)
        return pts;
    QList<bool> keep(pts.size(), false);
    keep.first() = keep.last() = true;
    rdp(pts, tolerance, keep);
    QList<QPointF> out;
    for (int i = 0; i < pts.size(); ++i)
        if (keep[i])
            out << pts[i];
    return out;
}

} // namespace netd
