// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QByteArray>
#include <QList>
#include <QPointF>
#include <QSizeF>
#include <QStringList>
#include <QVariantMap>

#include "core/Document.h"

namespace netd {

// One master (shape) of a Visio stencil, converted to SVG.
struct VisioShape {
    QString name;
    QByteArray svg;
    QSizeF size;            // default size on the page, in scene units
    QList<QPointF> ports;   // connection points, relative (0..1), y down; empty = default
    QString description;    // the master's prompt
    QVariantMap metadata;   // the master's shape data (Manufacturer, Part number…) that has a value
};

struct VisioImportResult {
    QList<VisioShape> shapes;
    QStringList skipped;    // "Name: reason" for masters that could not be converted
    QString error;          // the whole file could not be read
};

// Reads a Visio 2013+ stencil (.vssx; .vsdx/.vstx document masters work too), or
// an older .vss stencil when NetDraft has libvisio.
// Geometry (lines, arcs, elliptical arcs, ellipses, Béziers, NURBS, polylines),
// fill and line colours, groups and PNG/JPEG/GIF/BMP pictures are converted.
// EMF/WMF pictures too (see Metafile.h); text is not.
VisioImportResult importVisioStencil(const QString &path);
VisioImportResult importVisioStencilData(const QByteArray &zipData);

// A Visio drawing turned into a NetDraft drawing.
struct VisioDrawingResult {
    Drawing drawing;          // pages; drawing.stencils carries the shapes it uses
    QStringList warnings;     // what could not be brought over
    QString error;            // the whole file could not be read
};

// Reads a Visio 2013+ drawing (.vsdx): pages, background pages, layers, shapes
// (each with its own look, as a shape of the drawing), text boxes, containers,
// connectors glued to shapes as links (with their connection point), shape data
// as fields, interfaces, links and notes. `name` names the drawing's shapes library.
VisioDrawingResult importVisioDrawing(const QByteArray &zipData, const QString &name);
VisioDrawingResult importVisioDrawing(const QString &path);

// .vsdx with the reader above; .vsd (Visio 2002–2010) through libvisio when
// NetDraft was built with it.
VisioDrawingResult importVisioDrawingFile(const QString &path);
bool visioBinarySupported();
VisioDrawingResult importVisioBinary(const QString &path);         // only with libvisio
VisioImportResult importVisioBinaryStencil(const QString &path);   // .vss, only with libvisio

} // namespace netd
