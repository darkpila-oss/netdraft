// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/Arrange.h"

#include <QTest>

using namespace netd;

class TestArrange : public QObject {
    Q_OBJECT
private slots:
    void alignLeftAndCenter()
    {
        const QList<QRectF> rs{{10, 0, 64, 64}, {50, 100, 80, 40}, {30, 200, 20, 20}};
        const auto left = alignOffsets(rs, Align::Left);
        QCOMPARE(left[0], QPointF(0, 0));
        QCOMPARE(left[1], QPointF(-40, 0));
        QCOMPARE(left[2], QPointF(-20, 0));

        const auto mid = alignOffsets(rs, Align::HCenter);
        for (int i = 0; i < rs.size(); ++i)
            QCOMPARE(rs[i].translated(mid[i]).center().x(), 70.0);  // bbox 10..130
    }

    void alignBottom()
    {
        const QList<QRectF> rs{{0, 0, 10, 10}, {20, 5, 10, 30}};
        const auto off = alignOffsets(rs, Align::Bottom);
        QCOMPARE(off[0], QPointF(0, 25));
        QCOMPARE(off[1], QPointF(0, 0));
    }

    void distributeEqualGaps()
    {
        // Given out of order on purpose: distribution sorts by position.
        const QList<QRectF> rs{{200, 0, 20, 10}, {0, 0, 40, 10}, {50, 0, 10, 10}, {120, 0, 30, 10}};
        const auto off = distributeOffsets(rs, Distribute::Horizontal);
        QList<QRectF> moved;
        for (int i = 0; i < rs.size(); ++i)
            moved << rs[i].translated(off[i]);
        std::sort(moved.begin(), moved.end(), [](const QRectF &a, const QRectF &b) { return a.left() < b.left(); });
        const qreal gap = moved[1].left() - moved[0].right();
        for (int i = 1; i < moved.size(); ++i)
            QVERIFY(qFuzzyCompare(moved[i].left() - moved[i - 1].right(), gap));
        QCOMPARE(moved.first().left(), 0.0);   // ends stay put
        QCOMPARE(moved.last().right(), 220.0);
    }

    void distributeNeedsThree()
    {
        const auto off = distributeOffsets({{0, 0, 1, 1}, {9, 9, 1, 1}}, Distribute::Vertical);
        QCOMPARE(off, (QList<QPointF>{{}, {}}));
    }

    void spacingFixedGap()
    {
        const QList<QRectF> rs{{0, 0, 10, 10}, {100, 0, 30, 10}, {50, 0, 20, 10}};
        const auto off = spacingOffsets(rs, Distribute::Horizontal, 5);
        QCOMPARE(rs[2].translated(off[2]).left(), 15.0);
        QCOMPARE(rs[1].translated(off[1]).left(), 40.0);
        QCOMPARE(off[0], QPointF());
    }

    void restackOrders()
    {
        const QList<int> order{0, 1, 2, 3, 4};
        QCOMPARE(restack(order, {1, 3}, Restack::ToFront), (QList<int>{0, 2, 4, 1, 3}));
        QCOMPARE(restack(order, {1, 3}, Restack::ToBack), (QList<int>{1, 3, 0, 2, 4}));
        QCOMPARE(restack(order, {1}, Restack::Forward), (QList<int>{0, 2, 1, 3, 4}));
        QCOMPARE(restack(order, {3, 4}, Restack::Forward), order);           // already on top
        QCOMPARE(restack(order, {2, 3}, Restack::Backward), (QList<int>{0, 2, 3, 1, 4}));
    }

    void outermost()
    {
        const QHash<QString, QString> parents{{"a", "b"}, {"b", "c"}, {"c", ""}, {"x", ""}};
        QCOMPARE(outermostGroup(parents, "a"), QString("c"));
        QCOMPARE(outermostGroup(parents, "x"), QString("x"));
        // A cycle in a hand-edited file must not hang.
        const QHash<QString, QString> loop{{"p", "q"}, {"q", "p"}};
        QVERIFY(!outermostGroup(loop, "p").isEmpty());
    }
};

QTEST_GUILESS_MAIN(TestArrange)
#include "test_arrange.moc"
