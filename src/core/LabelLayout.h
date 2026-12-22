// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// Placement of labels (link names, interface names) so that they do not cover
// each other, devices or other lines. Pure geometry, unit-tested: the canvas
// builds the candidate positions, this picks one per label.

#include <QLineF>
#include <QList>
#include <QRectF>

namespace netd {

struct LabelCandidate {
    QRectF rect;       // where the label would be drawn, scene units
    qreal cost = 0;    // preference: 0 = where it belongs best
};

struct LabelToPlace {
    QList<LabelCandidate> candidates;   // at least one; a single one = fixed label
    int owner = -1;                     // lines with the same owner are not counted as covered
};

struct LabelProblem {
    QList<QRectF> obstacles;            // device icons, their names, text boxes
    QList<QLineF> lines;                // drawn lines (links), as straight segments
    QList<int> lineOwner;               // owner of each line, same order (-1 = none)
    QList<LabelToPlace> labels;
};

// Penalties of the cost function, exposed for tests.
struct LabelWeights {
    qreal labelOverlap = 1000;     // two labels touching
    qreal labelArea = 4;           // ... per square unit of overlap
    qreal obstacleOverlap = 400;   // label on a device or text
    qreal obstacleArea = 1;
    qreal lineCross = 40;          // label covering another link's line
};

// Index of the chosen candidate for each label. Greedy start (most constrained
// labels first), then a few passes where each label moves to its best spot
// given the others, until nothing improves.
QList<int> placeLabels(const LabelProblem &problem, const LabelWeights &w = {});

// Total cost of a choice (for tests and to tell whether anything improved).
qreal labelLayoutCost(const LabelProblem &problem, const QList<int> &choice, const LabelWeights &w = {});

// Whether segment `l` passes through rectangle `r` (touching the border counts).
bool lineIntersectsRect(const QLineF &l, const QRectF &r);

} // namespace netd
