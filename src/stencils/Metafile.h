// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QByteArray>
#include <QImage>
#include <QRectF>
#include <QString>
#include <QTransform>

class QPainter;

namespace netd::metafile {

// Windows metafile pictures, the vector pictures inside most vendor Visio stencils:
// EMF (Enhanced Metafile, 32-bit Windows) and WMF (Windows Metafile, 16-bit, with
// or without the "placeable" header). NetDraft plays their GDI records itself:
// lines, curves, polygons, rectangles, ellipses, arcs, paths, pens, brushes,
// hatches, text, bitmaps, transforms and map modes. EMF+ records (GDI+) are
// skipped: the EMF+ files Visio makes carry the same picture in GDI records too.

enum class Kind { None, Emf, Wmf };

// What the data is, from its header.
Kind detect(const QByteArray &data);

// Draws the picture so that its frame fills `target`, in the painter's coordinates
// (y down). False when the data is not a metafile NetDraft can read, or it draws
// nothing.
bool draw(const QByteArray &data, QPainter *painter, const QRectF &target);

// The picture's own size in inches (from the EMF frame or the WMF placeable
// header); empty when the file does not say.
QSizeF naturalSize(const QByteArray &data);

// SVG elements (no <svg> root) that draw the picture into `target`, with `m`
// applied after. Ids are made unique with `idPrefix`. Empty when nothing is drawn.
QString svgElements(const QByteArray &data, const QRectF &target, const QTransform &m = {},
                    const QString &idPrefix = QStringLiteral("mf"));

// A whole SVG document of the picture, `size` pixels wide and high (its natural
// size at 96 dpi when empty).
QByteArray toSvg(const QByteArray &data, QSizeF size = {});

// A .bmp file as an image, keeping the alpha of 32-bit pixels, which Qt's own
// reader drops.
QImage bmpImage(const QByteArray &data);

// Replaces the <image> elements of an SVG document whose picture is an EMF or a
// WMF (data:image/emf or image/wmf, as librevenge writes them) with the drawing,
// and turns BMP pictures into PNG so their transparency shows. *unsupported
// counts the metafiles that could not be drawn (they are left out).
QString inlineMetafileImages(const QString &svg, int *unsupported = nullptr);

} // namespace netd::metafile
