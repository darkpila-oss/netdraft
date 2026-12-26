// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QJsonObject>
#include <QList>
#include <QPointF>
#include <QRectF>
#include <QSizeF>
#include <QString>
#include <QVariantMap>

namespace netd {

// A free-text note attached to a device or link: running configs, inventory
// details, to-dos... An object can carry several named notes.
struct Note {
    QString title;
    QString body;
    bool operator==(const Note &o) const { return title == o.title && body == o.body; }
};

// Fill, outline and text of an annotation, or the label text of a device.
// Empty colour = transparent / default.
struct ShapeStyle {
    QString fill;
    QString line = QStringLiteral("#64748b");
    qreal lineWidth = 1;
    QString dash = QStringLiteral("solid");
    QString textColor = QStringLiteral("#1f2937");
    qreal fontSize = 10;       // points at 100% zoom
    bool bold = false;
    bool italic = false;
    QString align = QStringLiteral("left");  // left, center, right
    // Drawing shapes and lines: opacity of fill and outline (0..1) and the
    // ends of an open line (none, arrow, open, dot).
    qreal fillOpacity = 1;
    qreal lineOpacity = 1;
    QString arrowStart = QStringLiteral("none");
    QString arrowEnd = QStringLiteral("none");
    bool operator==(const ShapeStyle &o) const
    {
        return fill == o.fill && line == o.line && lineWidth == o.lineWidth && dash == o.dash
            && textColor == o.textColor && fontSize == o.fontSize && bold == o.bold && italic == o.italic
            && align == o.align && fillOpacity == o.fillOpacity && lineOpacity == o.lineOpacity
            && arrowStart == o.arrowStart && arrowEnd == o.arrowEnd;
    }
};

// A device or shape placed on the page.
struct Node {
    QString id;
    QString stencilId;      // "<library>/<stencil>", e.g. "generic/router"
    QString label;
    QPointF pos;            // top-left, scene units (1 unit = 1 px at 100%)
    QSizeF size{64, 64};
    QVariantMap properties; // hostname, vendor, model, mgmt IP, ...
    QList<Note> notes;
    qreal z = 0;            // stacking order among nodes (higher = on top), 0 = unset
    QString group;          // innermost group this node belongs to, empty = none
    qreal rotation = 0;     // degrees, clockwise, around the body centre
    bool flipH = false;
    bool flipV = false;
    bool locked = false;    // protected from moving, resizing and rotating
    QString layer;          // layer id, empty = no layer
    ShapeStyle labelStyle{{}, {}, 1, QStringLiteral("solid"), QStringLiteral("#1f2937"), 10, false, false,
                          QStringLiteral("center")};
};

// Things drawn on the page that are not network devices:
//  - "text": a free text box
//  - "container": a titled frame (VLAN, rack, site, zone); shapes inside move with it
//  - "callout": a text box with a leader line to a device or link; with
//    noteIndex >= 0 it shows that note of the target, live
//  - "shape": a drawing shape (rectangle, ellipse, star...: see DrawShapes.h)
//    with fill, outline and optional text inside
//  - "path": a line, polyline, polygon or freehand stroke through `points`
struct Annotation {
    QString id;
    QString kind = QStringLiteral("text");
    QRectF rect{0, 0, 160, 60};
    QString text;
    QString target;
    int noteIndex = -1;
    ShapeStyle style;
    qreal z = 0;
    bool locked = false;
    QString layer;
    // "shape": which shape, turned in steps of 90° (clockwise) after mirroring.
    QString shape;
    int rotation = 0;
    bool flipH = false;
    bool flipV = false;
    // "path": points relative to the top-left of `rect` (whose size is their
    // bounding box); closed = polygon, smooth = drawn as a curve through them.
    QList<QPointF> points;
    bool closed = false;
    bool smooth = false;
};

// A layer groups objects of a page across positions (e.g. physical, L2, L3,
// management) so they can be shown, locked or printed together.
struct Layer {
    QString id;
    QString name;
    bool visible = true;
    bool locked = false;
    bool printable = true;
};

// Paper for printing/PDF. "fit" sizes the page to its content.
struct PageSetup {
    QString paper = QStringLiteral("fit");   // fit, A4, A3, Letter, Tabloid
    bool landscape = true;
    QSizeF size() const;                     // scene units (96 per inch); empty for "fit"
};

// An OpenStreetMap map drawn under a page (for WANs). The geographic point
// (lat, lon) sits at scene point `anchor`; at 100% zoom one scene unit is one
// map pixel of OSM zoom level `zoom`. Tiles are only downloaded when the user
// has turned online maps on.
struct MapBackground {
    bool enabled = false;
    double lat = 0;
    double lon = 0;
    int zoom = 12;
    QPointF anchor;
    qreal opacity = 0.8;
    QString place;          // name of the place found by search, for display
    bool isSet() const { return enabled || lat != 0 || lon != 0 || !place.isEmpty(); }
    bool operator==(const MapBackground &o) const
    {
        return enabled == o.enabled && lat == o.lat && lon == o.lon && zoom == o.zoom && anchor == o.anchor
            && opacity == o.opacity && place == o.place;
    }
};

// How a link is drawn. Colours are "#rrggbb".
struct LineStyle {
    QString color = QStringLiteral("#475569");
    qreal width = 2;
    QString dash = QStringLiteral("solid");      // solid, dash, dot, dashdot
    QString arrowStart = QStringLiteral("none"); // none, arrow, open, dot
    QString arrowEnd = QStringLiteral("none");
    bool operator==(const LineStyle &o) const
    {
        return color == o.color && width == o.width && dash == o.dash && arrowStart == o.arrowStart
            && arrowEnd == o.arrowEnd;
    }
};

// A connection between two ports of two nodes.
struct Link {
    QString id;
    QString fromNode;
    int fromPort = -1;      // index into the stencil's connection points, -1 = auto
    QString toNode;
    int toPort = -1;
    QString label;
    QVariantMap properties; // speed, VLAN, interface names, ...
    QList<Note> notes;
    QString route = QStringLiteral("orthogonal");  // orthogonal, straight, curved
    QList<QPointF> waypoints;  // user bend points, scene units; empty = automatic route
    LineStyle style;
    qreal labelT = 0.5;        // label position along the line, 0..1
    // Label on the line (0) or beside it: 1 = left of the direction from
    // `fromNode` to `toNode` (as seen on screen), -1 = right. Beyond 1 the rest
    // is extra distance from the line: 13 = left, 12 units further out.
    int labelSide = 0;
    // Where the interface names (properties fromIf/toIf) sit near each end:
    // x = distance along the line from the end to the near edge of the text,
    // (negative: back over the device), y = side and extra distance, as for
    // labelSide.
    QPointF fromIfAt{4, 1};
    QPointF toIfAt{4, 1};
    QString layer;
};

// Diagram-wide drawing options.
struct DocSettings {
    bool lineJumps = true;        // horizontal lines hop over vertical ones
    bool interfaceLabels = true;  // show link interface names near the ends
    bool relations = true;        // draw relations between devices as dashed arrows
};

// A ruler guide: a vertical (x = pos) or horizontal (y = pos) line shapes snap to.
struct Guide {
    QString id;
    Qt::Orientation orientation = Qt::Vertical;
    qreal pos = 0;
};

// A group of nodes (and nested groups) that is selected and moved as one unit.
struct Group {
    QString id;
    QString parent;         // enclosing group, empty = top level
    QString name;
};

// An annotation kind "pageref" is an off-page reference: `target` is a page id.

// A new annotation of `kind` with the default look for that kind.
Annotation makeAnnotation(const QString &kind);

// One page of a drawing. (Kept under its historical name: a single-page
// file is just a Document.)
class Document {
public:
    static constexpr int kFormatVersion = 2;

