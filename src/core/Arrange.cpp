// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/Arrange.h"

#include <algorithm>
#include <numeric>

namespace netd {

QList<QPointF> alignOffsets(const QList<QRectF> &rects, Align how)
{
    QList<QPointF> out;
    if (rects.isEmpty())
        return out;
    QRectF box = rects.first();
    for (const QRectF &r : rects)
        box = box.united(r);
    for (const QRectF &r : rects) {
        QPointF d;
        switch (how) {
        case Align::Left:    d.setX(box.left() - r.left()); break;
        case Align::HCenter: d.setX(box.center().x() - r.center().x()); break;
        case Align::Right:   d.setX(box.right() - r.right()); break;
        case Align::Top:     d.setY(box.top() - r.top()); break;
        case Align::VCenter: d.setY(box.center().y() - r.center().y()); break;
        case Align::Bottom:  d.setY(box.bottom() - r.bottom()); break;
        }
        out.append(d);
    }
    return out;
}

QList<QPointF> distributeOffsets(const QList<QRectF> &rects, Distribute how)
{
    QList<QPointF> out(rects.size(), QPointF());
    if (rects.size() < 3)
        return out;
    const bool horiz = how == Distribute::Horizontal;
    auto start = [horiz](const QRectF &r) { return horiz ? r.left() : r.top(); };
    auto length = [horiz](const QRectF &r) { return horiz ? r.width() : r.height(); };

    QList<int> idx(rects.size());
    std::iota(idx.begin(), idx.end(), 0);
    std::stable_sort(idx.begin(), idx.end(), [&](int a, int b) {
        const qreal ca = start(rects[a]) + length(rects[a]) / 2;
        const qreal cb = start(rects[b]) + length(rects[b]) / 2;
        return ca < cb;
    });

    const QRectF &first = rects[idx.first()], &last = rects[idx.last()];
    const qreal span = start(last) + length(last) - start(first);
    qreal total = 0;
    for (const QRectF &r : rects)
        total += length(r);
    const qreal gap = (span - total) / (rects.size() - 1);

    qreal cursor = start(first) + length(first) + gap;
    for (int k = 1; k < idx.size() - 1; ++k) {
        const QRectF &r = rects[idx[k]];
        const qreal delta = cursor - start(r);
        out[idx[k]] = horiz ? QPointF(delta, 0) : QPointF(0, delta);
        cursor += length(r) + gap;
    }
    return out;
}

QList<QPointF> spacingOffsets(const QList<QRectF> &rects, Distribute how, qreal gap)
{
    QList<QPointF> out(rects.size(), QPointF());
    if (rects.size() < 2)
        return out;
    const bool horiz = how == Distribute::Horizontal;
    QList<int> idx(rects.size());
    std::iota(idx.begin(), idx.end(), 0);
    std::stable_sort(idx.begin(), idx.end(), [&](int a, int b) {
        return horiz ? rects[a].center().x() < rects[b].center().x()
                     : rects[a].center().y() < rects[b].center().y();
    });
    const QRectF &first = rects[idx.first()];
    qreal cursor = (horiz ? first.right() : first.bottom()) + gap;
    for (int k = 1; k < idx.size(); ++k) {
        const QRectF &r = rects[idx[k]];
        const qreal delta = cursor - (horiz ? r.left() : r.top());
        out[idx[k]] = horiz ? QPointF(delta, 0) : QPointF(0, delta);
        cursor += (horiz ? r.width() : r.height()) + gap;
    }
    return out;
}

QList<int> restack(const QList<int> &order, const QSet<int> &selected, Restack how)
{
    QList<int> out = order;
    switch (how) {
    case Restack::ToFront:
    case Restack::ToBack: {
        QList<int> sel, rest;
        for (int i : order)
            (selected.contains(i) ? sel : rest).append(i);
        out = how == Restack::ToFront ? rest + sel : sel + rest;
        break;
    }
    case Restack::Forward:
        for (int i = int(out.size()) - 2; i >= 0; --i)
            if (selected.contains(out[i]) && !selected.contains(out[i + 1]))
                std::swap(out[i], out[i + 1]);
        break;
    case Restack::Backward:
        for (int i = 1; i < out.size(); ++i)
            if (selected.contains(out[i]) && !selected.contains(out[i - 1]))
                std::swap(out[i], out[i - 1]);
        break;
    }
    return out;
}

QString outermostGroup(const QHash<QString, QString> &parentOf, const QString &group)
{
    QString g = group;
    for (int guard = 0; guard < 64 && !g.isEmpty(); ++guard) {
        const QString p = parentOf.value(g);
        if (p.isEmpty())
            return g;
        g = p;
    }
    return g;
}

} // namespace netd
