// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QDialog>
#include <QPointF>
#include <QSet>
#include <QStringList>

class QTableWidget;
class QSlider;
class QLabel;
class QScrollArea;

namespace netd {

struct Stencil;
class PortCanvas;

// Places a shape's connection points by hand, on the ports drawn in its picture:
// click to add, drag to move (Shift keeps the line), Delete to remove,
// double-click to name. "Row of ports" fills the gap between two points, so a
// 48-port switch takes four clicks. Names become the link's interface names.
class PortEditor : public QDialog {
    Q_OBJECT
public:
    PortEditor(const Stencil &stencil, QWidget *parent = nullptr);
    QList<QPointF> ports() const { return m_ports; }
    QStringList names() const { return m_names; }
    // Opens the editor for a shape of the library and saves on OK.
    static bool editStencil(const QString &fullId, QWidget *parent);

private:
    friend class PortCanvas;
    void refreshTable();
    void selectionFromTable();
    void rowOfPorts();
    void deleteSelected();
    void sortPorts();
    void renamePort(int index);
    void changed();

    const Stencil &m_stencil;
    QList<QPointF> m_ports;
    QStringList m_names;
    QSet<int> m_selected;
    PortCanvas *m_canvas;
    QScrollArea *m_scroll;
    QTableWidget *m_table;
    QLabel *m_status;
    bool m_updating = false;
};

} // namespace netd
