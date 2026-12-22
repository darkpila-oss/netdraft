// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/Document.h"

#include <QList>
#include <QPointF>
#include <QSizeF>
#include <QString>

namespace netd {

// Classic drawing shapes (rectangle, ellipse, star, arrow...) and free lines,
// stored as annotations of kind "shape" and "path". The geometry is computed
// here, without a GUI, so the canvas, the exports and the AI tools agree.

struct DrawShapeInfo {
    QString id;          // stored in the file
    const char *name;    // English name, translated in context "DrawShapes"
};

// The shapes offered in the Shapes tool, in menu order.
const QList<DrawShapeInfo> &drawShapes();
bool isDrawShape(const QString &id);
QString drawShapeName(const QString &id);   // translated

// One piece of an outline, in coordinates local to the annotation's box.
struct ShapeOutline {
    QList<QPointF> points;
    bool closed = true;
    bool filled = true;   // false: only stroked (e.g. the rim of a cylinder)
};

// Outline of `shape` in a box of `size`, mirrored then turned by `rotation`
// (0, 90, 180, 270, clockwise). Curves are flattened into short segments.
QList<ShapeOutline> drawShapeOutline(const QString &shape, const QSizeF &size, int rotation = 0,
                                     bool flipH = false, bool flipV = false);
// Outline of a "shape" or "path" annotation (empty for other kinds).
QList<ShapeOutline> annotationOutline(const Annotation &a);

// Makes a path's points start at (0, 0) and its rect their bounding box,
// keeping them where they are on the page.
void normalizePath(Annotation &a);
// Scales a path's points to a new box (from resizing).
void resizePath(Annotation &a, const QRectF &newRect);
// Turns a shape or path by a multiple of 90° (clockwise) around its centre.
void rotateDrawing(Annotation &a, int degrees);
// Mirrors a shape or path: Qt::Horizontal = left-right.
void flipDrawing(Annotation &a, Qt::Orientation axis);

// Fewer points along the same line (Ramer-Douglas-Peucker), for freehand strokes.
QList<QPointF> simplifyPolyline(const QList<QPointF> &pts, qreal tolerance);

} // namespace netd
