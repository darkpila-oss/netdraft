// SPDX-License-Identifier: GPL-3.0-or-later
#include "app/MapDialog.h"
#include "app/Language.h"
#include "canvas/MapLayer.h"
#include "core/Geo.h"

#include <QCheckBox>
#include <QDateTime>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QPushButton>
#include <QSlider>
#include <QSpinBox>
#include <QTimer>
#include <QUrlQuery>
#include <QVBoxLayout>

namespace netd {

namespace {
// Nominatim's usage policy: at most one search per second, no search-as-you-type.
qint64 g_lastSearch = 0;
constexpr qint64 kSearchGapMs = 1100;
}

MapDialog::MapDialog(const MapBackground &map, const QPointF &viewCentre, QWidget *parent)
    : QDialog(parent), m_initial(map), m_viewCentre(viewCentre), m_lat(map.lat), m_lon(map.lon), m_place(map.place)
{
    setWindowTitle(tr("Map Background"));
    auto *vl = new QVBoxLayout(this);

    m_enabled = new QCheckBox(tr("Show an OpenStreetMap map under this page"), this);
    m_enabled->setChecked(map.enabled || !map.isSet());
    vl->addWidget(m_enabled);

    auto *where = new QGroupBox(tr("Place"), this);
    auto *wl = new QVBoxLayout(where);
    auto *row = new QHBoxLayout;
    m_query = new QLineEdit(where);
    m_query->setPlaceholderText(tr("Town, address or coordinates (45.4642, 9.1900)"));
    m_query->setClearButtonEnabled(true);
    m_searchButton = new QPushButton(tr("Search"), where);
    row->addWidget(m_query, 1);
    row->addWidget(m_searchButton);
    wl->addLayout(row);
    m_results = new QListWidget(where);
    m_results->setVisible(false);
    m_results->setMinimumHeight(110);
    wl->addWidget(m_results);
    m_status = new QLabel(where);
    m_status->setTextFormat(Qt::PlainText);
    m_status->setWordWrap(true);
    m_status->setVisible(false);
    wl->addWidget(m_status);
    auto *form = new QFormLayout;
    m_coords = new QLineEdit(where);
    m_coords->setPlaceholderText(tr("latitude, longitude"));
    form->addRow(tr("Coordinates:"), m_coords);
    m_zoom = new QSpinBox(where);
    m_zoom->setRange(1, 19);
    m_zoom->setValue(map.zoom);
    m_zoom->setToolTip(tr("Map scale at 100% view zoom: 3 shows a continent, 12 a town, 17 a street"));
    form->addRow(tr("Map zoom level:"), m_zoom);
    m_opacity = new QSlider(Qt::Horizontal, where);
    m_opacity->setRange(10, 100);
    m_opacity->setValue(qRound(map.opacity * 100));
    m_opacity->setToolTip(tr("Lower values fade the map so the network stands out"));
    form->addRow(tr("Map strength:"), m_opacity);
    wl->addLayout(form);
    auto *hint = new QLabel(tr("A new place is put at the centre of the current view. The map scales with the view zoom."), where);
    hint->setWordWrap(true);
    hint->setStyleSheet(QStringLiteral("color: palette(mid);"));
    wl->addWidget(hint);
    vl->addWidget(where);
    if (map.isSet())
        setCoordinates(map.lat, map.lon);

    m_server = new QGroupBox(tr("Map server (advanced)"), this);
    m_server->setCheckable(true);
    m_server->setChecked(false);
    auto *sv = new QVBoxLayout(m_server);
    auto *serverBody = new QWidget(m_server);
    auto *sf = new QFormLayout(serverBody);
    sf->setContentsMargins(0, 0, 0, 0);
    MapTiles &tiles = MapTiles::instance();
    m_tileUrl = new QLineEdit(tiles.tileUrl(), serverBody);
    m_tileUrl->setToolTip(tr("Address of the map tiles, with {z}, {x} and {y}"));
    m_attribution = new QLineEdit(tiles.attribution(), serverBody);
    m_attribution->setToolTip(tr("Credit shown on the map and on every printout, as the server's licence asks"));
    m_searchUrl = new QLineEdit(tiles.searchUrl(), serverBody);
    m_searchUrl->setToolTip(tr("A Nominatim-compatible search service"));
    sf->addRow(tr("Tiles:"), m_tileUrl);
    sf->addRow(tr("Attribution:"), m_attribution);
    sf->addRow(tr("Place search:"), m_searchUrl);
    auto *defaults = new QPushButton(tr("Restore Defaults"), serverBody);
    sf->addRow(QString(), defaults);
    sv->addWidget(serverBody);
    serverBody->setVisible(false);
    connect(m_server, &QGroupBox::toggled, serverBody, &QWidget::setVisible);
    connect(defaults, &QPushButton::clicked, this, &MapDialog::restoreDefaults);
    vl->addWidget(m_server);

    auto *policy = new QLabel(
        tr("Map tiles are downloaded only while a map is shown, and kept in a cache on this computer. "
           "Map data © <a href=\"https://www.openstreetmap.org/copyright\">OpenStreetMap contributors</a>. "
           "OpenStreetMap's servers are run by volunteers: please use them with care."),
        this);
    policy->setWordWrap(true);
    policy->setOpenExternalLinks(true);
    policy->setStyleSheet(QStringLiteral("color: palette(mid);"));
    vl->addWidget(policy);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    vl->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, this, &MapDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    connect(m_searchButton, &QPushButton::clicked, this, &MapDialog::search);
    connect(m_query, &QLineEdit::returnPressed, this, &MapDialog::search);
    connect(m_results, &QListWidget::currentRowChanged, this, &MapDialog::pickResult);
    // Enter in the search box searches; it must not close the dialog.
    buttons->button(QDialogButtonBox::Ok)->setAutoDefault(false);
    buttons->button(QDialogButtonBox::Ok)->setDefault(false);
    m_searchButton->setAutoDefault(false);
    resize(520, sizeHint().height());
    m_query->setFocus();
}

MapDialog::~MapDialog()
{
    if (m_reply) {
        m_reply->disconnect(this);
        m_reply->abort();
        m_reply->deleteLater();   // its finished() handler, which does it, is disconnected
    }
}

void MapDialog::setCoordinates(double lat, double lon)
{
    m_lat = lat;
    m_lon = lon;
    m_coords->setText(geo::formatLatLon(lat, lon));
}

void MapDialog::restoreDefaults()
{
    m_tileUrl->setText(MapTiles::defaultTileUrl());
    m_attribution->setText(MapTiles::defaultAttribution());
    m_searchUrl->setText(MapTiles::defaultSearchUrl());
}

void MapDialog::search()
{
    const QString text = m_query->text().trimmed();
    if (text.isEmpty())
        return;
    double lat = 0, lon = 0;
    if (geo::parseLatLon(text, &lat, &lon)) {
        // Coordinates need no search.
        m_results->clear();
        m_results->setVisible(false);
        setCoordinates(lat, lon);
        m_place.clear();
        m_status->setText(tr("Coordinates: %1").arg(geo::formatLatLon(lat, lon)));
        m_status->setVisible(true);
        return;
    }
    if (m_reply)
        return;
    const qint64 wait = g_lastSearch + kSearchGapMs - QDateTime::currentMSecsSinceEpoch();
    if (wait > 0) {
        QTimer::singleShot(int(wait), this, &MapDialog::search);
        return;
    }
    QString base = m_server->isChecked() ? m_searchUrl->text().trimmed() : MapTiles::instance().searchUrl();
    QUrl url(base.isEmpty() ? MapTiles::defaultSearchUrl() : base);
    if (!url.isValid() || (url.scheme() != QLatin1String("https") && url.scheme() != QLatin1String("http"))) {
        m_status->setText(tr("The place search address is not valid."));
        m_status->setVisible(true);
        return;
    }
    QUrlQuery q(url);
    q.addQueryItem(QStringLiteral("q"), text);
    q.addQueryItem(QStringLiteral("format"), QStringLiteral("jsonv2"));
    q.addQueryItem(QStringLiteral("limit"), QStringLiteral("10"));
    q.addQueryItem(QStringLiteral("accept-language"), currentLanguage());
    url.setQuery(q);
    g_lastSearch = QDateTime::currentMSecsSinceEpoch();
    QNetworkRequest req = MapTiles::instance().request(url);
    req.setRawHeader("Accept", "application/json");
    m_reply = MapTiles::instance().network()->get(req);
    m_searchButton->setEnabled(false);
    m_status->setText(tr("Searching…"));
    m_status->setVisible(true);
    QNetworkReply *reply = m_reply;
    connect(reply, &QNetworkReply::finished, this, [this, reply] { searchFinished(reply); });
}

void MapDialog::searchFinished(QNetworkReply *reply)
{
    reply->deleteLater();
    m_reply = nullptr;
    m_searchButton->setEnabled(true);
    m_results->clear();
    if (reply->error() != QNetworkReply::NoError) {
        m_results->setVisible(false);
        m_status->setText(tr("The search failed: %1").arg(reply->errorString()));
        return;
    }
    const QJsonArray arr = QJsonDocument::fromJson(reply->read(4 * 1024 * 1024)).array();
    m_results->blockSignals(true);
    for (const QJsonValue &v : arr) {
        const QJsonObject o = v.toObject();
        bool okLat = false, okLon = false;
        const double lat = o.value("lat").toString().toDouble(&okLat);
        const double lon = o.value("lon").toString().toDouble(&okLon);
        if (!okLat || !okLon)
            continue;
        int zoom = 14;
        const QJsonArray bb = o.value("boundingbox").toArray();
        if (bb.size() == 4)
            zoom = geo::zoomForBox(bb[0].toString().toDouble(), bb[1].toString().toDouble(),
                                   bb[2].toString().toDouble(), bb[3].toString().toDouble(), 700, 17);
        auto *item = new QListWidgetItem(o.value("display_name").toString().left(300), m_results);
        item->setData(Qt::UserRole, lat);
        item->setData(Qt::UserRole + 1, lon);
        item->setData(Qt::UserRole + 2, zoom);
    }
    m_results->blockSignals(false);
    m_results->setVisible(m_results->count() > 0);
    if (m_results->count() == 0) {
        m_status->setText(tr("Nothing found. Try another name, or type the coordinates."));
    } else {
        m_status->setText(tr("Pick the right place. Search results © OpenStreetMap contributors (Nominatim)."));
        m_results->setCurrentRow(0);
    }
}

void MapDialog::pickResult(int row)
{
    QListWidgetItem *item = m_results->item(row);
    if (!item)
        return;
    setCoordinates(item->data(Qt::UserRole).toDouble(), item->data(Qt::UserRole + 1).toDouble());
    m_zoom->setValue(item->data(Qt::UserRole + 2).toInt());
    m_place = item->text();
}

void MapDialog::accept()
{
    double lat = 0, lon = 0;
    const QString typed = m_coords->text().trimmed();
    if (typed.isEmpty() && m_enabled->isChecked()) {
        QMessageBox::information(this, windowTitle(), tr("Search for a place or type its coordinates first."));
        return;
    }
    if (!typed.isEmpty()) {
        if (!geo::parseLatLon(typed, &lat, &lon)) {
            QMessageBox::warning(this, windowTitle(),
                                 tr("These are not valid coordinates. Write latitude and longitude, e.g. 45.4642, 9.1900."));
            return;
        }
        if (geo::formatLatLon(lat, lon) != geo::formatLatLon(m_lat, m_lon))
            m_place.clear();   // typed by hand: the searched name no longer fits
        m_lat = lat;
        m_lon = lon;
    }
    if (m_server->isChecked()) {
        const QString t = m_tileUrl->text().trimmed();
        if (!t.isEmpty() && (!t.contains(QLatin1String("{z}")) || !t.contains(QLatin1String("{x}"))
                             || !t.contains(QLatin1String("{y}")) || !(t.startsWith(QLatin1String("https://"))
                                                                     || t.startsWith(QLatin1String("http://"))))) {
            QMessageBox::warning(this, windowTitle(),
                                 tr("The tile address must start with https:// and contain {z}, {x} and {y}."));
            return;
        }
        MapTiles::instance().setServer(t, m_attribution->text(), m_searchUrl->text());
    }
    QDialog::accept();
}

MapBackground MapDialog::result() const
{
    MapBackground m = m_initial;
    m.enabled = m_enabled->isChecked();
    m.lat = std::clamp(m_lat, -geo::kMaxLatitude, geo::kMaxLatitude);
    m.lon = m_lon;
    m.zoom = m_zoom->value();
    m.opacity = m_opacity->value() / 100.0;
    m.place = m_place;
    // A new place goes to the centre of the view; the same place stays where it was.
    if (!m_initial.isSet() || geo::formatLatLon(m.lat, m.lon) != geo::formatLatLon(m_initial.lat, m_initial.lon))
        m.anchor = m_viewCentre;
    return m;
}

} // namespace netd
