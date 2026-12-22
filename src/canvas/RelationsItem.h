// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QGraphicsItem>
#include <QPainterPath>

namespace netd {

class DiagramScene;

// Draws the relations between devices of the page ("depends on", "protected
// by"…) as dashed arrows with their type in the middle. View option.
class RelationsItem : public QGraphicsItem {
public:
    RelationsItem();
    void rebuild(const DiagramScene *scene);
    QRectF boundingRect() const override { return m_bounds; }
    QPainterPath shape() const override { return {}; }  // never hit by the mouse
    void paint(QPainter *p, const QStyleOptionGraphicsItem *, QWidget *) override;

private:
    struct Arrow {
        QLineF line;
        QString text;
    };
    QList<Arrow> m_arrows;
    QRectF m_bounds;
};

} // namespace netd