    QString title;
    // Page identity and setup.
    QString pageId;
    QString pageName;
    bool isBackground = false;      // a background page shows behind pages that use it
    QString backgroundPage;         // id of the background page to show behind this one
    PageSetup setup;
    MapBackground map;
    QList<Layer> layers;

    QList<Node> nodes;
    QList<Link> links;
    QList<Group> groups;
    QList<Guide> guides;
    QList<Annotation> annotations;
    DocSettings settings;

    QJsonObject toJson() const;
    static Document fromJson(const QJsonObject &obj, QString *error = nullptr);

    bool save(const QString &path, QString *error = nullptr) const;
    static Document load(const QString &path, QString *error = nullptr);

    static QString newId();

    // One page as JSON without the file header (used inside "pages").
    QJsonObject pageToJson() const;
    static Document pageFromJson(const QJsonObject &obj);
};

// A whole file: one or more pages.
struct Drawing {
    QString title;
    QList<Document> pages;
    // Shapes from the user's own libraries, carried in the file (id, name, size,
    // ports, svg) so the drawing opens the same on another computer.
    QList<QJsonObject> stencils;

    QJsonObject toJson() const;
    // Reads both multi-page files and single-page (older) files.
    static Drawing fromJson(const QJsonObject &obj, QString *error = nullptr);
    bool save(const QString &path, QString *error = nullptr) const;
    static Drawing load(const QString &path, QString *error = nullptr);
};

// Values from a file or another program, brought back to a page of sane size:
// coordinates within a million units, sizes above zero, nothing infinite.
void boundGeometry(Document &doc);

// A label on a single line, for lists, titles and names: its lines joined by
// spaces. Labels without line breaks come back unchanged.
QString oneLine(const QString &label);

// Copies `from` over `to` in one go (a failure leaves the old `to` as it was).
// Nothing to do, and no error, when `from` does not exist.
bool copyFileOver(const QString &from, const QString &to, QString *error = nullptr);

} // namespace netd
