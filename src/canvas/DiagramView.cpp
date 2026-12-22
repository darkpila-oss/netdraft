// SPDX-License-Identifier: GPL-3.0-or-later
#include "canvas/DiagramView.h"
#include "canvas/DiagramScene.h"
#include "canvas/Ruler.h"

#include <QContextMenuEvent>
#include <QKeyEvent>
#include <QLabel>
#include <QResizeEvent>
#include <QScrollBar>
#include <QWheelEvent>

namespace netd {

DiagramView::DiagramView(QGraphicsScene *scene, QWidget *parent)
    : QGraphicsView(scene, parent)
{
    setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing | QPainter::SmoothPixmapTransform);
    setDragMode(RubberBandDrag);
    setTransformationAnchor(AnchorUnderMouse);
    setViewportUpdateMode(SmartViewportUpdate);
    setAcceptDrops(true);
    setFrameShape(QFrame::NoFrame);
    m_hRuler = new Ruler(Qt::Horizontal, this);
    m_vRuler = new Ruler(Qt::Vertical, this);
    m_corner = new QWidget(this);
    m_corner->setAutoFillBackground(true);
    m_corner->setStyleSheet("background: #f1f5f9;");
    setRulersVisible(true);
    connect(this, &DiagramView::zoomChanged, this, [this] { m_hRuler->update(); m_vRuler->update(); });
    centerOn(0, 0);
}

void DiagramView::setRulersVisible(bool on)
{
    m_rulersVisible = on;
    const int t = on ? Ruler::kThickness : 0;
    setViewportMargins(t, t, 0, 0);
    m_hRuler->setVisible(on);
    m_vRuler->setVisible(on);
    m_corner->setVisible(on);
    layoutRulers();
}

void DiagramView::layoutRulers()
{
    const int t = Ruler::kThickness;
    const QRect vr = viewport()->geometry();
    m_hRuler->setGeometry(vr.left() - t, vr.top() - t, vr.width() + t, t);
    m_vRuler->setGeometry(vr.left() - t, vr.top() - t, t, vr.height() + t);
    m_corner->setGeometry(vr.left() - t, vr.top() - t, t, t);
    m_corner->raise();
    if (m_attribution) {
        m_attribution->adjustSize();
        const QSize sz = m_attribution->size();
        m_attribution->move(vr.right() - sz.width() + 1, vr.bottom() - sz.height() + 1);
        m_attribution->raise();
    }
    if (m_overlay) {
        m_overlay->adjustSize();
        m_overlay->move(vr.left() + 8, vr.bottom() - m_overlay->height() - 7);
        m_overlay->raise();
    }
}

void DiagramView::setOverlay(QWidget *w)
{
    m_overlay = w;
    if (w)
        w->setParent(this);
    layoutRulers();
}

void DiagramView::setAttribution(const QString &text)
{
    if (!m_attribution) {
        m_attribution = new QLabel(this);
        m_attribution->setStyleSheet(QStringLiteral(
            "QLabel { background: rgba(255,255,255,210); color: #333; padding: 1px 4px; font-size: 11px; }"));
        m_attribution->setTextFormat(Qt::RichText);
        m_attribution->setOpenExternalLinks(true);   // the licence page
    }
    m_attribution->setText(text);
    m_attribution->setVisible(!text.isEmpty());
    layoutRulers();
}

void DiagramView::resizeEvent(QResizeEvent *e)
{
    QGraphicsView::resizeEvent(e);
    layoutRulers();
}

void DiagramView::scrollContentsBy(int dx, int dy)
{
    QGraphicsView::scrollContentsBy(dx, dy);
    m_hRuler->update();
    m_vRuler->update();
}

void DiagramView::zoomBy(qreal factor)
{
    const qreal z = zoom() * factor;
    if ((z < 0.1 && factor < 1) || (z > 8.0 && factor > 1))   // past a limit you can still come back
        return;
    scale(factor, factor);
    emit zoomChanged(zoom());
}

