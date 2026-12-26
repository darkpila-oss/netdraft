// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/Routing.h"

#include <QHash>
#include <algorithm>
#include <cmath>
#include <limits>
#include <queue>
#include <vector>

namespace netd {

static bool samePoint(const QPointF &a, const QPointF &b) { return qAbs(a.x() - b.x()) < 0.01 && qAbs(a.y() - b.y()) < 0.01; }

QList<QPointF> simplifyPolyline(const QList<QPointF> &pts)
{
    QList<QPointF> out;
    for (const QPointF &p : pts) {
        if (!out.isEmpty() && samePoint(out.last(), p))
            continue;
        if (out.size() >= 2) {
            const QPointF &a = out[out.size() - 2], &b = out.last();
            const qreal cross = (b.x() - a.x()) * (p.y() - b.y()) - (b.y() - a.y()) * (p.x() - b.x());
            const qreal dot = (b.x() - a.x()) * (p.x() - b.x()) + (b.y() - a.y()) * (p.y() - b.y());
            if (qAbs(cross) < 0.01 && dot >= 0) {   // b is on a straight run: drop it
                out.last() = p;
                continue;
            }
        }
        out.append(p);
    }
    return out;
}

QList<QPointF> orthogonalize(const QList<QPointF> &pts, const QPointF &firstDir)
{
    QList<QPointF> out;
    if (pts.isEmpty())
        return out;
    out << pts.first();
    bool horizontal = firstDir.x() != 0;
    for (int i = 1; i < pts.size(); ++i) {
        const QPointF &p = out.last(), &q = pts[i];
        if (qAbs(p.x() - q.x()) > 0.01 && qAbs(p.y() - q.y()) > 0.01)
            out << (horizontal ? QPointF(q.x(), p.y()) : QPointF(p.x(), q.y()));
        out << q;
        const QPointF &prev = out[out.size() - 2];
        horizontal = qAbs(prev.y() - q.y()) < 0.01 ? false : true;  // next run turns
    }
    return simplifyPolyline(out);
}

namespace {

struct Grid {
    QList<qreal> xs, ys;
    QList<QRectF> blocks;
};

void addUnique(QList<qreal> &v, qreal x) { v.append(x); }  // deduplicated by sortUnique

void sortUnique(QList<qreal> &v)
{
    std::sort(v.begin(), v.end());
    v.erase(std::unique(v.begin(), v.end(), [](qreal a, qreal b) { return qAbs(a - b) < 0.01; }), v.end());
}

int dirIndex(const QPointF &d)
{
    if (d.x() > 0) return 0;
    if (d.x() < 0) return 1;
    if (d.y() > 0) return 2;
    return 3;
}

} // namespace

QList<QPointF> routeOrthogonal(const QPointF &a, const QPointF &dirA, const QPointF &b, const QPointF &dirB,
                               const QList<QRectF> &obstacles, qreal stub, qreal margin)
{
    // Ports that face each other closer than two stubs: the stubs would pass
    // each other and the link would loop around the shapes. Meet half way.
    if (samePoint(dirA, -dirB)) {
        const QPointF ab = b - a;
        const qreal gap = QPointF::dotProduct(ab, dirA);
        const qreal shift = qAbs(ab.x() * dirA.y() - ab.y() * dirA.x());
        if (gap > 0)
            stub = std::min(stub, gap / 2);
        else if (gap > -stub && shift < 0.01)   // shapes (almost) touching: the ports overlap
            return {a, b};
    }
    const QPointF s = a + dirA * stub, e = b + dirB * stub;
    auto fallback = [&] {
        QList<QPointF> pts{a, s};
        if (dirA.x() != 0) {
            const qreal mx = (s.x() + e.x()) / 2;
            pts << QPointF(mx, s.y()) << QPointF(mx, e.y());
        } else {
            const qreal my = (s.y() + e.y()) / 2;
            pts << QPointF(s.x(), my) << QPointF(e.x(), my);
        }
        pts << e << b;
        return simplifyPolyline(pts);
    };

    // NaN, infinite or absurd coordinates (a broken file) make no grid.
    auto usable = [](qreal v) { return std::abs(v) < 1e9; };   // false for NaN
    if (!usable(s.x()) || !usable(s.y()) || !usable(e.x()) || !usable(e.y()))
        return QList<QPointF>{a, b};

    Grid g;
    const QRectF area = QRectF(s, e).normalized().adjusted(-300, -300, 300, 300);
    for (const QRectF &o : obstacles) {
        const QRectF r = o.adjusted(-margin, -margin, margin, margin);
        if (!usable(r.left()) || !usable(r.top()) || !usable(r.right()) || !usable(r.bottom()))
            continue;
        if (!r.intersects(area))
            continue;
        if (r.contains(s) || r.contains(e))
            continue;  // the shape a port sits on (or one touching it): not a wall
        g.blocks << r;
        addUnique(g.xs, r.left()); addUnique(g.xs, r.right());
        addUnique(g.ys, r.top()); addUnique(g.ys, r.bottom());
    }
    addUnique(g.xs, s.x()); addUnique(g.xs, e.x()); addUnique(g.xs, (s.x() + e.x()) / 2);
    addUnique(g.ys, s.y()); addUnique(g.ys, e.y()); addUnique(g.ys, (s.y() + e.y()) / 2);
    sortUnique(g.xs);
    sortUnique(g.ys);
    if (g.xs.size() * g.ys.size() > 40000)
        return fallback();

    const int nx = int(g.xs.size()), ny = int(g.ys.size());
    // Clamped: rounding near the 0.01 merge distance must not give one past the end.
    auto ix = [&](qreal x) {
        return std::clamp(int(std::lower_bound(g.xs.begin(), g.xs.end(), x - 0.01) - g.xs.begin()), 0, nx - 1);
    };
    auto iy = [&](qreal y) {
        return std::clamp(int(std::lower_bound(g.ys.begin(), g.ys.end(), y - 0.01) - g.ys.begin()), 0, ny - 1);
    };
    const int sx = ix(s.x()), sy = iy(s.y()), ex = ix(e.x()), ey = iy(e.y());

    // What the shapes block, worked out once per grid: the point (i, j), the
    // step from it to the right and the step down.
    enum : quint8 { Inside = 1, Right = 2, Down = 4 };
    std::vector<quint8> wall(size_t(nx) * size_t(ny), 0);
    auto after = [](const QList<qreal> &v, qreal x) { return int(std::upper_bound(v.begin(), v.end(), x) - v.begin()); };
    auto upTo = [](const QList<qreal> &v, qreal x) { return int(std::lower_bound(v.begin(), v.end(), x) - v.begin()); };
    for (const QRectF &r : g.blocks) {
        const int i0 = after(g.xs, r.left()), i1 = upTo(g.xs, r.right());   // columns strictly inside: [i0, i1)
        const int j0 = after(g.ys, r.top()), j1 = upTo(g.ys, r.bottom());
        for (int j = j0; j < j1; ++j) {
            for (int i = i0; i < i1; ++i)
                wall[size_t(j) * nx + i] |= Inside;
            for (int i = std::max(0, i0 - 1); i < i1; ++i)
                wall[size_t(j) * nx + i] |= Right;
        }
        for (int j = std::max(0, j0 - 1); j < j1; ++j)
            for (int i = i0; i < i1; ++i)
                wall[size_t(j) * nx + i] |= Down;
    }

    constexpr qreal kBend = 60;
    const int states = nx * ny * 4;
    std::vector<qreal> dist(states, std::numeric_limits<qreal>::max());
    std::vector<int> prev(states, -1);
    auto id = [&](int i, int j, int d) { return (j * nx + i) * 4 + d; };
    using Item = std::pair<qreal, int>;
    std::priority_queue<Item, std::vector<Item>, std::greater<Item>> pq;
    const int d0 = dirIndex(dirA);
    dist[id(sx, sy, d0)] = 0;
    pq.push({0, id(sx, sy, d0)});
    static const int DX[4] = {1, -1, 0, 0}, DY[4] = {0, 0, 1, -1};
    const int wantEnd = dirIndex(-dirB);  // arrive moving into the target port

    int best = -1;
    qreal bestCost = std::numeric_limits<qreal>::max();
    while (!pq.empty()) {
        const auto [c, st] = pq.top();
        pq.pop();
        if (c > dist[st])
            continue;
        const int d = st % 4, cell = st / 4, i = cell % nx, j = cell / nx;
        if (i == ex && j == ey) {
            const qreal total = c + (d == wantEnd ? 0 : kBend);
            if (total < bestCost) { bestCost = total; best = st; }
            continue;
        }
        if (c >= bestCost)
            break;
        for (int nd = 0; nd < 4; ++nd) {
            if ((nd ^ 1) == d && (nd / 2) == (d / 2))
                continue;  // no U-turn on the spot
            const int ni = i + DX[nd], nj = j + DY[nd];
            if (ni < 0 || nj < 0 || ni >= nx || nj >= ny)
                continue;
            if (!(ni == ex && nj == ey) && (wall[size_t(nj) * nx + ni] & Inside))
                continue;
            const size_t from = size_t(std::min(j, nj)) * nx + std::min(i, ni);
            if (wall[from] & (DX[nd] != 0 ? Right : Down))
                continue;
            const qreal len = qAbs(g.xs[ni] - g.xs[i]) + qAbs(g.ys[nj] - g.ys[j]);
            const qreal nc = c + len + (nd == d ? 0 : kBend);
            const int ns = id(ni, nj, nd);
            if (nc < dist[ns]) {
                dist[ns] = nc;
                prev[ns] = st;
                pq.push({nc, ns});
            }
        }
    }
    if (best < 0)
        return fallback();

    QList<QPointF> rev;
    for (int st = best; st >= 0; st = prev[st]) {
        const int cell = st / 4;
        rev << QPointF(g.xs[cell % nx], g.ys[cell / nx]);
    }
    QList<QPointF> pts{a};
    for (auto it = rev.crbegin(); it != rev.crend(); ++it)
        pts << *it;
    pts << b;
    return simplifyPolyline(pts);
}

} // namespace netd
