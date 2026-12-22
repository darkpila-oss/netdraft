// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/Document.h"

#include <QGraphicsItem>

namespace netd {

class DiagramScene;

// Free text, container or callout (see Annotation). Position = top-left of
// the box; the size lives in the data.
class AnnotationItem : public QGraphicsItem {
public:
    enum { Type = UserType + 4 };
    int type() const override { return Type; }

    explicit AnnotationItem(const Annotation &a);

    Annotation data() const;
    void setData(const Annotation &a);
    const QString &id() const { return m_data.id; }
    QString kind() const { return m_data.kind; }
    bool isContainer() const { return m_data.kind == "container"; }
    bool isCallout() const { return m_data.kind == "callout"; }
    qreal titleHeight() const;   // title band of a container
    // A drawing shape ("shape") or a free line ("path").
    bool isDrawing() const { return m_data.kind == "shape" || m_data.kind == "path"; }
    bool isPath() const { return m_data.kind == "path"; }
    // A line or polygon whose corners are edited one by one (handle kVertex + i).
    bool hasVertexHandles() const;
    static constexpr int kVertex = 100;
    bool isLocked() const { return m_data.locked; }
    const QString &target() const { return m_data.target; }
    QRectF boxSceneRect() const { return mapRectToScene(box()); }

    // Resize handles 0..7, clockwise from top-left; -1 = none.
    void setShowHandles(bool show);
    int handleAt(const QPointF &scenePos, qreal zoom) const;

    // The callout's target moved or changed: recompute the leader line.
    void targetChanged();

    QRectF boundingRect() const override;
    QPainterPath shape() const override;
    void paint(QPainter *p, const QStyleOptionGraphicsItem *opt, QWidget *w) override;

    static QFont fontFor(const ShapeStyle &s, bool monospace = false);
    // Size of a text box or callout that shows all its text, wrapped at `width`
    // (<= 0: at its own line breaks, and at 1200 px).
    static QSizeF textBoxSize(const Annotation &a, qreal width);
    // Outline of a shape or path as painter paths (local coordinates):
    // `fill` holds the filled pieces, `stroke` everything that is outlined.
    static void drawingPaths(const Annotation &a, QPainterPath *fill, QPainterPath *stroke);
    // Paints a shape or path (without selection marks), also used for previews.
    static void paintDrawing(QPainter *p, const Annotation &a, const QRectF &box);

protected:
    QVariant itemChange(GraphicsItemChange change, const QVariant &value) override;

private:
    QRectF box() const { return QRectF(QPointF(0, 0), m_data.rect.size()); }
    QString displayText() const;
    bool showsNote() const;
    QPointF leaderEnd() const;   // item coordinates, NaN if no target
    QList<QPointF> handlePoints() const;

    Annotation m_data;
    bool m_showHandles = false;
    QPointF m_leader{qQNaN(), qQNaN()};
};

} // namespace netd
