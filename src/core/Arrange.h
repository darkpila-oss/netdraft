// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// Pure geometry for the Arrange menu (align, distribute, stacking order,
// groups). No GUI dependency, so it is unit-tested on its own.

#include <QHash>
#include <QList>
#include <QPointF>
#include <QRectF>
#include <QSet>
#include <QString>

namespace netd {

enum class Align { Left, HCenter, Right, Top, VCenter, Bottom };
enum class Distribute { Horizontal, Vertical };
enum class Restack { ToFront, Forward, Backward, ToBack };

// Offset to add to each rect so that all of them line up on the edge or
// centre of their common bounding box.
QList<QPointF> alignOffsets(const QList<QRectF> &rects, Align how);

// Offset to add to each rect so that the gaps between neighbours become equal.
// The two outermost rects stay where they are. Fewer than 3 rects: no change.
QList<QPointF> distributeOffsets(const QList<QRectF> &rects, Distribute how);

// Offset to add to each rect so that consecutive rects (sorted by position)
// are exactly `gap` apart. The first rect stays where it is.
QList<QPointF> spacingOffsets(const QList<QRectF> &rects, Distribute how, qreal gap);

// `order` lists items bottom to top; returns the new bottom-to-top order after
// moving the items in `selected`, keeping their relative order.
QList<int> restack(const QList<int> &order, const QSet<int> &selected, Restack how);

// Follows parent links up to the outermost group. `parentOf` maps a group id
// to its parent ("" at top level). Returns `group` itself if it has no parent.
QString outermostGroup(const QHash<QString, QString> &parentOf, const QString &group);

} // namespace netd
