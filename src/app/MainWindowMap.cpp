// SPDX-License-Identifier: GPL-3.0-or-later
// The OpenStreetMap map under a page: Page ▸ Map Background and View ▸ Online Maps.
#include "app/MainWindow.h"
#include "app/MapDialog.h"
#include "canvas/Commands.h"
#include "canvas/DiagramScene.h"
#include "canvas/DiagramView.h"
#include "canvas/MapLayer.h"

#include <QAction>
#include <QHBoxLayout>
#include <QLabel>
#include <QSlider>
#include <QToolButton>
#include <QUndoStack>
#include <QMenu>
#include <QMenuBar>
#include <QFrame>
#include <QMessageBox>
#include <QStatusBar>
#include <cmath>

namespace netd {

void MainWindow::buildMapMenu(QMenu *page)
{
    QAction *map = page->addAction(tr("&Map Background…"));
    map->setToolTip(tr("Show an OpenStreetMap map under this page, found by place name or coordinates"));
    connect(map, &QAction::triggered, this, [this] { mapBackground(); });

    // View ▸ Online Maps: the one switch for map downloads, for every drawing.
    QMenu *view = menuBar()->actions().value(3)->menu();
    m_onlineMapsAct = view->addAction(tr("Online &Maps"));
    m_onlineMapsAct->setCheckable(true);
    m_onlineMapsAct->setChecked(MapTiles::instance().online());
    m_onlineMapsAct->setToolTip(tr("Download map tiles for pages with a map background (needs an internet connection)"));
    connect(m_onlineMapsAct, &QAction::toggled, this, [](bool on) { MapTiles::instance().setOnline(on); });
    connect(&MapTiles::instance(), &MapTiles::settingsChanged, this, [this] {
        if (m_onlineMapsAct->isChecked() != MapTiles::instance().online()) {
            const QSignalBlocker block(m_onlineMapsAct);
            m_onlineMapsAct->setChecked(MapTiles::instance().online());
        }
        updateMapAttribution();
    });
    buildMapBar();
}

// --- The map bar: zoom and strength of the map, adjusted by eye on the page ------

void MainWindow::buildMapBar()
{
    m_mapBar = new QFrame;
    m_mapBar->setObjectName(QStringLiteral("mapBar"));
    m_mapBar->setStyleSheet(QStringLiteral(
        "#mapBar { background: rgba(255,255,255,230); border: 1px solid #94a3b8; border-radius: 6px; }"
        "#mapBar QLabel { color: #1f2937; }"));
    auto *hl = new QHBoxLayout(m_mapBar);
    hl->setContentsMargins(8, 3, 6, 3);
    hl->setSpacing(4);
    auto *title = new QLabel(tr("Map"), m_mapBar);
    QFont bold = title->font();
    bold.setBold(true);
    title->setFont(bold);
    hl->addWidget(title);
    auto button = [this](const QString &text, const QString &tip) {
        auto *b = new QToolButton(m_mapBar);
        b->setText(text);
        b->setToolTip(tip);
        b->setAutoRaise(true);
        b->setAutoRepeat(true);
        b->setAutoRepeatDelay(400);
        b->setAutoRepeatInterval(350);
        return b;
    };
    QToolButton *out = button(QStringLiteral("−"), tr("Map zoom out (more area, smaller)"));
    m_mapZoom = new QSlider(Qt::Horizontal, m_mapBar);
    m_mapZoom->setRange(1, MapTiles::kMaxZoom);
    m_mapZoom->setPageStep(1);
    m_mapZoom->setFixedWidth(150);
    m_mapZoom->setToolTip(tr("Map zoom level: the map grows or shrinks around the centre of the view, the network stays as it is"));
    QToolButton *in = button(QStringLiteral("+"), tr("Map zoom in (less area, bigger)"));
    m_mapZoomLabel = new QLabel(m_mapBar);
    m_mapZoomLabel->setMinimumWidth(m_mapZoomLabel->fontMetrics().horizontalAdvance(tr("Zoom %1").arg(19)) + 4);
    hl->addWidget(out);
    hl->addWidget(m_mapZoom);
    hl->addWidget(in);
    hl->addWidget(m_mapZoomLabel);
    hl->addSpacing(8);
    hl->addWidget(new QLabel(tr("Strength"), m_mapBar));
    m_mapStrength = new QSlider(Qt::Horizontal, m_mapBar);
    m_mapStrength->setRange(10, 100);
    m_mapStrength->setPageStep(10);
    m_mapStrength->setFixedWidth(80);
    m_mapStrength->setToolTip(tr("Lower values fade the map so the network stands out"));
    hl->addWidget(m_mapStrength);
    auto *more = new QToolButton(m_mapBar);
    more->setText(QStringLiteral("…"));
    more->setToolTip(tr("Map Background… (place, coordinates, server)"));
    more->setAutoRaise(true);
    hl->addWidget(more);

    connect(out, &QToolButton::clicked, this, [this] { setMapZoom(m_mapZoom->value() - 1, false); });
    connect(in, &QToolButton::clicked, this, [this] { setMapZoom(m_mapZoom->value() + 1, false); });
    connect(more, &QToolButton::clicked, this, [this] { mapBackground(); });
    // Dragging a slider previews on the page; letting go makes it one undo step.
    for (QSlider *s : {m_mapZoom, m_mapStrength}) {
        connect(s, &QSlider::sliderPressed, this, [this] {
            m_mapEditing = true;
            m_mapScene = m_scene;
            m_mapBefore = m_scene->pageInfo().map;
        });
        connect(s, &QSlider::sliderReleased, this, [this] {
            m_mapEditing = false;
            // An AI assistant may have shown another page during the drag.
            if (m_mapScene)
                commitMapEdit(m_mapScene->pageInfo().map);
            syncMapBar();
        });
    }
    connect(m_mapZoom, &QSlider::valueChanged, this, [this](int v) { setMapZoom(v, m_mapEditing); });
    connect(m_mapStrength, &QSlider::valueChanged, this, [this](int v) { setMapStrength(v, m_mapEditing); });
    m_mapBar->setVisible(false);
    m_view->setOverlay(m_mapBar);
}

void MainWindow::syncMapBar()
{
    if (!m_mapBar)
        return;
    const MapBackground &map = m_scene->pageInfo().map;
    if (!m_mapEditing) {
        const QSignalBlocker b1(m_mapZoom), b2(m_mapStrength);
        m_mapZoom->setValue(map.zoom);
        m_mapStrength->setValue(qRound(map.opacity * 100));
    }
    m_mapZoomLabel->setText(tr("Zoom %1").arg(map.zoom));
    m_mapBar->setVisible(map.enabled);
    m_view->setOverlay(m_mapBar);   // size may have changed
}

void MainWindow::setMapZoom(int zoom, bool live)
{
    if (live && m_mapScene != m_scene)
        return;   // dragging, but the page is no longer the one the drag began on
    zoom = std::clamp(zoom, 1, int(MapTiles::kMaxZoom));
    MapBackground map = m_scene->pageInfo().map;
    if (!map.enabled || zoom == map.zoom)
        return;
    // The place at the centre of the view stays put; the map grows or shrinks around it.
    const QPointF centre = m_view->mapToScene(m_view->viewport()->rect().center());
    double lat = 0, lon = 0;
    MapTiles::latLonAt(map, centre, &lat, &lon);
    map.lat = std::clamp(lat, -85.0511287798, 85.0511287798);
    map.lon = std::remainder(lon, 360.0);
    map.anchor = centre;
    map.zoom = zoom;
    if (live) {
        Document info = m_scene->pageInfo();
        info.map = map;
        m_scene->setPageInfo(info);   // preview: the undo step comes on release
    } else {
        m_mapScene = m_scene;
        m_mapBefore = m_scene->pageInfo().map;
        commitMapEdit(map);
    }
}

void MainWindow::setMapStrength(int percent, bool live)
{
    if (live && m_mapScene != m_scene)
        return;
    MapBackground map = m_scene->pageInfo().map;
    const qreal opacity = std::clamp(percent, 10, 100) / 100.0;
    if (!map.enabled || qFuzzyCompare(opacity, map.opacity))
        return;
    map.opacity = opacity;
    if (live) {
        Document info = m_scene->pageInfo();
        info.map = map;
        m_scene->setPageInfo(info);
    } else {
        m_mapScene = m_scene;
        m_mapBefore = m_scene->pageInfo().map;
        commitMapEdit(map);
    }
}

void MainWindow::commitMapEdit(const MapBackground &after)
{
    const MapBackground before = m_mapBefore;
    DiagramScene *s = m_mapScene;
    const int index = pageOf(s);
    if (before == after || index < 0)
        return;
    auto apply = [this, s](const MapBackground &m) {
        Document d = s->pageInfo();
        d.map = m;
        s->setPageInfo(d);
        updateBackgrounds();
    };
    const QString text = before.zoom != after.zoom ? tr("Map zoom") : tr("Map strength");
    m_pages[index].undo->push(new FunctionCommand(text, [apply, after] { apply(after); }, [apply, before] { apply(before); }));
}

void MainWindow::mapBackground()
{
    const QPointer<DiagramScene> scene = m_scene;
    const MapBackground before = scene->pageInfo().map;
    const QPointF centre = m_view->mapToScene(m_view->viewport()->rect().center());
    MapDialog dlg(before, centre, this);
    if (dlg.exec() != QDialog::Accepted)
        return;
    const MapBackground after = dlg.result();
    if (after.enabled && !MapTiles::instance().online())
        MapTiles::instance().setOnline(true);   // the user asked for a map: download it
    const int index = pageOf(scene);
    if (after == before || index < 0)
        return;
    const bool turnedOn = after.enabled && !before.enabled;
    Document info = scene->pageInfo();
    info.map = after;
    setPageInfo(index, info, tr("Map background"));
    if (turnedOn && !m_view->transform().isIdentity())
        statusBar()->showMessage(tr("The map follows the view zoom: at 100% it is at zoom level %1.").arg(after.zoom), 5000);
}

void MainWindow::updateMapAttribution()
{
    syncMapBar();
    if (!m_scene || !m_scene->showsMap()) {
        m_view->setAttribution({});
        return;
    }
    MapTiles &tiles = MapTiles::instance();
    if (!tiles.online()) {
        m_view->setAttribution(tr("Map hidden: turn on View ▸ Online Maps"));
        return;
    }
    QString text = tiles.attribution().toHtmlEscaped();
    if (tiles.attribution() == MapTiles::defaultAttribution())
        text = QStringLiteral("© <a href=\"https://www.openstreetmap.org/copyright\">%1</a>")
                   .arg(tr("OpenStreetMap contributors"));
    m_view->setAttribution(text);
}

} // namespace netd
