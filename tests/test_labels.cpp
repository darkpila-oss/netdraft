// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/LabelLayout.h"

#include <QTest>

using namespace netd;

// Candidates for a 40x12 label sliding along a horizontal line y = 0 from x0 to x1.
static LabelToPlace slider(qreal x0, qreal x1, qreal y = 0, int owner = -1)
{
    LabelToPlace l;
    l.owner = owner;
    const qreal mid = (x0 + x1) / 2;
    for (qreal x = x0; x <= x1 + 0.01; x += 10)
        l.candidates << LabelCandidate{QRectF(x - 20, y - 6, 40, 12), qAbs(x - mid) * 0.1};
    return l;
}

class TestLabels : public QObject {
    Q_OBJECT
private slots:
    void lineAndRect()
    {
        const QRectF r(0, 0, 10, 10);
        QVERIFY(lineIntersectsRect(QLineF(-5, 5, 15, 5), r));     // through
        QVERIFY(lineIntersectsRect(QLineF(5, 5, 6, 6), r));       // inside
        QVERIFY(!lineIntersectsRect(QLineF(-5, -1, 15, -1), r));  // above
        QVERIFY(!lineIntersectsRect(QLineF(20, 0, 20, 10), r));   // beside
        QVERIFY(lineIntersectsRect(QLineF(-5, -5, 15, 15), r));   // diagonal
        QVERIFY(!lineIntersectsRect(QLineF(11, -5, 30, 15), r));  // diagonal past the corner
    }

    void singleLabelTakesPreferredSpot()
    {
        LabelProblem pb;
        pb.labels << slider(0, 100);
        const QList<int> c = placeLabels(pb);
        QCOMPARE(pb.labels[0].candidates[c[0]].rect.center().x(), 50.0);
    }

    void twoLabelsOnSameLineSeparate()
    {
        // Two links drawn on top of each other: both labels want the middle.
        LabelProblem pb;
        pb.labels << slider(0, 200, 0, 0) << slider(0, 200, 0, 1);
        const QList<int> c = placeLabels(pb);
        const QRectF a = pb.labels[0].candidates[c[0]].rect, b = pb.labels[1].candidates[c[1]].rect;
        QVERIFY(!a.intersects(b));
        QVERIFY(labelLayoutCost(pb, c) < LabelWeights().labelOverlap);
    }

    void avoidsDevicesAndOtherLines()
    {
        LabelProblem pb;
        pb.labels << slider(0, 200, 0, 0);
        pb.obstacles << QRectF(80, -30, 40, 60);     // a device in the middle
        pb.lines << QLineF(150, -50, 150, 50);       // another link crossing
        pb.lineOwner << 1;
        pb.lines << QLineF(0, 0, 200, 0);            // its own line does not count
        pb.lineOwner << 0;
        const QList<int> c = placeLabels(pb);
        const QRectF r = pb.labels[0].candidates[c[0]].rect;
        QVERIFY(!r.intersects(pb.obstacles[0]));
        QVERIFY(!lineIntersectsRect(pb.lines[0], r));
        QCOMPARE(labelLayoutCost(pb, c), pb.labels[0].candidates[c[0]].cost);
    }

    void fixedLabelIsRespected()
    {
        LabelProblem pb;
        LabelToPlace fixed;
        fixed.candidates << LabelCandidate{QRectF(80, -6, 40, 12), 0};
        pb.labels << slider(0, 200) << fixed;
        const QList<int> c = placeLabels(pb);
        QCOMPARE(c[1], 0);
        QVERIFY(!pb.labels[0].candidates[c[0]].rect.intersects(fixed.candidates[0].rect));
    }

    void manyLabelsNoOverlap()
    {
        // Eight labels on one long shared run (a trunk with many access links).
        LabelProblem pb;
        for (int i = 0; i < 8; ++i)
            pb.labels << slider(0, 600, 0, i);
        const QList<int> c = placeLabels(pb);
        for (int i = 0; i < 8; ++i)
            for (int j = i + 1; j < 8; ++j)
                QVERIFY(!pb.labels[i].candidates[c[i]].rect.intersects(pb.labels[j].candidates[c[j]].rect));
    }

    void empty()
    {
        QVERIFY(placeLabels(LabelProblem()).isEmpty());
    }
};

QTEST_GUILESS_MAIN(TestLabels)
#include "test_labels.moc"
