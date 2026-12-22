// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/Document.h"

#include <QGraphicsObject>

namespace netd {

class LinkItem;
struct Stencil;

// Everything the geometry commands (move, resize, rotate, flip, lock) change.
struct NodeState {
    QPointF pos;
    QSizeF size;
    qreal rotation = 0;
    bool flipH = false, flipV = false, locked = false;
    bool operator==(const NodeState &o) const
    {
        return pos == o.pos && size == o.size && rotation == o.rotation && flipH == o.flipH
            && flipV == o.flipV && locked == o.locked;
    }
};

class NodeItem : public QGraphicsObject {
    Q_OBJECT
public:
    enum { Type = UserType + 1 };
    int type() const override { return Type; }

    // Selection handles: 0..7 resize (clockwise from top-left), 8 rotate.
    enum Handle { NoHandle = -1, TopLeft, Top, TopRight, Right, BottomRight, Bottom, BottomLeft, Left, Rotate };

    explicit NodeItem(const Node &data);

    Node data() const;               // snapshot for saving / undo
    const QString &id() const { return m_data.id; }
    void setLabel(const QString &label);
    void setProperties(const QVariantMap &props);
    const QList<Note> &notes() const { return m_data.notes; }
    void setNotes(const QList<Note> &notes);
    const QString &group() const { return m_data.group; }
    void setGroup(const QString &group) { m_data.group = group; }

    void setLabelStyle(const ShapeStyle &s);
    void setLayer(const QString &id) { m_data.layer = id; }
    QFont labelFont() const;

    NodeState state() const;
    void setState(const NodeState &s);
    bool isLocked() const { return m_data.locked; }
    QSizeF size() const { return m_data.size; }
    qreal rotation() const { return m_data.rotation; }

    // The icon as drawn (rotated/flipped), in scene coordinates.
    QRectF bodySceneRect() const { return mapRectToScene(visualBodyRect()); }
    // Where the drawn body of `s` would be, in scene coordinates.
    static QRectF visualRectFor(const NodeState &s);
    // The name under the icon, in scene coordinates (empty when there is none).
    QRectF labelSceneRect() const { return m_data.label.isEmpty() ? QRectF() : mapRectToScene(labelRect()); }
    QPointF bodySceneCenter() const { return mapToScene(bodyRect().center()); }

    void setShowHandles(bool show);
    Handle handleAt(const QPointF &scenePos, qreal zoom) const;

    QRectF boundingRect() const override;
    QPainterPath shape() const override;
    void paint(QPainter *p, const QStyleOptionGraphicsItem *opt, QWidget *w) override;

    int portCount() const;
    QPointF portScenePos(int index) const;
    QPointF portDirection(int index) const;  // unit vector pointing outwards
    QString portName(int index) const;       // from the shape's connection points, may be empty
    // How far a point is from a port. A bottom port is drawn below the device's
    // name: the whole stretch from the body's edge down to the dot counts as the port.
    qreal portDistance(int index, const QPointF &scenePos) const;
    int nearestPort(const QPointF &scenePos) const;
    void setShowPorts(bool show);

    void attachLink(LinkItem *l) { m_links.append(l); }
    void detachLink(LinkItem *l) { m_links.removeAll(l); }
    const QList<LinkItem *> &links() const { return m_links; }
    void updateLinks();

signals:
    void changed();

protected:
    QVariant itemChange(GraphicsItemChange change, const QVariant &value) override;
    void hoverEnterEvent(QGraphicsSceneHoverEvent *e) override;
    void hoverLeaveEvent(QGraphicsSceneHoverEvent *e) override;

private:
    QPointF portBodyPos(int index) const;    // on the body, before making room for the label
    QRectF bodyRect() const { return {QPointF(0, 0), m_data.size}; }
    QTransform bodyTransform() const;
    static QTransform transformFor(const QSizeF &size, qreal rotation, bool flipH, bool flipV);
    QRectF visualBodyRect() const { return bodyTransform().mapRect(bodyRect()); }
    QList<QPointF> handlePoints() const;   // item coordinates, index = Handle
    QList<QPointF> ports() const;
    QRectF noteBadgeRect() const;
    QRectF labelRect() const;
    void updateToolTip();

    Node m_data;
    const Stencil *m_stencil = nullptr;
    QList<LinkItem *> m_links;
    bool m_hover = false;
    bool m_showPorts = false;
    bool m_showHandles = false;
};

} // namespace netd
