// SPDX-License-Identifier: GPL-3.0-or-later
#include "canvas/RelationsItem.h"
#include "canvas/DiagramScene.h"
#include "canvas/NodeItem.h"
#include "core/NetworkData.h"

#include <QFontMetricsF>
#include <QHash>
#include <QPainter>
#include <QtMath>

namespace netd {

static const QColor kColor(0x9333ea);

RelationsItem::RelationsItem()
{
    setZValue(1e9);   // above shapes: the arrows stop at their outline
    setAcceptedMouseButtons(Qt::NoButton);
    setAcceptHoverEvents(false);
    setFlag(ItemHasNoContents, false);
}

// Where the segment from the centre of r towards `to` leaves r.
static QPointF exitPoint(const QRectF &r, const QPointF &to)
{
    const QPointF c = r.center();
    const QPointF d = to - c;
    if (qFuzzyIsNull(d.x()) && qFuzzyIsNull(d.y()))
        return c;
    const qreal tx = qFuzzyIsNull(d.x()) ? 1e9 : (r.width() / 2 + 4) / qAbs(d.x());
    const qreal ty = qFuzzyIsNull(d.y()) ? 1e9 : (r.height() / 2 + 4) / qAbs(d.y());
    return c + d * std::min({tx, ty, qreal(1)});
}

void RelationsItem::rebuild(const DiagramScene *scene)
{
    prepareGeometryChange();
    m_arrows.clear();
    m_bounds = {};
    if (!scene->settings().relations)
        return;
    QHash<QString, NodeItem *> byId;
    const QList<NodeItem *> nodes = scene->allNodes();
    for (NodeItem *n : nodes)
        byId.insert(n->data().id, n);
    for (NodeItem *n : nodes) {
        if (!n->isVisible())
            continue;
        for (const Relation &r : relationsOf(n->data().properties)) {
            NodeItem *t = byId.value(r.target);
            if (!t || t == n || !t->isVisible())
                continue;
            const QRectF a = n->bodySceneRect(), b = t->bodySceneRect();
            // Shifted to the side, so the arrow doesn't sit on a link between the same devices.
            const QLineF axis(a.center(), b.center());
            const QPointF side = axis.length() > 0
                ? QPointF(-axis.dy(), axis.dx()) / axis.length() * std::min({a.width(), a.height(), b.width(), b.height(), qreal(36)}) * 0.45
                : QPointF();
            QLineF line(exitPoint(a.translated(side), b.center() + side), exitPoint(b.translated(side), a.center() + side));
            m_arrows << Arrow{line, r.type};
            m_bounds |= QRectF(line.p1(), line.p2()).normalized().adjusted(-80, -20, 80, 20);
        }
    }
}

void RelationsItem::paint(QPainter *p, const QStyleOptionGraphicsItem *, QWidget *)
{
    if (m_arrows.isEmpty())
        return;
    p->setRenderHint(QPainter::Antialiasing);
    QFont f = p->font();
    f.setPointSizeF(7.5);
    f.setItalic(true);
    p->setFont(f);
    const QFontMetricsF fm(f);
    for (const Arrow &a : m_arrows) {
        QPen pen(kColor, 1.3, Qt::DashLine);
        p->setPen(pen);
        p->setBrush(Qt::NoBrush);
        p->drawLine(a.line);
        // Arrow head at the target.
        if (a.line.length() > 1) {
            const qreal ang = qAtan2(a.line.dy(), a.line.dx());
            const QPointF tip = a.line.p2();
            const QPointF l = tip - QPointF(qCos(ang - 0.45), qSin(ang - 0.45)) * 9;
            const QPointF r = tip - QPointF(qCos(ang + 0.45), qSin(ang + 0.45)) * 9;
            p->setPen(QPen(kColor, 1.3));
            p->setBrush(kColor);
            p->drawPolygon(QPolygonF{tip, l, r});
        }
        if (!a.text.isEmpty()) {
            const QPointF mid = a.line.center();
            QRectF box(QPointF(), fm.size(Qt::TextSingleLine, a.text) + QSizeF(8, 2));
            box.moveCenter(mid);
            p->setPen(QPen(kColor, 0.8));
            p->setBrush(QColor(255, 255, 255, 230));
            p->drawRoundedRect(box, 3, 3);
            p->setPen(kColor.darker(130));
            p->drawText(box, Qt::AlignCenter, a.text);
        }
    }
}

} // namespace netd
