// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/Document.h"

#include <QWidget>
#include <functional>

class QLabel;
class QStackedWidget;
class QTableWidget;
class QTabWidget;
class QTreeWidget;
class QPushButton;

namespace netd {

class DiagramScene;
class NodeItem;
class LinkItem;
struct Attachment;
struct Relation;

// Files, links and relations of the selected device or link:
//  - Files & Links: files kept inside the drawing (config backups, datasheets,
//    photos) and links to documentation (web pages, wiki, paths). Drop files
//    on the list to add them; double-click opens.
//  - Relations (devices only): "depends on", "protected by"… another device,
//    on any page, plus the relations other devices have towards this one.
class AttachmentsPanel : public QWidget {
    Q_OBJECT
public:
    using DrawingFn = std::function<Drawing()>;
    AttachmentsPanel(DiagramScene *scene, DrawingFn drawing, QWidget *parent = nullptr);
    void setScene(DiagramScene *scene);

    // Writes an embedded file to a temporary folder and opens it; opens links.
    static void openAttachment(const Attachment &a, QWidget *parent);

signals:
    void showItem(int page, const QString &id);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void refresh();
    QVariantMap props() const;
    QString targetId() const;   // the device or link shown
    void commit(const QVariantMap &props);
    void fillFiles();
    void fillRelations();
    void commitRelations();

    void addFiles(const QStringList &paths);
    void addFile();
    void addLink();
    void editAttachment();
    void openCurrent();
    void saveCurrent();
    void removeAttachment();
    void addRelation();
    void removeRelation();
    void goToRelation();

    DiagramScene *m_scene;
    DrawingFn m_drawing;
    NodeItem *m_node = nullptr;
    LinkItem *m_link = nullptr;
    bool m_filling = false;
    QList<std::pair<int, Node>> m_allNodes;   // page, node

    QLabel *m_header;
    QStackedWidget *m_stack;
    QWidget *m_none;
    QTabWidget *m_tabs;
    QTreeWidget *m_files;
    QPushButton *m_open, *m_save, *m_edit, *m_remove;
    QWidget *m_relPage;
    QTableWidget *m_relations;
    QPushButton *m_relRemove, *m_relGo;
    QLabel *m_incoming;
};

} // namespace netd
