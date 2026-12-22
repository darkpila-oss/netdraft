// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/Document.h"

#include <QGraphicsPathItem>

namespace netd {

class NodeItem;

// A connector glued to ports of two nodes. Orthogonal links route around
// shapes unless the user placed bend points; straight and curved links pass
// through their bend points.
class LinkItem : public QGraphicsPathItem {
public:
    enum { Type = UserType + 2 };
    int type() const override { return Type; }

    // What a press on a selected link grabbed.
    struct Handle {
        enum Kind { None, FromEnd, ToEnd, Waypoint, Segment, Label } kind = None;
        int index = -1;   // waypoint index, or segment index into points()
    };

    LinkItem(const Link &data, NodeItem *from, NodeItem *to);

    Link data() const { return m_data; }
    const QString &id() const { return m_data.id; }
    NodeItem *fromNode() const { return m_from; }
    NodeItem *toNode() const { return m_to; }
    void setLabel(const QString &label);
    void setProperties(const QVariantMap &props);
    const QList<Note> &notes() const { return m_data.notes; }
    void setNotes(const QList<Note> &notes);

    // Replaces geometry and style (and possibly the glued nodes).
    void setData(const Link &data, NodeItem *from, NodeItem *to);

    void attach();   // register with both nodes
    void detach();   // unregister from both nodes
    void updatePath();
    const QList<QPointF> &points() const { return m_points; }  // polyline as routed (scene)

    Handle handleAt(const QPointF &scenePos, qreal zoom) const;
    // `pts` after sliding run `seg` (pts[seg]..pts[seg+1]) so it passes through `p`.
    static QList<QPointF> movedSegment(QList<QPointF> pts, int seg, const QPointF &p);
    qreal nearestT(const QPointF &scenePos) const;

    // Where the label and the interface names are drawn (scene), empty when
    // there is no such text. The ...At variants tell where they would go
    // with other settings, for the automatic label layout.
    QRectF labelSceneRect() const { return m_labelRect; }
    QRectF ifLabelSceneRect(bool fromEnd) const { return fromEnd ? m_fromIfRect : m_toIfRect; }
    QRectF labelRectAt(qreal t, int side) const;
    QRectF ifLabelRectAt(bool fromEnd, const QPointF &at) const;
    QString ifName(bool fromEnd) const;
    static QFont labelFont();
    static QFont ifFont();

    QPainterPath shape() const override;
    QRectF boundingRect() const override;
    void paint(QPainter *p, const QStyleOptionGraphicsItem *opt, QWidget *w) override;

protected:
    QVariant itemChange(GraphicsItemChange change, const QVariant &value) override;

private:
    void resolvePorts(int *fp, int *tp) const;
    QPainterPath buildPath(const QList<QPointF> &pts, bool jumps) const;
    void drawArrow(QPainter *p, const QString &kind, const QPointF &tip, const QPointF &from) const;
    QList<QPointF> segmentMidpoints() const;
    void updateLabelRects();

    Link m_data;
    NodeItem *m_from;
    NodeItem *m_to;
    QList<QPointF> m_points;
    QRectF m_labelRect;
    QRectF m_fromIfRect;
    QRectF m_toIfRect;
};

} // namespace netd
