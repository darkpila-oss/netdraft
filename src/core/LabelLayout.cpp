// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/LabelLayout.h"

#include <algorithm>
#include <limits>
#include <numeric>

namespace netd {

bool lineIntersectsRect(const QLineF &l, const QRectF &r)
{
    if (r.isEmpty())
        return false;
    // Liang-Barsky clipping of the segment against the rectangle.
    const qreal dx = l.dx(), dy = l.dy();
    qreal t0 = 0, t1 = 1;
    const qreal p[4] = {-dx, dx, -dy, dy};
    const qreal q[4] = {l.x1() - r.left(), r.right() - l.x1(), l.y1() - r.top(), r.bottom() - l.y1()};
    for (int i = 0; i < 4; ++i) {
        if (qFuzzyIsNull(p[i])) {
            if (q[i] < 0)
                return false;
            continue;
        }
        const qreal t = q[i] / p[i];
        if (p[i] < 0)
            t0 = std::max(t0, t);
        else
            t1 = std::min(t1, t);
        if (t0 > t1)
            return false;
    }
    return true;
}

static qreal overlapArea(const QRectF &a, const QRectF &b)
{
    const QRectF i = a.intersected(b);
    return i.isEmpty() ? 0 : i.width() * i.height();
}

namespace {

// Cost of label `i` at candidate `c` against the fixed parts of the page and
// the labels already placed (choice[j] >= 0).
struct Scorer {
    const LabelProblem &pb;
    const LabelWeights &w;

    qreal staticCost(int i, int c) const
    {
        const LabelToPlace &lab = pb.labels[i];
        const QRectF r = lab.candidates[c].rect;
        qreal cost = lab.candidates[c].cost;
        for (const QRectF &o : pb.obstacles)
            if (const qreal a = overlapArea(r, o); a > 0)
                cost += w.obstacleOverlap + w.obstacleArea * a;
        for (int k = 0; k < pb.lines.size(); ++k) {
            if (lab.owner >= 0 && pb.lineOwner.value(k, -1) == lab.owner)
                continue;
            if (lineIntersectsRect(pb.lines[k], r))
                cost += w.lineCross;
        }
        return cost;
    }

    qreal pairCost(const QRectF &a, const QRectF &b) const
    {
        const qreal area = overlapArea(a, b);
        return area > 0 ? w.labelOverlap + w.labelArea * area : 0;
    }
};

} // namespace

qreal labelLayoutCost(const LabelProblem &pb, const QList<int> &choice, const LabelWeights &w)
{
    const Scorer s{pb, w};
    qreal total = 0;
    for (int i = 0; i < pb.labels.size(); ++i) {
        total += s.staticCost(i, choice[i]);
        for (int j = i + 1; j < pb.labels.size(); ++j)
            total += s.pairCost(pb.labels[i].candidates[choice[i]].rect, pb.labels[j].candidates[choice[j]].rect);
    }
    return total;
}

QList<int> placeLabels(const LabelProblem &pb, const LabelWeights &w)
{
    const int n = int(pb.labels.size());
    QList<int> choice(n, -1);
    if (n == 0)
        return choice;
    const Scorer s{pb, w};

    // Costs that do not depend on the other labels, computed once.
    QList<QList<qreal>> fixed(n);
    for (int i = 0; i < n; ++i)
        for (int c = 0; c < pb.labels[i].candidates.size(); ++c)
            fixed[i] << s.staticCost(i, c);

    // Rough bounds of each label's candidates, to skip far-away pairs.
    QList<QRectF> reach(n);
    for (int i = 0; i < n; ++i)
        for (const LabelCandidate &c : pb.labels[i].candidates)
            reach[i] = reach[i].isNull() ? c.rect : reach[i].united(c.rect);
    QList<QList<int>> near(n);
    for (int i = 0; i < n; ++i)
        for (int j = 0; j < n; ++j)
            if (i != j && reach[i].intersects(reach[j]))
                near[i] << j;

    auto best = [&](int i) {
        int bestC = 0;
        qreal bestCost = std::numeric_limits<qreal>::max();
        for (int c = 0; c < pb.labels[i].candidates.size(); ++c) {
            qreal cost = fixed[i][c];
            if (cost >= bestCost)
                continue;
            const QRectF r = pb.labels[i].candidates[c].rect;
            for (int j : near[i])
                if (choice[j] >= 0)
                    cost += s.pairCost(r, pb.labels[j].candidates[choice[j]].rect);
            if (cost < bestCost - 1e-9) {
                bestCost = cost;
                bestC = c;
            }
        }
        return bestC;
    };

    // Fixed labels first, then the ones with fewest good spots.
    QList<int> order(n);
    std::iota(order.begin(), order.end(), 0);
    auto goodSpots = [&](int i) {
        int k = 0;
        for (qreal c : fixed[i])
            if (c < w.lineCross)
                ++k;
        return pb.labels[i].candidates.size() == 1 ? -1 : k;
    };
    QList<int> spots(n);
    for (int i = 0; i < n; ++i)
        spots[i] = goodSpots(i);
    std::stable_sort(order.begin(), order.end(), [&](int a, int b) { return spots[a] < spots[b]; });
    for (int i : order)
        choice[i] = best(i);

    for (int pass = 0; pass < 8; ++pass) {
        bool moved = false;
        for (int i : order) {
            const int c = best(i);
            if (c != choice[i]) {
                choice[i] = c;
                moved = true;
            }
        }
        if (!moved)
            break;
    }
    return choice;
}

} // namespace netd
