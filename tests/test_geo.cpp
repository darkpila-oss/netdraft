// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/Document.h"
#include "core/Geo.h"

#include <QTest>

using namespace netd;

class TestGeo : public QObject {
    Q_OBJECT
private slots:
    void worldPixelKnownPoints()
    {
        // Zoom 0: the whole world is one 256 px tile, (0,0) is its centre.
        const QPointF c = geo::worldPixel(0, 0, 0);
        QCOMPARE(c.x(), 128.0);
        QVERIFY(qAbs(c.y() - 128.0) < 1e-9);
        // Milan at zoom 12 is in OSM tile 2152/1465.
        const QPointF m = geo::worldPixel(45.4642, 9.19, 12);
        QCOMPARE(int(m.x() / 256), 2152);
        QCOMPARE(int(m.y() / 256), 1465);
    }
    void roundTrip()
    {
        for (double lat : {-60.0, -12.5, 0.0, 41.9, 70.1})
            for (double lon : {-170.0, -3.7, 0.0, 12.49, 179.0}) {
                double a = 0, b = 0;
                geo::latLonAt(geo::worldPixel(lat, lon, 15), 15, &a, &b);
                QVERIFY2(qAbs(a - lat) < 1e-9 && qAbs(b - lon) < 1e-9, qPrintable(QStringLiteral("%1 %2").arg(lat).arg(lon)));
            }
    }
    void parse_data()
    {
        QTest::addColumn<QString>("text");
        QTest::addColumn<bool>("ok");
        QTest::addColumn<double>("lat");
        QTest::addColumn<double>("lon");
        QTest::newRow("comma space") << "45.4642, 9.1900" << true << 45.4642 << 9.19;
        QTest::newRow("no space") << "45.4642,9.19" << true << 45.4642 << 9.19;
        QTest::newRow("space") << "45.4642 9.19" << true << 45.4642 << 9.19;
        QTest::newRow("italian decimals") << "45,4642; 9,19" << true << 45.4642 << 9.19;
        QTest::newRow("negative") << "-33.8688, 151.2093" << true << -33.8688 << 151.2093;
        QTest::newRow("hemispheres") << "33.8688S 70.5W" << true << -33.8688 << -70.5;
        QTest::newRow("dms") << "45°27'51\"N 9°11'24\"E" << true << 45.4641667 << 9.19;
        QTest::newRow("geo uri") << "geo:41.9028,12.4964" << true << 41.9028 << 12.4964;
        QTest::newRow("place") << "Milano" << false << 0.0 << 0.0;
        QTest::newRow("address") << "Via Roma, 10" << false << 0.0 << 0.0;
        QTest::newRow("town and number") << "Roma 3" << false << 0.0 << 0.0;
        QTest::newRow("out of range") << "95, 10" << false << 0.0 << 0.0;
        QTest::newRow("swapped hemispheres") << "9E 45N" << false << 0.0 << 0.0;
    }
    void parse()
    {
        QFETCH(QString, text);
        QFETCH(bool, ok);
        QFETCH(double, lat);
        QFETCH(double, lon);
        double a = 0, b = 0;
        QCOMPARE(geo::parseLatLon(text, &a, &b), ok);
        if (ok) {
            QVERIFY2(qAbs(a - lat) < 1e-6, qPrintable(QString::number(a, 'f', 7)));
            QVERIFY2(qAbs(b - lon) < 1e-6, qPrintable(QString::number(b, 'f', 7)));
        }
    }
    void zoomForBox()
    {
        // A town (~10 km) fits a 700 px view around zoom 12-13; a country much lower.
        const int town = geo::zoomForBox(45.39, 45.54, 9.04, 9.28, 700);
        QVERIFY(town >= 11 && town <= 13);
        const int country = geo::zoomForBox(35.5, 47.1, 6.6, 18.5, 700);
        QVERIFY(country >= 4 && country <= 6);
    }
    void documentKeepsMap()
    {
        Document d;
        d.pageId = QStringLiteral("p1");
        d.map.enabled = true;
        d.map.lat = 45.4642;
        d.map.lon = 9.19;
        d.map.zoom = 13;
        d.map.anchor = QPointF(120, -40);
        d.map.opacity = 0.6;
        d.map.place = QStringLiteral("Milano");
        const Document back = Document::pageFromJson(d.pageToJson());
        QVERIFY(back.map == d.map);
        // No map: nothing in the file (older readers see no difference).
        Document plain;
        QVERIFY(!plain.pageToJson().contains("map"));
        QVERIFY(!Document::pageFromJson(plain.pageToJson()).map.enabled);
    }
};

QTEST_GUILESS_MAIN(TestGeo)
#include "test_geo.moc"
