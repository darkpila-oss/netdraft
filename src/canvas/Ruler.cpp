// SPDX-License-Identifier: GPL-3.0-or-later
#include "canvas/Ruler.h"
#include "canvas/DiagramScene.h"

#include <QGraphicsView>
#include <QMouseEvent>
#include <QPainter>
#include <QtMath>

namespace netd {

Ruler::Ruler(Qt::Orientation o, QGraphicsView *view)
    : QWidget(view), m_orientation(o), m_view(view)
{
    setCursor(o == Qt::Horizontal ? Qt::SplitVCursor : Qt::SplitHCursor);
    setToolTip(tr("Drag onto the page to add a guide"));
}

qreal Ruler::sceneAt(int widgetPos) const
{
    // Ruler and viewport share the same origin along the ruler's axis.
    const QPoint vp = m_orientation == Qt::Horizontal ? QPoint(widgetPos - Ruler::kThickness, 0)
                                                      : QPoint(0, widgetPos - Ruler::kThickness);
    const QPointF sp = m_view->mapToScene(vp);
    return m_orientation == Qt::Horizontal ? sp.x() : sp.y();
}

void Ruler::setCursorPos(const QPointF &scenePos)
{
    m_cursor = m_orientation == Qt::Horizontal ? scenePos.x() : scenePos.y();
    update();
}

void Ruler::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.fillRect(rect(), QColor(0xf1, 0xf5, 0xf9));
    p.setPen(QColor(0xcb, 0xd5, 0xe1));
    if (m_orientation == Qt::Horizontal)
        p.drawLine(0, height() - 1, width(), height() - 1);
    else
        p.drawLine(width() - 1, 0, width() - 1, height());

    const qreal zoom = m_view->transform().m11();
    // Pick a major step that leaves at least ~60 px between labels.
    static const qreal steps[] = {10, 20, 50, 100, 200, 500, 1000, 2000, 5000};
    qreal major = steps[8];
    for (qreal s : steps)
        if (s * zoom >= 60) { major = s; break; }
    while (major * zoom < 60 && major < 1e9)
        major *= 2;
    const qreal minor = major / 5;

    const int len = m_orientation == Qt::Horizontal ? width() : height();
    const qreal a = sceneAt(0), b = sceneAt(len);
    QFont f = font();
    f.setPointSizeF(qMax(6.5, f.pointSizeF() - 2.5));
    p.setFont(f);
    p.setPen(QColor(0x64, 0x74, 0x8b));
    // Counted first: far from the origin v + minor may round back to v.
    const qreal first = std::floor(a / minor), ticks = std::floor(b / minor) - first;
    for (int i = 0; ticks < 20000 && i <= ticks; ++i) {
        const qreal v = (first + i) * minor;
        const qreal pix = (v - a) * zoom;
        const bool isMajor = std::fmod(first + i, 5.0) == 0;
        const int tick = isMajor ? 10 : 4;
        if (m_orientation == Qt::Horizontal) {
            p.drawLine(QPointF(pix, kThickness - tick), QPointF(pix, kThickness));
            if (isMajor)
                p.drawText(QPointF(pix + 2, 9), QString::number(v));
        } else {
            p.drawLine(QPointF(kThickness - tick, pix), QPointF(kThickness, pix));
            if (isMajor) {
                p.save();
                p.translate(9, pix + 2);
                p.rotate(-90);
                p.drawText(QPointF(-p.fontMetrics().horizontalAdvance(QString::number(v)), 0), QString::number(v));
                p.restore();
            }
        }
    }
    if (!qIsNaN(m_cursor)) {
        const qreal pix = (m_cursor - a) * zoom;
        p.setPen(QColor(0xec, 0x48, 0x99));
        if (m_orientation == Qt::Horizontal)
            p.drawLine(QPointF(pix, 0), QPointF(pix, kThickness));
        else
            p.drawLine(QPointF(0, pix), QPointF(kThickness, pix));
    }
}

bool Ruler::dragTarget(const QPoint &globalPos, qreal *scenePos) const
{
    const QPoint vp = m_view->viewport()->mapFromGlobal(globalPos);
    const QPointF sp = m_view->mapToScene(vp);
    // Top ruler makes horizontal guides (a y value), left ruler vertical ones.
    *scenePos = m_orientation == Qt::Horizontal ? sp.y() : sp.x();
    return m_view->viewport()->rect().contains(vp);
}

void Ruler::mousePressEvent(QMouseEvent *e)
{
    m_dragging = e->button() == Qt::LeftButton;
}

void Ruler::mouseMoveEvent(QMouseEvent *e)
{
    auto *scene = qobject_cast<DiagramScene *>(m_view->scene());
    if (!m_dragging || !scene)
        return;
    qreal v;
    const Qt::Orientation guide = m_orientation == Qt::Horizontal ? Qt::Horizontal : Qt::Vertical;
    if (dragTarget(e->globalPosition().toPoint(), &v))
        scene->setGuidePreview(guide, v);
    else
        scene->clearGuidePreview();
}

void Ruler::mouseReleaseEvent(QMouseEvent *e)
{
    auto *scene = qobject_cast<DiagramScene *>(m_view->scene());
    if (!m_dragging || !scene)
        return;
    m_dragging = false;
    scene->clearGuidePreview();
    qreal v;
    if (dragTarget(e->globalPosition().toPoint(), &v))
        scene->addGuide(m_orientation == Qt::Horizontal ? Qt::Horizontal : Qt::Vertical, v);
}

} // namespace netd
