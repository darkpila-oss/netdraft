// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/Layout.h"

#include <QSet>
#include <algorithm>
#include <cmath>

namespace netd {

int typeRank(const QString &s)
{
    const QString t = s.toLower();
    auto has = [&t](std::initializer_list<const char *> words) {
        for (const char *w : words)
            if (t.contains(QLatin1String(w)))
                return true;
        return false;
    };
    if (has({"cloud", "internet", "wan", "isp", "mpls"})) return 0;
    if (has({"firewall", "fw", "utm", "ngfw", "asa", "fortigate", "palo"})) return 1;
    if (has({"router", "gateway", "l3", "rtr", "core"})) return 2;
    if (has({"switch", "sw", "l2", "hub", "access-point", "wlc"})) return 3;
    return 4;
}

QHash<QString, QPointF> layeredLayout(const QList<LayoutNode> &nodes, const QList<QPair<QString, QString>> &edges,
                                      const QPointF &origin, qreal hGap, qreal vGap)
{
    QHash<QString, int> idx;
    for (int i = 0; i < nodes.size(); ++i)
        idx.insert(nodes[i].id, i);
    const int n = int(nodes.size());
    QList<QList<int>> adj(n);
    for (const auto &e : edges) {
        const int a = idx.value(e.first, -1), b = idx.value(e.second, -1);
        if (a < 0 || b < 0 || a == b)
            continue;
        if (!adj[a].contains(b)) adj[a] << b;
        if (!adj[b].contains(a)) adj[b] << a;
    }

    // Connected parts, biggest first; lone devices are collected in a grid at the end.
    QList<int> comp(n, -1);
    QList<QList<int>> parts;
    QList<int> loners;
    for (int s = 0; s < n; ++s) {
        if (comp[s] >= 0)
            continue;
        if (adj[s].isEmpty()) {
            comp[s] = -2;
            loners << s;
            continue;
        }
        QList<int> part{s};
        comp[s] = int(parts.size());
        for (int k = 0; k < part.size(); ++k)
            for (int m : adj[part[k]])
                if (comp[m] < 0) {
                    comp[m] = int(parts.size());
                    part << m;
                }
        parts << part;
    }
    std::stable_sort(parts.begin(), parts.end(), [](const QList<int> &a, const QList<int> &b) { return a.size() > b.size(); });

    QHash<QString, QPointF> out;
    qreal x0 = origin.x();
    for (const QList<int> &part : parts) {
        // Tiers: distance from the top-ranked devices of this part.
        int best = nodes[part.first()].rank;
        for (int v : part) best = std::min(best, nodes[v].rank);
        QHash<int, int> tier;
        QList<int> queue;
        for (int v : part)
            if (nodes[v].rank == best) {
                tier.insert(v, 0);
                queue << v;
            }
        for (int k = 0; k < queue.size(); ++k)
            for (int m : adj[queue[k]])
                if (!tier.contains(m)) {
                    tier.insert(m, tier[queue[k]] + 1);
                    queue << m;
                }
        int depth = 0;
        for (int v : part) depth = std::max(depth, tier[v]);
        QList<QList<int>> rows(depth + 1);
        for (int v : queue)   // BFS order is a good first ordering
            rows[tier[v]] << v;

        // Fewer crossings: order each row by the mean position of its neighbours
        // in the row above (down sweeps) or below (up sweeps).
        QHash<int, qreal> pos;
        auto renumber = [&] {
            for (const QList<int> &r : rows)
                for (int i = 0; i < r.size(); ++i)
                    pos[r[i]] = i;
        };
        renumber();
        for (int sweep = 0; sweep < 6; ++sweep) {
            const bool down = sweep % 2 == 0;
            for (int ri = down ? 1 : depth - 1; down ? ri <= depth : ri >= 0; ri += down ? 1 : -1) {
                const int ref = down ? ri - 1 : ri + 1;
                QHash<int, qreal> key;
                for (int v : rows[ri]) {
                    qreal sum = 0;
                    int cnt = 0;
                    for (int m : adj[v])
                        if (tier.value(m) == ref) {
                            sum += pos[m];
                            ++cnt;
                        }
                    key[v] = cnt ? sum / cnt : pos[v];
                }
                std::stable_sort(rows[ri].begin(), rows[ri].end(), [&key](int a, int b) { return key[a] < key[b]; });
                for (int i = 0; i < rows[ri].size(); ++i)
                    pos[rows[ri][i]] = i;
            }
        }

        // Coordinates: rows centred on the widest one.
        QList<qreal> widths, heights;
        qreal maxW = 0;
        for (const QList<int> &r : rows) {
            qreal w = 0, h = 0;
            for (int v : r) {
                w += nodes[v].size.width();
                h = std::max(h, nodes[v].size.height());
            }
            w += hGap * std::max<qsizetype>(0, r.size() - 1);
            widths << w;
            heights << h;
            maxW = std::max(maxW, w);
        }
        qreal y = origin.y();
        for (int ri = 0; ri <= depth; ++ri) {
            qreal x = x0 + (maxW - widths[ri]) / 2;
            for (int v : rows[ri]) {
                const QSizeF sz = nodes[v].size;
                out.insert(nodes[v].id, QPointF(x, y + (heights[ri] - sz.height()) / 2));
                x += sz.width() + hGap;
            }
            y += heights[ri] + vGap;
        }
        x0 += maxW + hGap * 2;
    }

    if (!loners.isEmpty()) {
        const int cols = int(std::ceil(std::sqrt(double(loners.size()))));
        qreal cell = 0;
        for (int v : loners)
            cell = std::max({cell, nodes[v].size.width(), nodes[v].size.height()});
        for (int i = 0; i < loners.size(); ++i) {
            const int v = loners[i];
            out.insert(nodes[v].id, QPointF(x0 + (i % cols) * (cell + hGap), origin.y() + (i / cols) * (cell + vGap)));
        }
    }
    return out;
}

} // namespace netd
