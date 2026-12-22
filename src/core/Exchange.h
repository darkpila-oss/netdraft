// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/Document.h"

#include <QByteArray>
#include <QList>
#include <QMap>
#include <QPointF>
#include <QSizeF>
#include <QString>
#include <functional>

// Exchange with other tools: notes as Markdown/text, draw.io (both ways),
// Visio .vsdx, containerlab, GNS3 and NetBox. All GUI-free: the shape
// pictures come in through ShapeLookup.

namespace netd {

// What an exporter needs to know about a stencil.
struct ShapeInfo {
    QString name;            // "Router", "Catalyst 9300"…
    QString group;           // library group
    QByteArray svg;          // picture (may be empty)
    QByteArray png;          // raster picture, for formats without SVG (may be empty)
    QList<QPointF> ports;    // connection points, 0..1 of the shape
};
using ShapeLookup = std::function<ShapeInfo(const QString &stencilId)>;

// Broad kind of device, from its stencil id, shape name and vendor/model.
enum class DeviceClass { Cloud, Firewall, Router, Switch, AccessPoint, Server, Host, Other };
DeviceClass deviceClass(const Node &n, const ShapeInfo &shape = {});
QString deviceClassName(DeviceClass c);   // "Router", "Switch"… (English, used as NetBox role)

// --- Notes --------------------------------------------------------------------------
// One Markdown document: a section per page, device/link and note.
QString notesMarkdown(const Drawing &d);
// One file per note: relative path ("Page/Device - Title.txt") → content.
QMap<QString, QByteArray> notesFiles(const Drawing &d);
// File-name safe text.
QString safeFileName(QString s);

// --- draw.io / diagrams.net ------------------------------------------------------
// An uncompressed .drawio file: one diagram per page, layers, shapes as
// embedded pictures, connectors on the same ports, text and containers.
// Everything NetDraft keeps (fields, notes, files, relations) travels in a
// "netdraft" attribute, so a file that goes to draw.io and back loses nothing.
QByteArray exportDrawio(const Drawing &d, const ShapeLookup &shapes);
// Reads .drawio/.xml files (compressed or not). Vertices with network
// pictures or names become devices (stencilFor picks the shape from their
// style and label), the rest text and containers; edges between devices
// become links.
Drawing importDrawio(const QByteArray &data, const std::function<QString(const QString &styleAndLabel)> &stencilFor,
                     QString *error = nullptr);

// --- Visio ---------------------------------------------------------------------------
// A .vsdx package: one page per page, devices as pictures with their fields
// as Shape Data, links as glued connectors, text boxes and containers.
QByteArray exportVsdx(const Drawing &d, const ShapeLookup &shapes, QString *error = nullptr);

// --- Labs ------------------------------------------------------------------------------
// containerlab topology (YAML). Kinds are guessed from the vendor; images are
// placeholders to review. Interfaces are numbered eth1, eth2… per node, with
// the drawing's interface names as comments.
QString exportContainerlab(const Drawing &d, const ShapeLookup &shapes, const QString &labName);
// A GNS3 project (.gns3, JSON): switches as Ethernet switches, the Internet
// as a NAT node, hosts as VPCS, everything else as QEMU nodes to give an image.
QByteArray exportGns3(const Drawing &d, const ShapeLookup &shapes, const QString &projectName);

// --- NetBox ----------------------------------------------------------------------------
// CSV files for NetBox bulk import, in import order: sites, manufacturers,
// roles, device types, devices, interfaces, IP addresses, cables.
// Returns file name → rows (header first).
QList<std::pair<QString, QList<QStringList>>> exportNetbox(const Drawing &d, const ShapeLookup &shapes,
                                                          const QString &siteName);

} // namespace netd
