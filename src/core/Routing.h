// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// Connector geometry: orthogonal routing around shapes, turning a list of
// points into horizontal/vertical runs, and smoothing. Pure, unit-tested.

#include <QList>
#include <QPointF>
#include <QRectF>

namespace netd {

// Orthogonal route from port a (leaving in direction dirA, a unit axis vector)
// to port b (entered from direction dirB, pointing out of b's shape), going
// around `obstacles`. Prefers few bends, then short length. Returns the full
// polyline a ... b. Falls back to a simple elbow when no path exists.
QList<QPointF> routeOrthogonal(const QPointF &a, const QPointF &dirA, const QPointF &b, const QPointF &dirB,
                               const QList<QRectF> &obstacles, qreal stub = 16, qreal margin = 10);

// Inserts elbows so that every segment is horizontal or vertical. The first
// segment leaves `pts[0]` along `firstDir` when it has to bend.
QList<QPointF> orthogonalize(const QList<QPointF> &pts, const QPointF &firstDir);

// Drops repeated points and middle points of straight runs.
QList<QPointF> simplifyPolyline(const QList<QPointF> &pts);

} // namespace netd
