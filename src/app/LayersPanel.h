// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QWidget>

class QTreeWidget;
class QTreeWidgetItem;

namespace netd {

class DiagramScene;

// Layers of the current page: show/hide, lock, printable, the active layer
// for new shapes, and moving the selection to a layer.
class LayersPanel : public QWidget {
    Q_OBJECT
public:
    LayersPanel(DiagramScene *scene, QWidget *parent = nullptr);
    void setScene(DiagramScene *scene);

private:
    void refresh();
    void itemChanged(QTreeWidgetItem *item, int column);
    void addLayer();
    void renameLayer();
    void deleteLayer();
    QString currentId() const;

    DiagramScene *m_scene = nullptr;
    QTreeWidget *m_tree;
    bool m_updating = false;
};

} // namespace netd
