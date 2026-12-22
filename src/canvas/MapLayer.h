// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/Document.h"

#include <QCache>
#include <QDateTime>
#include <QHash>
#include <QImage>
#include <QNetworkRequest>
#include <QObject>
#include <QRectF>
#include <QSet>

class QNetworkAccessManager;
class QNetworkReply;
class QPainter;

namespace netd {

// Downloads, caches and draws OpenStreetMap-style raster tiles for the map
// background of a page.
//
// Usage policy of tile.openstreetmap.org (and most other servers): a proper
// User-Agent naming the app, no Referer, tiles cached (on disk, as the server
// allows, for at least 7 days), no bulk or offline downloads, visible
// attribution. So: only tiles the user is looking at are requested, at most two
// at a time; tiles that left the screen before their turn are dropped from the
// queue; nothing is downloaded until the user turns online maps on.
class MapTiles : public QObject {
    Q_OBJECT
public:
    static MapTiles &instance();

    static QString defaultTileUrl();       // https://tile.openstreetmap.org/{z}/{x}/{y}.png
    static QString defaultAttribution();   // © OpenStreetMap contributors
    static QString defaultSearchUrl();     // Nominatim search endpoint
    static QByteArray userAgent();         // "NetDraft/<version> (...)"
    static constexpr int kMaxZoom = 19;

    // Settings (QSettings "map/..."), shared by every page and window.
    bool online() const { return m_online; }
    void setOnline(bool on);
    QString tileUrl() const { return m_tileUrl; }
    QString attribution() const { return m_attribution; }
    QString searchUrl() const { return m_searchUrl; }
    void setServer(const QString &tileUrl, const QString &attribution, const QString &searchUrl);

    // Draws the map of `map` over `rect` (scene units). `scale` is the size of
    // one scene unit on the device (the view zoom). Missing tiles are asked for
    // (when online and `request` is true) and drawn meanwhile from a coarser
    // tile already in memory.
    void paint(QPainter *p, const QRectF &rect, const MapBackground &map, qreal scale, bool request = true);
    // Fetches the tiles that paint() needs for `rect` and waits for them, at
    // most `msec` (for printing and export). Returns true if all arrived.
    bool fetchAndWait(const QRectF &rect, const MapBackground &map, qreal scale, int msec);

    // Scene point of a geographic position, and the opposite.
    static QPointF scenePos(const MapBackground &map, double lat, double lon);
    static void latLonAt(const MapBackground &map, const QPointF &scene, double *lat, double *lon);
    // Tile zoom used for drawing at `scale`.
    static int tileZoom(const MapBackground &map, qreal scale, bool forPrint = false);

    // Network manager with the app's User-Agent, for the place search too.
    QNetworkAccessManager *network();
    // A request to a map server: User-Agent set, no Referer, disk cache preferred.
    QNetworkRequest request(const QUrl &url) const;

signals:
    void tileReady();
    void settingsChanged();

private:
    MapTiles();
    struct Key {
        int z, x, y;
        bool operator==(const Key &o) const { return z == o.z && x == o.x && y == o.y; }
    };
    friend size_t qHash(const Key &k, size_t seed) { return qHashMulti(seed, k.z, k.x, k.y); }
    static QString cacheKey(const Key &k) { return QStringLiteral("%1/%2/%3").arg(k.z).arg(k.x).arg(k.y); }
    QList<Key> visibleTiles(const QRectF &rect, const MapBackground &map, int tz) const;
    void want(const Key &k);
    void pump();
    void finished(QNetworkReply *reply, const Key &k);
    QUrl urlFor(const Key &k) const;

    QNetworkAccessManager *m_net = nullptr;
    QCache<QString, QImage> m_memory;      // decoded tiles, cost in KiB
    QHash<Key, qint64> m_queue;             // wanted tile -> last time it was on screen (ms)
    QSet<Key> m_inFlight;
    QHash<Key, qint64> m_failed;            // tile -> time of the failure (retry later)
    bool m_online = false;
    QString m_tileUrl, m_attribution, m_searchUrl;
    static constexpr int kParallel = 2;
};

} // namespace netd
