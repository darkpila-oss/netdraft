// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QWidget>

class QLineEdit;
class QLabel;
class QFormLayout;
class QTableWidget;
class QGroupBox;

namespace netd {

class DiagramScene;
class LabelEdit;
class NodeItem;
class LinkItem;
class AnnotationItem;

// Edits the label and network properties of the selected device or link:
// standard fields, the interface table (name, IP, VLAN, description) and
// custom fields of your own.
class PropertiesPanel : public QWidget {
    Q_OBJECT
public:
    PropertiesPanel(DiagramScene *scene, QWidget *parent = nullptr);
    ~PropertiesPanel() override;
    void setScene(DiagramScene *scene);   // follow another page

private:
    void refresh();
    void commit();
    void commitTables();
    void fillTables(const QVariantMap &props);
    QVariantMap tableProps(QVariantMap props) const;

    struct Field { QString key; QLineEdit *edit; };

    DiagramScene *m_scene;
    NodeItem *m_node = nullptr;
    LinkItem *m_link = nullptr;
    AnnotationItem *m_ann = nullptr;
    QLabel *m_title;
    LabelEdit *m_label;
    QList<Field> m_nodeFields, m_linkFields;
    QWidget *m_nodeBox, *m_linkBox;
    QGroupBox *m_ifBox, *m_customBox;
    QTableWidget *m_ifTable, *m_customTable;
    bool m_filling = false;
    bool m_committing = false;   // pushing our own edit
};

} // namespace netd
