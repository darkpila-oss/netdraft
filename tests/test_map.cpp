// SPDX-License-Identifier: GPL-3.0-or-later
// The map background against a small local tile server: what is asked for,
// with which headers, and that printouts carry the map.
#include "canvas/DiagramScene.h"
#include "canvas/MapLayer.h"
#include "core/Geo.h"
#include "mcp/McpSupport.h"

#include <limits>
#include <QApplication>
#include <QBuffer>
#include <QPainter>
#include <QSettings>
#include <QStandardPaths>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTest>
#include <QUndoStack>

using namespace netd;

class TileServer : public QTcpServer {
public:
    struct Hit { QByteArray path; QByteArray userAgent; bool referer = false; bool noCache = false; };
    QList<Hit> hits;
    QByteArray png;
    TileServer()
    {
        QImage tile(256, 256, QImage::Format_RGB32);
        tile.fill(QColor(200, 40, 40));
        QBuffer buf(&png);
        buf.open(QIODevice::WriteOnly);
        tile.save(&buf, "PNG");
        connect(this, &QTcpServer::newConnection, this, [this] {
            while (QTcpSocket *s = nextPendingConnection()) {
                auto *data = new QByteArray;
                connect(s, &QTcpSocket::readyRead, s, [this, s, data] {
                    data->append(s->readAll());
                    if (!data->contains("\r\n\r\n"))
                        return;
                    Hit h;
                    const QList<QByteArray> lines = data->left(data->indexOf("\r\n\r\n")).split('\n');
                    h.path = lines.value(0).split(' ').value(1);
                    for (const QByteArray &raw : lines) {
                        const QByteArray l = raw.trimmed().toLower();
                        if (l.startsWith("user-agent:")) h.userAgent = raw.mid(11).trimmed();
                        if (l.startsWith("referer:")) h.referer = true;
                        if (l.contains("no-cache")) h.noCache = true;
                    }
                    hits << h;
                    data->clear();
                    s->write("HTTP/1.1 200 OK\r\nContent-Type: image/png\r\nCache-Control: max-age=604800\r\n"
                             "Connection: close\r\nContent-Length: " + QByteArray::number(png.size()) + "\r\n\r\n");
                    s->write(png);
                    s->disconnectFromHost();
                });
                connect(s, &QTcpSocket::disconnected, s, [s, data] { delete data; s->deleteLater(); });
            }
        });
    }
};

class TestMap : public QObject {
    Q_OBJECT
    TileServer server;

