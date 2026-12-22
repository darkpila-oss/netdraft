// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/Geo.h"

#include <QRegularExpression>
#include <QStringList>
#include <algorithm>
#include <cmath>

namespace netd::geo {

constexpr double kPi = 3.14159265358979323846;

QPointF worldPixel(double lat, double lon, double zoom)
{
    const double size = kTileSize * std::pow(2.0, zoom);
    lat = std::clamp(lat, -kMaxLatitude, kMaxLatitude);
    const double phi = lat * kPi / 180.0;
    const double x = (lon + 180.0) / 360.0 * size;
    const double y = (1.0 - std::log(std::tan(phi) + 1.0 / std::cos(phi)) / kPi) / 2.0 * size;
    return {x, y};
}

void latLonAt(const QPointF &px, double zoom, double *lat, double *lon)
{
    const double size = kTileSize * std::pow(2.0, zoom);
    const double n = kPi - 2.0 * kPi * px.y() / size;
    *lat = 180.0 / kPi * std::atan(std::sinh(n));
    *lon = px.x() / size * 360.0 - 180.0;
}

// One coordinate: decimal degrees, or degrees/minutes/seconds, with an
// optional hemisphere letter (N S E W, also Italian O for ovest).
static bool parseOne(QString s, bool latitude, double *out)
{
    s = s.trimmed().toUpper();
    if (s.isEmpty())
        return false;
    int sign = 1;
    const QChar last = s.back();
    const QString hemis = latitude ? QStringLiteral("NS") : QStringLiteral("EWO");
    if (QStringLiteral("NSEWO").contains(last)) {
        if (!hemis.contains(last))
            return false;   // "E" on a latitude: wrong order
        if (last == 'S' || last == 'W' || last == 'O')
            sign = -1;
        s.chop(1);
    } else if (QStringLiteral("NSEWO").contains(s.front())) {
        const QChar first = s.front();
        if (!hemis.contains(first))
            return false;
        if (first == 'S' || first == 'W' || first == 'O')
            sign = -1;
        s.remove(0, 1);
    }
    s = s.trimmed();
    s.replace(QChar(','), QChar('.'));
    // Degrees, minutes, seconds separated by symbols or spaces.
    static const QRegularExpression parts(
        QStringLiteral("^([+-]?\\d+(?:\\.\\d+)?)\\s*(?:°|º|D|\\s)?\\s*(?:(\\d+(?:\\.\\d+)?)\\s*(?:'|′|M)?\\s*"
                       "(?:(\\d+(?:\\.\\d+)?)\\s*(?:\"|″|''|S)?)?)?$"));
    const QRegularExpressionMatch m = parts.match(s);
    if (!m.hasMatch())
        return false;
    double v = m.captured(1).toDouble();
    const bool negative = m.captured(1).startsWith('-');
    double extra = 0;
    if (m.hasCaptured(2) && !m.captured(2).isEmpty()) {
        const double min = m.captured(2).toDouble();
        if (min >= 60)
            return false;
        extra += min / 60.0;
    }
    if (m.hasCaptured(3) && !m.captured(3).isEmpty()) {
        const double sec = m.captured(3).toDouble();
        if (sec >= 60)
            return false;
        extra += sec / 3600.0;
    }
    v = negative ? v - extra : v + extra;
    if (!negative)   // "-45 S" is 45 south, not north
        v *= sign;
    if (latitude ? std::abs(v) > 90 : std::abs(v) > 180)
        return false;
    *out = v;
    return true;
}

bool parseLatLon(const QString &input, double *lat, double *lon)
{
    QString text = input.trimmed();
    if (text.startsWith(QLatin1String("geo:"), Qt::CaseInsensitive))
        text = text.mid(4).section(QChar(';'), 0, 0).section(QChar('?'), 0, 0);
    if (text.isEmpty())
        return false;
    QStringList halves;
    // Clear separators first: ";" or "," followed by a space, or a "/".
    static const QRegularExpression strong(QStringLiteral("\\s*;\\s*|\\s*/\\s*|,\\s+"));
    halves = text.split(strong, Qt::SkipEmptyParts);
    if (halves.size() != 2) {
        // "45.46,9.19" (no space): split on the comma when the decimals use dots.
        if (text.count(QChar(',')) == 1 && !text.contains(QChar(' ')))
            halves = text.split(QChar(','));
        // "45.46N 9.19E" or "45.4642 9.19": split after the hemisphere
        // letter, or on the one space.
        else {
            static const QRegularExpression afterHemi(QStringLiteral("(?<=[NSns])\\s+"));
            halves = text.split(afterHemi, Qt::SkipEmptyParts);
            if (halves.size() != 2) {
                const QStringList words = text.split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts);
                if (words.size() == 2)
                    halves = words;
            }
        }
    }
    if (halves.size() != 2)
        return false;
    double a = 0, b = 0;
    if (!parseOne(halves[0], true, &a) || !parseOne(halves[1], false, &b))
        return false;
    *lat = a;
    *lon = b;
    return true;
}

QString formatLatLon(double lat, double lon)
{
    return QStringLiteral("%1, %2").arg(lat, 0, 'f', 6).arg(lon, 0, 'f', 6);
}

int zoomForBox(double south, double north, double west, double east, double pixels, int maxZoom)
{
    for (int z = maxZoom; z > 1; --z) {
        const QPointF a = worldPixel(north, west, z), b = worldPixel(south, east, z);
        if (std::abs(b.x() - a.x()) <= pixels && std::abs(b.y() - a.y()) <= pixels)
            return z;
    }
    return 1;
}

} // namespace netd::geo
