// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/Routing.h"

#include <QElapsedTimer>
#include <QTest>
#include <limits>

using namespace netd;

static bool axisAligned(const QList<QPointF> &pts)
{
    for (int i = 1; i < pts.size(); ++i)
        if (qAbs(pts[i].x() - pts[i - 1].x()) > 0.01 && qAbs(pts[i].y() - pts[i - 1].y()) > 0.01)
            return false;
    return true;
}

static bool crosses(const QList<QPointF> &pts, const QRectF &r)
{
    for (int i = 1; i < pts.size(); ++i) {
        const QRectF seg = QRectF(pts[i - 1], pts[i]).normalized().adjusted(-0.1, -0.1, 0.1, 0.1);
        if (seg.intersects(r))
            return true;
    }
    return false;
}

class TestRouting : public QObject {
    Q_OBJECT
private slots:
    void straightWhenFree()
    {
        const auto pts = routeOrthogonal({0, 0}, {1, 0}, {200, 0}, {-1, 0}, {});
        QCOMPARE(pts, (QList<QPointF>{{0, 0}, {200, 0}}));
    }

    void goesAroundObstacle()
    {
        const QRectF wall(80, -30, 40, 60);
        const auto pts = routeOrthogonal({0, 0}, {1, 0}, {200, 0}, {-1, 0}, {wall});
        QVERIFY(axisAligned(pts));
        QVERIFY(!crosses(pts, wall));
        QCOMPARE(pts.first(), QPointF(0, 0));
        QCOMPARE(pts.last(), QPointF(200, 0));
        QCOMPARE(pts.size(), 6);  // out, up/down, across, back, in: 4 bends
    }

    void ownShapesAreNotWalls()
    {
        // Ports on the edges of the two shapes being linked.
        const QRectF a(-64, -32, 64, 64), b(200, -32, 64, 64);
        const auto pts = routeOrthogonal({0, 0}, {1, 0}, {200, 0}, {-1, 0}, {a, b});
        QCOMPARE(pts.size(), 2);
    }

    void elbowFollowsPortDirections()
    {
        // Leave downwards, enter from the left: one bend.
        const auto pts = routeOrthogonal({0, 0}, {0, 1}, {200, 200}, {-1, 0}, {});
        QVERIFY(axisAligned(pts));
        QCOMPARE(pts, (QList<QPointF>{{0, 0}, {0, 200}, {200, 200}}));
    }

    void orthogonalizeInsertsElbows()
    {
        const auto pts = orthogonalize({{0, 0}, {100, 50}, {100, 100}}, {1, 0});
        QVERIFY(axisAligned(pts));
        QCOMPARE(pts, (QList<QPointF>{{0, 0}, {100, 0}, {100, 100}}));
    }

    void simplifyDropsCollinear()
    {
        QCOMPARE(simplifyPolyline({{0, 0}, {10, 0}, {10, 0}, {30, 0}, {30, 5}}),
                 (QList<QPointF>{{0, 0}, {30, 0}, {30, 5}}));
    }

    // Broken coordinates give a straight line, never a read past the grid.
    void notFinite()
    {
        const qreal nan = std::numeric_limits<qreal>::quiet_NaN();
        const auto pts = routeOrthogonal({nan, 0}, {1, 0}, {200, 0}, {-1, 0}, {QRectF(50, -20, 40, 40)});
        QCOMPARE(pts.size(), 2);
        const auto inf = routeOrthogonal({0, 0}, {1, 0}, {std::numeric_limits<qreal>::infinity(), 0}, {-1, 0}, {});
        QCOMPARE(inf.size(), 2);
    }

    // R-016: far-away or broken shapes must not stall the router.
    void absurdCoordinates()
    {
        QCOMPARE(routeOrthogonal({1e18, 0}, {1, 0}, {1e18 + 1e6, 0}, {-1, 0}, {}).size(), 2);
        const qreal nan = std::numeric_limits<qreal>::quiet_NaN();
        const auto pts = routeOrthogonal({0, 0}, {1, 0}, {200, 0}, {-1, 0}, {QRectF(nan, 0, 10, 10), QRectF(-1e300, -1e300, 2e300, 2e300)});
        QCOMPARE(pts, (QList<QPointF>{{0, 0}, {200, 0}}));
    }

    void manyObstaclesAreFast()
    {
        QList<QRectF> blocks;
        for (int i = 0; i < 4000; ++i)   // the same few lines, over and over
            blocks << QRectF(60 + (i % 40) * 40, -200 + (i / 40 % 20) * 40, 20, 20);
        QElapsedTimer t;
        t.start();
        const auto pts = routeOrthogonal({0, 0}, {1, 0}, {1800, 5}, {-1, 0}, blocks, 4);
        QVERIFY2(t.elapsed() < 5000, qPrintable(QString::number(t.elapsed())));
        QVERIFY(axisAligned(pts));
        for (const QRectF &r : blocks)
            QVERIFY(!crosses(pts, r));
    }
};

QTEST_GUILESS_MAIN(TestRouting)
#include "test_routing.moc"
