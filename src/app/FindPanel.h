// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/Document.h"

#include <QWidget>
#include <functional>

class QLineEdit;
class QTreeWidget;
class QLabel;
class QTimer;

namespace netd {

// Finds text in labels, properties, interfaces, notes and text boxes on every
// page. Activating a result goes to the page and selects the item.
class FindPanel : public QWidget {
    Q_OBJECT
public:
    explicit FindPanel(std::function<Drawing()> source, QWidget *parent = nullptr);
    void focusSearch();
    void search();

signals:
    void resultActivated(int page, const QString &itemId);

private:
    std::function<Drawing()> m_source;
    QLineEdit *m_edit;
    QTreeWidget *m_tree;
    QLabel *m_status;
    QTimer *m_timer;
};

} // namespace netd