    static Document page(double lat, double lon, int zoom)
    {
        Document d;
        d.pageId = QStringLiteral("p");
        d.map.enabled = true;
        d.map.lat = lat;
        d.map.lon = lon;
        d.map.zoom = zoom;
        d.map.opacity = 1.0;
        d.setup.paper = QStringLiteral("fit");
        return d;
    }

private slots:
    void mcpTextBoxesFitTheirText()
    {
        const McpHost h = baseMcpHost();
        QVERIFY(h.textSize);
        Annotation a = makeAnnotation(QStringLiteral("text"));
        a.text = QStringLiteral("VLAN 10   Uffici   192.168.10.0/24   gateway 192.168.10.1");
        const QSizeF one = h.textSize(a, 0);
        QVERIFY(one.width() > 160);
        const QSizeF wrapped = h.textSize(a, 160);
        QCOMPARE(wrapped.width(), 160.0);
        QVERIFY(wrapped.height() > one.height() * 1.5);
        a.text += QStringLiteral("\nVLAN 20");
        QCOMPARE(h.textSize(a, 0).width(), one.width());
        QVERIFY(h.textSize(a, 0).height() > one.height());
        a.text = QStringLiteral("parola ").repeated(500);
        QVERIFY(h.textSize(a, 0).width() <= 1220);
    }
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true);
        QSettings().clear();
        QVERIFY(server.listen(QHostAddress::LocalHost));
        MapTiles::instance().setServer(QStringLiteral("http://127.0.0.1:%1/{z}/{x}/{y}.png").arg(server.serverPort()),
                                       QStringLiteral("© Test contributors"), {});
    }

    void offByDefault()
    {
        QVERIFY(!MapTiles::instance().online());
        QUndoStack undo;
        DiagramScene scene(&undo);
        scene.setPageInfo(page(45.46, 9.19, 12));
        QImage img(400, 300, QImage::Format_ARGB32);
        QPainter p(&img);
        scene.render(&p);
        p.end();
        QTest::qWait(300);
        QCOMPARE(server.hits.size(), 0);   // nothing leaves the computer until the user turns maps on
    }

    void printoutHasMapAndCredit()
    {
        MapTiles::instance().setOnline(true);
        QUndoStack undo;
        DiagramScene scene(&undo);
        Document d = page(45.46, 9.19, 12);
        d.nodes << Node{};
        d.nodes.last().id = QStringLiteral("n");
        d.nodes.last().stencilId = QStringLiteral("generic/router");
        d.nodes.last().pos = QPointF(-200, -150);
        d.nodes.last().size = QSizeF(400, 300);
        scene.loadDocument(d);
        scene.setPageInfo(d);
        QVERIFY(scene.showsMap());
        QImage img(440, 340, QImage::Format_ARGB32);
        img.fill(Qt::white);
        QPainter p(&img);
        scene.renderPage(&p, QRectF(img.rect()));
        p.end();
        QVERIFY(!server.hits.isEmpty());
        QVERIFY(server.hits.size() <= 12);   // only the tiles under the page
        for (const TileServer::Hit &h : std::as_const(server.hits)) {
            QVERIFY2(h.path.startsWith("/12/") || h.path.startsWith("/13/"), h.path.constData());
            QVERIFY2(h.userAgent.startsWith("NetDraft/"), h.userAgent.constData());
            QVERIFY(!h.referer);
            QVERIFY(!h.noCache);
        }
        // A corner away from the device shows the map colour.
        const QColor corner = img.pixelColor(5, 5);
        QVERIFY2(corner.red() > 150 && corner.green() < 100, qPrintable(corner.name()));
        // The attribution box sits in the bottom-right corner, light on the red
        // map. Rows through the text depend on the font (R-026): take the
        // lightest row of the bottom strip, which is in the box's margin.
        int light = 0;
        for (int y = img.height() - 20; y < img.height(); ++y) {
            int row = 0;
            for (int x = img.width() / 2; x < img.width(); ++x)
                row += img.pixelColor(x, y).green() > 150 ? 1 : 0;
            light = std::max(light, row);
        }
        QVERIFY2(light > 40, qPrintable(QString::number(light)));
        QVERIFY2(light < img.width() / 2, qPrintable(QString::number(light)));   // a box, not a white strip
        // Printing again needs no new downloads: the tiles are in memory.
        const int before = server.hits.size();
        QPainter again(&img);
        scene.renderPage(&again, QRectF(img.rect()));
        again.end();
        QCOMPARE(server.hits.size(), before);
    }

    // R-021: pictures asked by an assistant wait for the map too.
    void assistantPictureHasMap()
    {
        Document d = page(41.9, 12.5, 13);   // elsewhere: no tile in memory yet
        Node n;
        n.id = QStringLiteral("n");
        n.stencilId = QStringLiteral("generic/router");
        n.size = QSizeF(400, 300);
        d.nodes << n;
        Drawing drawing;
        drawing.pages << d;
        const QImage img = QImage::fromData(renderPagePng(drawing, 0));
        QVERIFY(!img.isNull());
        const QColor corner = img.pixelColor(5, 5);
        QVERIFY2(corner.red() > 150 && corner.green() < 100, qPrintable(corner.name()));
    }

    void turningOffStopsDownloads()
    {
        MapTiles::instance().setOnline(false);
        const int before = server.hits.size();
        QUndoStack undo;
        DiagramScene scene(&undo);
        scene.setPageInfo(page(-33.86, 151.2, 10));   // Sydney: nothing cached
        QImage img(300, 200, QImage::Format_ARGB32);
        QPainter p(&img);
        scene.render(&p);
        p.end();
        QTest::qWait(300);
        QCOMPARE(server.hits.size(), before);
    }

    void scenePositionOfPlaces()
    {
        MapBackground m;
        m.lat = 45.4642;
        m.lon = 9.19;
        m.zoom = 12;
        m.anchor = QPointF(100, 50);
        QCOMPARE(MapTiles::scenePos(m, m.lat, m.lon), m.anchor);
        double lat = 0, lon = 0;
        MapTiles::latLonAt(m, QPointF(400, -100), &lat, &lon);
        const QPointF back = MapTiles::scenePos(m, lat, lon);
        QVERIFY(qAbs(back.x() - 400) < 1e-6 && qAbs(back.y() + 100) < 1e-6);
        // Rome is south-east of Milan: right of and below it on the page.
        const QPointF rome = MapTiles::scenePos(m, 41.9028, 12.4964);
        QVERIFY(rome.x() > m.anchor.x() && rome.y() > m.anchor.y());
    }

    // R-014: tile numbers that do not fit an int are no tiles, not a huge loop.
    void farAwayHasNoTiles()
    {
        const MapBackground here = page(45.46, 9.19, 12).map;
        MapTiles &tiles = MapTiles::instance();
        const bool online = tiles.online();
        tiles.setOnline(true);
        const auto before = server.hits.size();
        QImage img(64, 64, QImage::Format_ARGB32);
        auto nothing = [&](const QRectF &rect, const MapBackground &m) {
            QPainter p(&img);
            tiles.paint(&p, rect, m, 1);
            return tiles.fetchAndWait(rect, m, 1, 300);
        };
        QVERIFY(nothing(QRectF(1e18, 0, 800, 600), here));
        QVERIFY(nothing(QRectF(-1e18, -1e18, 2e18, 2e18), here));
        MapBackground away = here;
        away.anchor = QPointF(-5e11, 0);
        QVERIFY(nothing(QRectF(0, 0, 800, 600), away));
        away.anchor = QPointF(std::numeric_limits<qreal>::quiet_NaN(), 0);
        QVERIFY(nothing(QRectF(0, 0, 800, 600), away));
        QCOMPARE(server.hits.size(), before);
        tiles.setOnline(online);
    }

    void southIsSouthWithASignToo()
    {
        double lat = 0, lon = 0;
        QVERIFY(geo::parseLatLon("-33.9 S, 18.4 E", &lat, &lon));
        QCOMPARE(lat, -33.9);
        QVERIFY(geo::parseLatLon("33.9 S, 18.4 E", &lat, &lon));
        QCOMPARE(lat, -33.9);
    }
};

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    QCoreApplication::setOrganizationName(QStringLiteral("NetDraftTests"));
    QCoreApplication::setApplicationName(QStringLiteral("test_map"));
    QCoreApplication::setApplicationVersion(QStringLiteral("0.1.0"));
    TestMap t;
    return QTest::qExec(&t, argc, argv);
}
#include "test_map.moc"