void DiagramView::resetZoom()
{
    setTransform(QTransform());
    emit zoomChanged(1.0);
}

void DiagramView::zoomToFit()
{
    auto *ds = qobject_cast<DiagramScene *>(scene());
    const QRectF r = ds ? ds->contentRect() : scene()->itemsBoundingRect();
    if (r.isEmpty())
        return resetZoom();
    fitInView(r.adjusted(-40, -40, 40, 40), Qt::KeepAspectRatio);
    if (zoom() > 2.0)
        setTransform(QTransform::fromScale(2.0, 2.0));
    centerOn(r.center());
    emit zoomChanged(zoom());
}

void DiagramView::wheelEvent(QWheelEvent *e)
{
    if (e->modifiers() & Qt::ControlModifier) {
        zoomBy(e->angleDelta().y() > 0 ? 1.15 : 1 / 1.15);
        e->accept();
        return;
    }
    QGraphicsView::wheelEvent(e);
}

void DiagramView::mousePressEvent(QMouseEvent *e)
{
    if (e->button() == Qt::MiddleButton || (m_spaceHeld && e->button() == Qt::LeftButton)) {
        m_panning = true;
        m_lastPan = e->pos();
        viewport()->setCursor(Qt::ClosedHandCursor);
        e->accept();
        return;
    }
    // The right button opens the context menu (contextMenuEvent): kept away
    // from the scene so it does not clear the selection the menu acts on.
    if (e->button() == Qt::RightButton) {
        e->accept();
        return;
    }
    QGraphicsView::mousePressEvent(e);
}

void DiagramView::contextMenuEvent(QContextMenuEvent *e)
{
    const bool byMouse = e->reason() == QContextMenuEvent::Mouse;
    QPoint pos = e->pos();
    if (!byMouse && !viewport()->rect().contains(pos))
        pos = viewport()->rect().center();
    emit contextMenuRequested(viewport()->mapToGlobal(pos), mapToScene(pos), byMouse);
    e->accept();
}

void DiagramView::mouseMoveEvent(QMouseEvent *e)
{
    if (m_panning) {
        const QPoint d = e->pos() - m_lastPan;
        m_lastPan = e->pos();
        horizontalScrollBar()->setValue(horizontalScrollBar()->value() - d.x());
        verticalScrollBar()->setValue(verticalScrollBar()->value() - d.y());
        return;
    }
    const QPointF sp = mapToScene(e->pos());
    m_hRuler->setCursorPos(sp);
    m_vRuler->setCursorPos(sp);
    QGraphicsView::mouseMoveEvent(e);
}

void DiagramView::mouseReleaseEvent(QMouseEvent *e)
{
    if (m_panning) {
        m_panning = false;
        viewport()->setCursor(m_spaceHeld ? Qt::OpenHandCursor : Qt::ArrowCursor);
        return;
    }
    if (e->button() == Qt::RightButton) {
        e->accept();
        return;
    }
    QGraphicsView::mouseReleaseEvent(e);
}

void DiagramView::keyPressEvent(QKeyEvent *e)
{
    if (e->key() == Qt::Key_Space && !e->isAutoRepeat()) {
        m_spaceHeld = true;
        viewport()->setCursor(Qt::OpenHandCursor);
        return;
    }
    QGraphicsView::keyPressEvent(e);
}

// The release of the space bar goes to whoever has the focus then.
void DiagramView::focusOutEvent(QFocusEvent *e)
{
    if (m_spaceHeld) {
        m_spaceHeld = false;
        if (!m_panning)
            viewport()->setCursor(Qt::ArrowCursor);
    }
    QGraphicsView::focusOutEvent(e);
}

void DiagramView::keyReleaseEvent(QKeyEvent *e)
{
    if (e->key() == Qt::Key_Space && !e->isAutoRepeat()) {
        m_spaceHeld = false;
        viewport()->setCursor(Qt::ArrowCursor);
        return;
    }
    QGraphicsView::keyReleaseEvent(e);
}

} // namespace netd
