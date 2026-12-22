// SPDX-License-Identifier: GPL-3.0-or-later
#include "canvas/MapLayer.h"
#include "core/Geo.h"

#include <QCoreApplication>
#include <QBuffer>
#include <QDateTime>
#include <QDir>
#include <QEventLoop>
#include <QImageReader>
#include <QNetworkAccessManager>
#include <QNetworkDiskCache>
#include <QNetworkReply>
#include <QPainter>
#include <QSettings>
#include <QStandardPaths>
#include <QTimer>
#include <QUrl>
#include <cmath>

namespace netd {

namespace {
constexpr qint64 kStaleMs = 3000;        // a queued tile not seen on screen for this long is dropped
constexpr qint64 kRetryMs = 60000;       // wait before asking again for a tile that failed
constexpr int kMaxTilesPerPaint = 400;   // safety net against odd transforms
qint64 nowMs() { return QDateTime::currentMSecsSinceEpoch(); }
}

MapTiles &MapTiles::instance()
{
    static MapTiles *tiles = new MapTiles;   // lives as long as the app
    return *tiles;
}

MapTiles::MapTiles()
{
    m_memory.setMaxCost(96 * 1024);   // ~96 MB of decoded tiles
    QSettings s;
    m_online = s.value(QStringLiteral("map/online"), false).toBool();
    m_tileUrl = s.value(QStringLiteral("map/tileUrl"), defaultTileUrl()).toString();
    m_attribution = s.value(QStringLiteral("map/attribution"), defaultAttribution()).toString();
    m_searchUrl = s.value(QStringLiteral("map/searchUrl"), defaultSearchUrl()).toString();
}

QString MapTiles::defaultTileUrl() { return QStringLiteral("https://tile.openstreetmap.org/{z}/{x}/{y}.png"); }
QString MapTiles::defaultAttribution() { return QStringLiteral("© OpenStreetMap contributors"); }
QString MapTiles::defaultSearchUrl() { return QStringLiteral("https://nominatim.openstreetmap.org/search"); }

QByteArray MapTiles::userAgent()
{
    QString version = QCoreApplication::applicationVersion();
    if (version.isEmpty())
        version = QStringLiteral("0");
    return QStringLiteral("NetDraft/%1 (network diagram editor; Qt %2)").arg(version, QString::fromLatin1(qVersion())).toUtf8();
}

void MapTiles::setOnline(bool on)
{
    if (m_online == on)
        return;
    m_online = on;
    QSettings().setValue(QStringLiteral("map/online"), on);
    if (!on) {
        m_queue.clear();
        for (QNetworkReply *r : m_net ? m_net->findChildren<QNetworkReply *>() : QList<QNetworkReply *>())
            r->abort();
    }
    emit settingsChanged();
    emit tileReady();   // repaint: tiles appear, or stop being asked for
}

void MapTiles::setServer(const QString &tileUrl, const QString &attribution, const QString &searchUrl)
{
    const QString t = tileUrl.trimmed().isEmpty() ? defaultTileUrl() : tileUrl.trimmed();
    const QString a = attribution.trimmed().isEmpty() ? defaultAttribution() : attribution.trimmed();
    const QString q = searchUrl.trimmed().isEmpty() ? defaultSearchUrl() : searchUrl.trimmed();
    if (t == m_tileUrl && a == m_attribution && q == m_searchUrl)
        return;
    const bool newTiles = t != m_tileUrl;
    m_tileUrl = t;
    m_attribution = a;
    m_searchUrl = q;
    QSettings s;
    // Defaults are not written, so a future change of default reaches everyone.
    auto store = [&s](const char *key, const QString &v, const QString &def) {
        if (v == def) s.remove(QLatin1String(key)); else s.setValue(QLatin1String(key), v);
    };
    store("map/tileUrl", t, defaultTileUrl());
    store("map/attribution", a, defaultAttribution());
    store("map/searchUrl", q, defaultSearchUrl());
    if (newTiles) {
        m_memory.clear();
        m_queue.clear();
        m_failed.clear();
    }
    emit settingsChanged();
    emit tileReady();
}

QNetworkAccessManager *MapTiles::network()
{
    if (!m_net) {
        m_net = new QNetworkAccessManager(this);
        auto *cache = new QNetworkDiskCache(m_net);
        QString dir = QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
        if (dir.isEmpty())
            dir = QDir::tempPath() + QStringLiteral("/netdraft-cache");
        cache->setCacheDirectory(dir + QStringLiteral("/maptiles"));
        cache->setMaximumCacheSize(250LL * 1024 * 1024);
        m_net->setCache(cache);
    }
    return m_net;
}

QNetworkRequest MapTiles::request(const QUrl &url) const
{
    QNetworkRequest req(url);
    req.setHeader(QNetworkRequest::UserAgentHeader, userAgent());
    // Normal HTTP caching: fresh tiles come from disk, stale ones are
    // revalidated (If-None-Match / If-Modified-Since). No "no-cache" header.
    req.setAttribute(QNetworkRequest::CacheLoadControlAttribute, QNetworkRequest::PreferNetwork);
    req.setAttribute(QNetworkRequest::CacheSaveControlAttribute, true);
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setTransferTimeout(20000);
    return req;
}

QUrl MapTiles::urlFor(const Key &k) const
{
    QString u = m_tileUrl;
    u.replace(QLatin1String("{z}"), QString::number(k.z));
    u.replace(QLatin1String("{x}"), QString::number(k.x));
    u.replace(QLatin1String("{y}"), QString::number(k.y));
    const QUrl url(u);
    if (!url.isValid() || (url.scheme() != QLatin1String("https") && url.scheme() != QLatin1String("http")))
        return {};
    return url;
}

// --- geometry -------------------------------------------------------------------

QPointF MapTiles::scenePos(const MapBackground &map, double lat, double lon)
{
    return geo::worldPixel(lat, lon, map.zoom) - geo::worldPixel(map.lat, map.lon, map.zoom) + map.anchor;
}

void MapTiles::latLonAt(const MapBackground &map, const QPointF &scene, double *lat, double *lon)
{
    geo::latLonAt(scene - map.anchor + geo::worldPixel(map.lat, map.lon, map.zoom), map.zoom, lat, lon);
}

int MapTiles::tileZoom(const MapBackground &map, qreal scale, bool forPrint)
{
    int step = int(std::lround(std::log2(std::max(scale, 1e-6))));
    // Printers and exports draw at high resolution: one level finer at most,
    // so a printout does not ask the server for many tiles.
    step = std::clamp(step, -8, forPrint ? 1 : 4);
    return std::clamp(map.zoom + step, 0, kMaxZoom);
}

QList<MapTiles::Key> MapTiles::visibleTiles(const QRectF &rect, const MapBackground &map, int tz) const
{
    QList<Key> keys;
    const double f = std::pow(2.0, tz - map.zoom);      // tile-level pixels per scene unit
    const QPointF origin = geo::worldPixel(map.lat, map.lon, map.zoom) - map.anchor;
    const QRectF world((rect.topLeft() + origin) * f, (rect.bottomRight() + origin) * f);
    const int n = 1 << tz;
    // Counted as doubles: far-away coordinates do not fit an int.
    const double left = std::floor(world.left() / geo::kTileSize), right = std::floor(world.right() / geo::kTileSize);
    const double top = std::max(0.0, std::floor(world.top() / geo::kTileSize));
    const double bottom = std::min(n - 1.0, std::floor(world.bottom() / geo::kTileSize));
    constexpr double kFar = 1e9;
    if (!(left >= -kFar && right <= kFar && left <= right && top <= bottom)   // also false for NaN
        || (right - left + 1) * (bottom - top + 1) > kMaxTilesPerPaint)
        return keys;
    const int x0 = int(left), x1 = int(right), y0 = int(top), y1 = int(bottom);
    for (int y = y0; y <= y1; ++y)
        for (int x = x0; x <= x1; ++x)
            keys.append({tz, x, y});   // x is unwrapped: the world repeats east and west
    return keys;
}

// --- drawing --------------------------------------------------------------------

void MapTiles::paint(QPainter *p, const QRectF &rect, const MapBackground &map, qreal scale, bool request)
{
    if (!map.enabled)
        return;
    const int tz = tileZoom(map, scale, !request);
    const double f = std::pow(2.0, tz - map.zoom);
    const QPointF origin = geo::worldPixel(map.lat, map.lon, map.zoom) - map.anchor;
    const int n = 1 << tz;
    const qreal side = geo::kTileSize / f;    // tile size in scene units
    p->save();
    p->setOpacity(p->opacity() * map.opacity);
    p->setRenderHint(QPainter::SmoothPixmapTransform);
    for (const Key &k : visibleTiles(rect, map, tz)) {
        const QRectF target(k.x * side - origin.x(), k.y * side - origin.y(), side, side);
        // Slightly larger so neighbouring tiles leave no hairline gaps.
        const QRectF drawn = target.adjusted(0, 0, 0.5 / std::max(scale, 0.01), 0.5 / std::max(scale, 0.01));
        Key wrapped{k.z, ((k.x % n) + n) % n, k.y};
        if (QImage *img = m_memory.object(cacheKey(wrapped))) {
            p->drawImage(drawn, *img);
            continue;
        }
        if (request && m_online)
            want(wrapped);
        // Meanwhile: the matching part of a coarser tile, if one is in memory.
        for (int up = 1; up <= 6 && wrapped.z - up >= 0; ++up) {
            const int d = 1 << up;
            const Key parent{wrapped.z - up, wrapped.x / d, wrapped.y / d};
            if (QImage *img = m_memory.object(cacheKey(parent))) {
                const qreal part = qreal(geo::kTileSize) / d;
                const QRectF src((wrapped.x % d) * part, (wrapped.y % d) * part, part, part);
                p->drawImage(drawn, *img, src);
                break;
            }
        }
    }
    p->restore();
    if (request && m_online)
        pump();
}

bool MapTiles::fetchAndWait(const QRectF &rect, const MapBackground &map, qreal scale, int msec)
{
    if (!map.enabled || !m_online)
        return false;
    const int tz = tileZoom(map, scale, true);
    const int n = 1 << tz;
    QList<Key> keys;
    for (const Key &k : visibleTiles(rect, map, tz)) {
        const Key w{k.z, ((k.x % n) + n) % n, k.y};
        if (!keys.contains(w))
            keys.append(w);
    }
    auto missing = [&] {
        int count = 0;
        for (const Key &k : std::as_const(keys))
            if (!m_memory.contains(cacheKey(k)) && !m_failed.contains(k)) {
                want(k);   // keeps it fresh in the queue while we wait
                ++count;
            }
        return count;
    };
    if (missing() == 0)
        return true;
    QEventLoop loop;
    QTimer timeout;
    timeout.setSingleShot(true);
    connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
    connect(this, &MapTiles::tileReady, &loop, [&] { if (missing() == 0) loop.quit(); });
    timeout.start(msec);
    pump();
    loop.exec(QEventLoop::ExcludeUserInputEvents);
    return missing() == 0;
}

// --- downloading ----------------------------------------------------------------

void MapTiles::want(const Key &k)
{
    if (m_inFlight.contains(k))
        return;
    const auto failed = m_failed.constFind(k);
    if (failed != m_failed.cend()) {
        if (nowMs() - failed.value() < kRetryMs)
            return;
        m_failed.erase(failed);
    }
    m_queue.insert(k, nowMs());
    QTimer::singleShot(0, this, &MapTiles::pump);
}

void MapTiles::pump()
{
    if (!m_online) {
        m_queue.clear();
        return;
    }
    const qint64 now = nowMs();
    while (m_inFlight.size() < kParallel && !m_queue.isEmpty()) {
        // The most recently wanted tile first (what is on screen now); tiles
        // that scrolled away long ago are forgotten, never fetched ahead.
        auto best = m_queue.end();
        for (auto it = m_queue.begin(); it != m_queue.end();) {
            if (now - it.value() > kStaleMs) {
                it = m_queue.erase(it);
                continue;
            }
            if (best == m_queue.end() || it.value() > best.value())
                best = it;
            ++it;
        }
        if (best == m_queue.end())
            break;
        const Key k = best.key();
        m_queue.erase(best);
        const QUrl url = urlFor(k);
        if (url.isEmpty()) {
            m_failed.insert(k, now);
            continue;
        }
        m_inFlight.insert(k);
        QNetworkReply *reply = network()->get(request(url));
        connect(reply, &QNetworkReply::finished, this, [this, reply, k] { finished(reply, k); });
    }
}

void MapTiles::finished(QNetworkReply *reply, const Key &k)
{
    reply->deleteLater();
    m_inFlight.remove(k);
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    QImage img;
    if (reply->error() == QNetworkReply::NoError && (status == 0 || status == 200 || status == 304)) {
        QByteArray data = reply->read(8 * 1024 * 1024);
        QBuffer buf(&data);
        QImageReader reader(&buf);
        const QSize size = reader.size();   // a tile is 256 or 512 pixels: no huge pictures
        if (size.width() <= 2048 && size.height() <= 2048)
            img = reader.read();
    }
    if (img.isNull()) {
        if (reply->error() != QNetworkReply::OperationCanceledError)
            m_failed.insert(k, nowMs());
    } else {
        img = img.convertToFormat(QImage::Format_ARGB32_Premultiplied);
        m_memory.insert(cacheKey(k), new QImage(img), int(img.sizeInBytes() / 1024) + 1);
    }
    emit tileReady();
    pump();
}

} // namespace netd
