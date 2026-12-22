// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QGraphicsView>

class QLabel;

namespace netd {

class Ruler;

// Zoom with Ctrl+wheel, pan with middle mouse or Space+drag.
class DiagramView : public QGraphicsView {
    Q_OBJECT
public:
    explicit DiagramView(QGraphicsScene *scene, QWidget *parent = nullptr);

    void zoomBy(qreal factor);
    void zoomToFit();
    void resetZoom();
    qreal zoom() const { return transform().m11(); }
    void setRulersVisible(bool on);
    bool rulersVisible() const { return m_rulersVisible; }
    // Small credit line in the bottom-right corner (map attribution); empty hides it.
    void setAttribution(const QString &text);
    // A floating tool bar in the bottom-left corner of the canvas (map controls).
    void setOverlay(QWidget *w);

signals:
    void zoomChanged(qreal zoom);
    // Right click (or the menu key) on the page: `byMouse` false for the key.
    void contextMenuRequested(const QPoint &globalPos, const QPointF &scenePos, bool byMouse);

protected:
    void wheelEvent(QWheelEvent *e) override;
    void mousePressEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
    void contextMenuEvent(QContextMenuEvent *e) override;
    void keyPressEvent(QKeyEvent *e) override;
    void keyReleaseEvent(QKeyEvent *e) override;
    void focusOutEvent(QFocusEvent *e) override;
    void resizeEvent(QResizeEvent *e) override;
    void scrollContentsBy(int dx, int dy) override;

private:
    bool m_panning = false;
    bool m_spaceHeld = false;
    QPoint m_lastPan;
    Ruler *m_hRuler = nullptr;
    Ruler *m_vRuler = nullptr;
    QWidget *m_corner = nullptr;
    QLabel *m_attribution = nullptr;
    QWidget *m_overlay = nullptr;
    bool m_rulersVisible = true;
    void layoutRulers();
};

} // namespace netd
