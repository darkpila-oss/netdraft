// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/Document.h"

#include <QGraphicsLineItem>

namespace netd {

// A ruler guide across the whole page. It can be dragged along its own axis
// only; shapes dragged near it snap to it.
class GuideItem : public QGraphicsLineItem {
public:
    enum { Type = UserType + 3 };
    int type() const override { return Type; }

    explicit GuideItem(const Guide &g);
    Guide data() const;
    Qt::Orientation orientation() const { return m_guide.orientation; }
    qreal position() const { return m_guide.orientation == Qt::Vertical ? pos().x() : pos().y(); }

    QPainterPath shape() const override;
    void paint(QPainter *p, const QStyleOptionGraphicsItem *opt, QWidget *w) override;

protected:
    QVariant itemChange(GraphicsItemChange change, const QVariant &value) override;

private:
    Guide m_guide;
};

} // namespace netd
