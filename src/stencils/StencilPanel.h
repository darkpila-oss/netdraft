// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QSet>
#include <QWidget>

class QComboBox;
class QLineEdit;
class QTreeWidgetItem;

namespace netd {

class ShapeTree;

// The shape palette: libraries, their groups and shapes, as a tree.
// - Drag a shape onto the page to add it.
// - Drag shapes between groups, or groups up and down, to reorganise a library.
// - Search by name, group, keywords, description and metadata ("vendor:aruba").
// - Import your own SVG/PNG/JPG pictures or Visio stencils (.vssx).
// - "My groups" on top: groups of your own, filled by dragging shapes (or whole
//   groups) from any library; shapes move between them by dragging too.
// - Right-click: shape properties and metadata, new/rename/delete group.
class StencilPanel : public QWidget {
    Q_OBJECT
public:
    explicit StencilPanel(QWidget *parent = nullptr);
    void reload();
    void importFiles();
    void setSearch(const QString &text);
    void editShape(const QString &fullId);
    // Imports files into the user's libraries; returns a summary for the user.
    static QString importPaths(const QStringList &paths, QStringList *addedIds = nullptr);

private:
    void contextMenu(const QPoint &pos);
    void applyFilter();
    void newGroup(const QString &libId);
    void renameGroup(const QString &libId, const QString &group);
    void deleteGroup(const QString &libId, const QString &group);
    void saveArrangement(const QString &libId);
    void addToPersonal(const QString &group, const QStringList &ids, const QString &suggested);
    void removeFromPersonal(const QString &group, const QStringList &ids);

    ShapeTree *m_tree;
    QComboBox *m_libraries;
    QLineEdit *m_search;
    QSet<QString> m_collapsed;   // "lib" or "lib/group" keys the user closed
};

} // namespace netd
