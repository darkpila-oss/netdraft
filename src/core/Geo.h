// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QPointF>
#include <QString>

// Geography helpers for the map background: Web Mercator ("slippy map")
// pixel maths, as used by OpenStreetMap tiles, and reading coordinates typed
// by the user.
namespace netd::geo {

constexpr int kTileSize = 256;
constexpr double kMaxLatitude = 85.0511287798;   // Web Mercator stops here

// Pixel position of a point in the whole-world image at `zoom`
// (256 * 2^zoom pixels wide, x to the east, y to the south).
QPointF worldPixel(double lat, double lon, double zoom);
// The opposite: latitude (x) and longitude (y) are returned as lat, lon.
void latLonAt(const QPointF &px, double zoom, double *lat, double *lon);

// Reads "45.4642, 9.1900", "45.4642 9.19", "45,4642; 9,19", "45.46N 9.19E",
// "45°27'51\"N 9°11'24\"E" and geo: URIs. Latitude first. False if the text
// is not a pair of coordinates (then it is probably a place name).
bool parseLatLon(const QString &text, double *lat, double *lon);

// "45.464200, 9.190000" (dot decimals, as maps and GPS expect).
QString formatLatLon(double lat, double lon);

// A zoom level that shows a box of degrees (south, north, west, east) in about
// `pixels` pixels; clamped to 1..maxZoom.
int zoomForBox(double south, double north, double west, double east, double pixels, int maxZoom = 18);

} // namespace netd::geo
