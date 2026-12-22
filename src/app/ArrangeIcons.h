// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QIcon>
#include <QString>

namespace netd {

// Small, original line icons for the Arrange toolbar, painted in code so the
// app carries no third-party artwork.
enum class ArrangeIcon {
    AlignLeft, AlignHCenter, AlignRight, AlignTop, AlignVCenter, AlignBottom,
    DistributeH, DistributeV, ToFront, ToBack, Group, Ungroup, Notes,
};

QIcon arrangeIcon(ArrangeIcon kind);

// Icons of the drawing tools: one per shape of DrawShapes.h, and the lines.
QIcon drawShapeIcon(const QString &shape);
enum class DrawToolIcon { Line, Polyline, Freehand };
QIcon drawToolIcon(DrawToolIcon kind);

} // namespace netd
