// SPDX-License-Identifier: GPL-3.0-or-later
#include "app/ArrangeIcons.h"
#include "canvas/AnnotationItem.h"
#include "core/DrawShapes.h"

#include <QPainter>
#include <QPainterPath>
#include <QPixmap>

namespace netd {

static const QColor kInk(0x33, 0x41, 0x55);
static const QColor kAccent(0x25, 0x63, 0xeb);
static const QColor kFill(0xdb, 0xea, 0xfe);

static void box(QPainter &p, const QRectF &r)
{
    p.setPen(QPen(kAccent, 1.2));
    p.setBrush(kFill);
    p.drawRect(r);
}

static void guide(QPainter &p, const QLineF &l)
{
    p.setPen(QPen(kInk, 1.6, Qt::SolidLine, Qt::RoundCap));
    p.drawLine(l);
}

QIcon arrangeIcon(ArrangeIcon kind)
{
    QPixmap pm(48, 48);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    p.scale(2, 2);  // draw on a 24x24 grid, crisp on high-DPI screens

    switch (kind) {
    case ArrangeIcon::AlignLeft:
        box(p, {5, 5, 14, 5}); box(p, {5, 14, 9, 5}); guide(p, {{3.5, 2}, {3.5, 22}}); break;
    case ArrangeIcon::AlignHCenter:
        box(p, {5, 5, 14, 5}); box(p, {7.5, 14, 9, 5}); guide(p, {{12, 2}, {12, 22}}); break;
    case ArrangeIcon::AlignRight:
        box(p, {5, 5, 14, 5}); box(p, {10, 14, 9, 5}); guide(p, {{20.5, 2}, {20.5, 22}}); break;
    case ArrangeIcon::AlignTop:
        box(p, {5, 5, 5, 14}); box(p, {14, 5, 5, 9}); guide(p, {{2, 3.5}, {22, 3.5}}); break;
    case ArrangeIcon::AlignVCenter:
        box(p, {5, 5, 5, 14}); box(p, {14, 7.5, 5, 9}); guide(p, {{2, 12}, {22, 12}}); break;
    case ArrangeIcon::AlignBottom:
        box(p, {5, 5, 5, 14}); box(p, {14, 10, 5, 9}); guide(p, {{2, 20.5}, {22, 20.5}}); break;
    case ArrangeIcon::DistributeH:
        guide(p, {{2, 4}, {2, 20}}); guide(p, {{22, 4}, {22, 20}});
        box(p, {4.5, 8, 4, 8}); box(p, {10, 8, 4, 8}); box(p, {15.5, 8, 4, 8}); break;
    case ArrangeIcon::DistributeV:
        guide(p, {{4, 2}, {20, 2}}); guide(p, {{4, 22}, {20, 22}});
        box(p, {8, 4.5, 8, 4}); box(p, {8, 10, 8, 4}); box(p, {8, 15.5, 8, 4}); break;
    case ArrangeIcon::ToFront:
        p.setPen(QPen(kInk, 1.2)); p.setBrush(Qt::white); p.drawRect(QRectF(3, 3, 11, 11));
        box(p, {9, 9, 12, 12}); break;
    case ArrangeIcon::ToBack:
        box(p, {9, 9, 12, 12});
        p.setPen(QPen(kInk, 1.2)); p.setBrush(Qt::white); p.drawRect(QRectF(3, 3, 11, 11)); break;
    case ArrangeIcon::Group:
    case ArrangeIcon::Ungroup:
        box(p, {5, 5, 7, 7}); box(p, {12.5, 12.5, 7, 7});
        p.setPen(QPen(kind == ArrangeIcon::Group ? QColor(0x7c, 0x3a, 0xed) : kInk, 1.2,
                      kind == ArrangeIcon::Group ? Qt::DashLine : Qt::DotLine));
        p.setBrush(Qt::NoBrush);
        p.drawRoundedRect(QRectF(2, 2, 20, 20), 3, 3);
        break;
    case ArrangeIcon::Notes: {
        QPainterPath page;
        page.moveTo(5, 3); page.lineTo(15, 3); page.lineTo(19, 7); page.lineTo(19, 21); page.lineTo(5, 21);
        page.closeSubpath();
        p.setPen(QPen(QColor(0xb4, 0x53, 0x09), 1.2));
        p.setBrush(QColor(0xfe, 0xf3, 0xc7));
        p.drawPath(page);
        for (int i = 0; i < 4; ++i)
            p.drawLine(QPointF(8, 9 + i * 3), QPointF(16, 9 + i * 3));
        break;
    }
    }
    p.end();
    return QIcon(pm);
}

QIcon drawShapeIcon(const QString &shape)
{
    QPixmap pm(48, 48);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    p.scale(2, 2);
    Annotation a = makeAnnotation(QStringLiteral("shape"));
    a.shape = shape;
    const bool wide = shape == "arrow" || shape == "doublearrow" || shape == "chevron" || shape == "parallelogram"
        || shape == "trapezoid" || shape == "rect" || shape == "roundrect" || shape == "cloud" || shape == "ellipse";
    a.rect = wide ? QRectF(2, 5, 20, 14) : QRectF(3, 3, 18, 18);
    a.style.fill = kFill.name();
    a.style.line = kAccent.name();
    a.style.lineWidth = 1.3;
    p.translate(a.rect.topLeft());
    AnnotationItem::paintDrawing(&p, a, QRectF(QPointF(0, 0), a.rect.size()));
    return QIcon(pm);
}

QIcon drawToolIcon(DrawToolIcon kind)
{
    QPixmap pm(48, 48);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    p.scale(2, 2);
    p.setPen(QPen(kInk, 1.8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    switch (kind) {
    case DrawToolIcon::Line:
        p.drawLine(QPointF(4, 20), QPointF(20, 4));
        break;
    case DrawToolIcon::Polyline: {
        const QPolygonF pts{{3, 19}, {9, 6}, {15, 16}, {21, 5}};
        p.drawPolyline(pts);
        p.setPen(QPen(kAccent, 1));
        p.setBrush(Qt::white);
        for (const QPointF &pt : pts)
            p.drawRect(QRectF(pt - QPointF(1.6, 1.6), QSizeF(3.2, 3.2)));
        break;
    }
    case DrawToolIcon::Freehand: {
        QPainterPath path(QPointF(3, 17));
        path.cubicTo(QPointF(6, 6), QPointF(10, 22), QPointF(13, 12));
        path.cubicTo(QPointF(15, 5), QPointF(19, 9), QPointF(21, 6));
        p.setBrush(Qt::NoBrush);
        p.drawPath(path);
        break;
    }
    }
    return QIcon(pm);
}

} // namespace netd
