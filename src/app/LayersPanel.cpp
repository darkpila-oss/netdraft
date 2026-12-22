// SPDX-License-Identifier: GPL-3.0-or-later
#include "app/LayersPanel.h"
#include "canvas/DiagramScene.h"

#include <QHeaderView>
#include <QInputDialog>
#include <QMessageBox>
#include <QPointer>
#include <QPushButton>
#include <QToolBar>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace netd {

enum Column { Name, Visible, Locked, Print, Active };

LayersPanel::LayersPanel(DiagramScene *scene, QWidget *parent) : QWidget(parent)
{
    auto *tools = new QToolBar(this);
    tools->setToolButtonStyle(Qt::ToolButtonTextOnly);
    tools->addAction(tr("Add"), this, &LayersPanel::addLayer);
    tools->addAction(tr("Rename"), this, &LayersPanel::renameLayer);
    tools->addAction(tr("Delete"), this, &LayersPanel::deleteLayer);
    tools->addSeparator();
    QAction *assign = tools->addAction(tr("Move Selection Here"), this, [this] {
        m_scene->assignSelectionToLayer(currentId());
    });
    assign->setToolTip(tr("Put the selected objects on the highlighted layer"));

    m_tree = new QTreeWidget(this);
    m_tree->setRootIsDecorated(false);
    m_tree->setHeaderLabels({tr("Layer"), tr("Show"), tr("Lock"), tr("Print"), tr("Active")});
    m_tree->header()->setSectionResizeMode(Name, QHeaderView::Stretch);
    for (int c = Visible; c <= Active; ++c)
        m_tree->header()->setSectionResizeMode(c, QHeaderView::ResizeToContents);
    m_tree->setToolTip(tr("Active: new shapes go on this layer. Lock: shapes can't be selected or moved."));
    connect(m_tree, &QTreeWidget::itemChanged, this, &LayersPanel::itemChanged);
    connect(m_tree, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem *, int col) {
        if (col == Name) renameLayer();
    });

    auto *lay = new QVBoxLayout(this);
    lay->addWidget(tools);
    lay->addWidget(m_tree);
    setScene(scene);
}

void LayersPanel::setScene(DiagramScene *scene)
{
    if (m_scene)
        disconnect(m_scene, nullptr, this, nullptr);
    m_scene = scene;
    connect(scene, &DiagramScene::layersChanged, this, &LayersPanel::refresh);
    connect(scene, &DiagramScene::documentChanged, this, &LayersPanel::refresh);
    refresh();
}

QString LayersPanel::currentId() const
{
    QTreeWidgetItem *it = m_tree->currentItem();
    return it ? it->data(Name, Qt::UserRole).toString() : QString();
}

void LayersPanel::refresh()
{
    m_updating = true;
    const QString cur = currentId();
    m_tree->clear();
    // First row: objects on no layer (always shown); it can be the active one.
    auto *none = new QTreeWidgetItem(m_tree, {tr("(no layer)")});
    none->setData(Name, Qt::UserRole, QString());
    none->setCheckState(Active, m_scene->activeLayer().isEmpty() ? Qt::Checked : Qt::Unchecked);
    QFont it = none->font(Name);
    it.setItalic(true);
    none->setFont(Name, it);
    for (const Layer &l : m_scene->layers()) {
        auto *row = new QTreeWidgetItem(m_tree, {l.name});
        row->setData(Name, Qt::UserRole, l.id);
        row->setCheckState(Visible, l.visible ? Qt::Checked : Qt::Unchecked);
        row->setCheckState(Locked, l.locked ? Qt::Checked : Qt::Unchecked);
        row->setCheckState(Print, l.printable ? Qt::Checked : Qt::Unchecked);
        row->setCheckState(Active, m_scene->activeLayer() == l.id ? Qt::Checked : Qt::Unchecked);
        if (l.id == cur)
            m_tree->setCurrentItem(row);
    }
    m_updating = false;
}

void LayersPanel::itemChanged(QTreeWidgetItem *item, int column)
{
    if (m_updating)
        return;
    const QString id = item->data(Name, Qt::UserRole).toString();
    if (column == Active) {
        m_scene->setActiveLayer(item->checkState(Active) == Qt::Checked ? id : QString());
        refresh();
        return;
    }
    QList<Layer> layers = m_scene->layers();
    for (Layer &l : layers)
        if (l.id == id) {
            l.visible = item->checkState(Visible) == Qt::Checked;
            l.locked = item->checkState(Locked) == Qt::Checked;
            l.printable = item->checkState(Print) == Qt::Checked;
        }
    if (layers.size() == m_scene->layers().size() && !id.isEmpty())
        m_scene->setLayers(layers);
}

// An AI assistant may change the page or its layers while these dialogs are
// open: the layers are read again afterwards, from the page they belong to.
void LayersPanel::addLayer()
{
    const QPointer<DiagramScene> scene = m_scene;
    bool ok = false;
    const QString name = QInputDialog::getText(this, tr("Add layer"), tr("Name:"), QLineEdit::Normal,
                                               tr("Layer %1").arg(m_scene->layers().size() + 1), &ok).trimmed();
    if (!ok || name.isEmpty() || !scene)
        return;
    QList<Layer> layers = scene->layers();
    Layer l;
    l.id = Document::newId();
    l.name = name;
    layers << l;
    scene->setLayers(layers);
}

void LayersPanel::renameLayer()
{
    const QString id = currentId();
    if (id.isEmpty())
        return;
    const QPointer<DiagramScene> scene = m_scene;
    QString old;
    for (const Layer &l : scene->layers())
        if (l.id == id)
            old = l.name;
    bool ok = false;
    const QString name = QInputDialog::getText(this, tr("Rename layer"), tr("Name:"), QLineEdit::Normal, old, &ok).trimmed();
    if (!ok || name.isEmpty() || name == old || !scene)
        return;
    QList<Layer> layers = scene->layers();
    for (Layer &l : layers)
        if (l.id == id)
            l.name = name;
    scene->setLayers(layers);
}

void LayersPanel::deleteLayer()
{
    const QString id = currentId();
    if (id.isEmpty())
        return;
    const QPointer<DiagramScene> scene = m_scene;
    if (QMessageBox::question(this, tr("Delete layer"),
                              tr("Delete the layer? Its objects stay on the page, on no layer."))
            != QMessageBox::Yes
        || !scene)
        return;
    QList<Layer> layers = scene->layers();
    layers.erase(std::remove_if(layers.begin(), layers.end(), [&](const Layer &l) { return l.id == id; }),
                 layers.end());
    scene->setLayers(layers);
}

} // namespace netd
