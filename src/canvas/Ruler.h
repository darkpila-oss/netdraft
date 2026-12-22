// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QWidget>

class QGraphicsView;

namespace netd {

// Ruler along the top (Qt::Horizontal) or left (Qt::Vertical) edge of the
// view, in scene units. Drag from it onto the page to drop a guide.
class Ruler : public QWidget {
    Q_OBJECT
public:
    static constexpr int kThickness = 20;
    Ruler(Qt::Orientation o, QGraphicsView *view);
    void setCursorPos(const QPointF &scenePos);

protected:
    void paintEvent(QPaintEvent *e) override;
    void mousePressEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;

private:
    qreal sceneAt(int widgetPos) const;
    bool dragTarget(const QPoint &globalPos, qreal *scenePos) const;

    Qt::Orientation m_orientation;
    QGraphicsView *m_view;
    qreal m_cursor = qQNaN();
    bool m_dragging = false;
};

} // namespace netd
