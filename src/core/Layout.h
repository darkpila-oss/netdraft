// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QHash>
#include <QList>
#include <QPair>
#include <QPointF>
#include <QSizeF>
#include <QString>

namespace netd {

struct LayoutNode {
    QString id;
    QSizeF size{64, 64};
    int rank = 4;   // preferred tier: lower goes higher up (see typeRank)
};

// Tier for a device type, from its stencil id or type text:
// cloud/internet 0, firewall 1, router 2, switch 3, everything else 4.
int typeRank(const QString &stencilOrType);

// Top-down hierarchical layout (Sugiyama-style): tiers from the top-ranked
// devices of each connected part, crossings reduced by barycentre sweeps,
// parts side by side. Returns the top-left of each node, starting at `origin`.
QHash<QString, QPointF> layeredLayout(const QList<LayoutNode> &nodes, const QList<QPair<QString, QString>> &edges,
                                      const QPointF &origin = {}, qreal hGap = 60, qreal vGap = 90);

} // namespace netd
