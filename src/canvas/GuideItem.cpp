// SPDX-License-Identifier: GPL-3.0-or-later
#include "canvas/GuideItem.h"

#include <QPainter>
#include <QPainterPathStroker>
#include <QStyleOptionGraphicsItem>

namespace netd {

static constexpr qreal kExtent = 100000;

GuideItem::GuideItem(const Guide &g) : m_guide(g)
{
    setFlags(ItemIsSelectable | ItemIsMovable | ItemSendsGeometryChanges);
    setZValue(1e6);
    setCursor(g.orientation == Qt::Vertical ? Qt::SizeHorCursor : Qt::SizeVerCursor);
    if (g.orientation == Qt::Vertical) {
        setLine(0, -kExtent, 0, kExtent);
        setPos(g.pos, 0);
    } else {
        setLine(-kExtent, 0, kExtent, 0);
        setPos(0, g.pos);
    }
}

Guide GuideItem::data() const
{
    Guide g = m_guide;
    g.pos = position();
    return g;
}

QPainterPath GuideItem::shape() const
{
    QPainterPath p;
    p.moveTo(line().p1());
    p.lineTo(line().p2());
    QPainterPathStroker s;
    s.setWidth(6);
    return s.createStroke(p);
}

void GuideItem::paint(QPainter *p, const QStyleOptionGraphicsItem *, QWidget *)
{
    QPen pen(isSelected() ? QColor(0x25, 0x63, 0xeb) : QColor(0x06, 0xb6, 0xd4), 0, Qt::DashLine);
    pen.setCosmetic(true);
    pen.setWidthF(1);
    p->setPen(pen);
    p->drawLine(line());
}

QVariant GuideItem::itemChange(GraphicsItemChange change, const QVariant &value)
{
    if (change == ItemPositionChange) {
        QPointF p = value.toPointF();
        if (m_guide.orientation == Qt::Vertical)
            p.setY(0);
        else
            p.setX(0);
        return p;
    }
    return QGraphicsLineItem::itemChange(change, value);
}

} // namespace netd
