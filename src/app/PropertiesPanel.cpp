// SPDX-License-Identifier: GPL-3.0-or-later
#include "app/PropertiesPanel.h"
#include "app/LabelEdit.h"
#include "core/DrawShapes.h"
#include "canvas/AnnotationItem.h"
#include "canvas/Commands.h"
#include "canvas/DiagramScene.h"
#include "canvas/LinkItem.h"
#include "canvas/NodeItem.h"
#include "core/NetworkData.h"

#include <QFormLayout>
#include <QGroupBox>
#include <QHeaderView>
#include <QPushButton>
#include <QTableWidget>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QUndoStack>
#include <QVBoxLayout>

namespace netd {

PropertiesPanel::PropertiesPanel(DiagramScene *scene, QWidget *parent)
    : QWidget(parent), m_scene(scene)
{
    m_title = new QLabel(this);
    QFont f = m_title->font();
    f.setBold(true);
    m_title->setFont(f);
    m_label = new LabelEdit(this);
    m_label->setToolTip(tr("Enter confirms, Shift+Enter starts a new line"));

    auto makeBox = [this](QList<Field> &fields, const QList<QPair<QString, QString>> &spec) {
        auto *box = new QWidget(this);
        auto *form = new QFormLayout(box);
        form->setContentsMargins(0, 0, 0, 0);
        for (const auto &[key, caption] : spec) {
            auto *e = new QLineEdit(box);
            connect(e, &QLineEdit::editingFinished, this, &PropertiesPanel::commit);
            form->addRow(caption, e);
            fields.append({key, e});
        }
        return box;
    };
    m_nodeBox = makeBox(m_nodeFields, {{"hostname", tr("Hostname")},
                                       {"vendor", tr("Vendor")},
                                       {"model", tr("Model")},
                                       {"mgmtIp", tr("Management IP")}});
    m_linkBox = makeBox(m_linkFields, {{"fromIf", tr("From interface")},
                                       {"toIf", tr("To interface")},
                                       {"speed", tr("Speed")},
                                       {"vlan", tr("VLAN")}});

    auto *top = new QFormLayout;
    top->addRow(tr("Label"), m_label);
    connect(m_label, &LabelEdit::editingFinished, this, &PropertiesPanel::commit);

    // A table with + / − buttons, committed on every cell edit.
    auto makeTable = [this](const QString &title, const QStringList &cols, QGroupBox *&box) {
        box = new QGroupBox(title, this);
        auto *t = new QTableWidget(0, int(cols.size()), box);
        t->setHorizontalHeaderLabels(cols);
        t->horizontalHeader()->setStretchLastSection(true);
        t->horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive);
        t->verticalHeader()->hide();
        t->verticalHeader()->setDefaultSectionSize(22);
        t->setSelectionBehavior(QAbstractItemView::SelectRows);
        t->setMinimumHeight(90);
        // Queued: the commit rebuilds the table, which must not happen inside its own signal.
        connect(t, &QTableWidget::itemChanged, this, [this] {
            if (!m_filling) QMetaObject::invokeMethod(this, &PropertiesPanel::commitTables, Qt::QueuedConnection);
        });
        auto *add = new QPushButton(QStringLiteral("+"), box);
        auto *del = new QPushButton(QStringLiteral("−"), box);
        add->setToolTip(tr("Add a row"));
        del->setToolTip(tr("Remove the selected row"));
        add->setMaximumWidth(28);
        del->setMaximumWidth(28);
        connect(add, &QPushButton::clicked, this, [this, t] {
            m_filling = true;
            t->insertRow(t->rowCount());
            for (int c = 0; c < t->columnCount(); ++c)
                t->setItem(t->rowCount() - 1, c, new QTableWidgetItem);
            m_filling = false;
            t->setCurrentCell(t->rowCount() - 1, 0);
            t->editItem(t->item(t->rowCount() - 1, 0));
        });
        connect(del, &QPushButton::clicked, this, [this, t] {
            if (t->currentRow() < 0) return;
            t->removeRow(t->currentRow());
            commitTables();
        });
        auto *v = new QVBoxLayout(box);
        v->setContentsMargins(4, 4, 4, 4);
        v->addWidget(t);
        auto *h = new QHBoxLayout;
        h->addWidget(add);
        h->addWidget(del);
        h->addStretch();
        v->addLayout(h);
        return t;
    };
    m_ifTable = makeTable(tr("Interfaces"), {tr("Interface"), tr("IP address"), tr("VLAN"), tr("Description")}, m_ifBox);
    m_customTable = makeTable(tr("Custom fields"), {tr("Field"), tr("Value")}, m_customBox);
    m_customBox->setToolTip(tr("Your own fields (serial number, rack, contract…). They are searched and exported."));

    auto *lay = new QVBoxLayout(this);
    lay->addWidget(m_title);
    lay->addLayout(top);
    lay->addWidget(m_nodeBox);
    lay->addWidget(m_linkBox);
    lay->addWidget(m_ifBox, 2);
    lay->addWidget(m_customBox, 1);
    lay->addStretch();

    m_scene = nullptr;
    setScene(scene);
}

PropertiesPanel::~PropertiesPanel()
{
    // Closing takes the focus from the field being edited, which then asks to
    // commit: too late, our own members are already gone by then.
    for (QObject *child : findChildren<QObject *>())
        child->disconnect(this);
}

void PropertiesPanel::setScene(DiagramScene *scene)
{
    if (m_scene)
        disconnect(m_scene, nullptr, this, nullptr);
    m_scene = scene;
    connect(scene, &QGraphicsScene::selectionChanged, this, &PropertiesPanel::refresh);
    connect(scene, &DiagramScene::documentChanged, this, &PropertiesPanel::refresh);
    // The page is about to be emptied: forget the items before they go (a queued
    // commitTables must not reach them).
    connect(scene, &DiagramScene::aboutToClear, this, [this] {
        m_node = nullptr;
        m_link = nullptr;
        m_ann = nullptr;
    });
    refresh();
}

void PropertiesPanel::refresh()
{
    if (m_committing)
        return;   // our own edit: the fields already show it (and a cell may be open)
    m_node = nullptr;
    m_link = nullptr;
    m_ann = nullptr;
    const auto sel = m_scene->selectedItems();
    if (sel.size() == 1) {
        if (sel.first()->type() == NodeItem::Type)
            m_node = static_cast<NodeItem *>(sel.first());
        else if (sel.first()->type() == LinkItem::Type)
            m_link = static_cast<LinkItem *>(sel.first());
        else if (sel.first()->type() == AnnotationItem::Type)
            m_ann = static_cast<AnnotationItem *>(sel.first());
    }
    // A callout showing a note has no text of its own.
    // and multi-line text is edited with a double-click on the page.
    m_label->setEnabled(m_node || m_link
                        || (m_ann && m_ann->data().noteIndex < 0 && !m_ann->data().text.contains('\n')));
    m_nodeBox->setVisible(m_node);
    m_linkBox->setVisible(m_link);
    m_ifBox->setVisible(m_node);
    m_customBox->setVisible(m_node || m_link);

    QString label;
    QVariantMap props;
    if (m_node) {
        m_title->setText(tr("Device"));
        label = m_node->data().label;
        props = m_node->data().properties;
    } else if (m_link) {
        m_title->setText(tr("Link"));
        label = m_link->data().label;
        props = m_link->data().properties;
    } else if (m_ann) {
        if (m_ann->kind() == QLatin1String("shape"))
            m_title->setText(drawShapeName(m_ann->data().shape));
        else if (m_ann->isPath())
            m_title->setText(m_ann->data().closed ? tr("Polygon") : tr("Line"));
        else
            m_title->setText(m_ann->isContainer() ? tr("Container") : m_ann->isCallout() ? tr("Callout") : tr("Text box"));
        label = m_ann->data().text;
    } else {
        m_title->setText(sel.isEmpty() ? tr("Nothing selected") : tr("%1 items selected").arg(sel.size()));
    }
    m_label->setMultiLine(!m_ann);
    m_label->setText(label);
    for (const Field &fd : (m_node ? m_nodeFields : m_linkFields))
        fd.edit->setText(props.value(fd.key).toString());
    if (m_node || m_link)
        fillTables(props);
}

void PropertiesPanel::fillTables(const QVariantMap &props)
{
    m_filling = true;
    auto row = [](QTableWidget *t, const QStringList &cells) {
        const int r = t->rowCount();
        t->insertRow(r);
        for (int c = 0; c < cells.size(); ++c)
            t->setItem(r, c, new QTableWidgetItem(cells[c]));
    };
    m_ifTable->setRowCount(0);
    for (const Interface &i : interfacesOf(props))
        row(m_ifTable, {i.name, i.ip, i.vlan, i.description});
    m_customTable->setRowCount(0);
    const QStringList &standard = m_node ? standardNodeKeys() : standardLinkKeys();
    for (auto it = props.cbegin(); it != props.cend(); ++it)
        if (!standard.contains(it.key()) && !isStructuredKey(it.key()))
            row(m_customTable, {it.key(), it.value().toString()});
    m_filling = false;
}

QVariantMap PropertiesPanel::tableProps(QVariantMap props) const
{
    auto cell = [](QTableWidget *t, int r, int c) {
        const QTableWidgetItem *it = t->item(r, c);
        return it ? it->text().trimmed() : QString();
    };
    if (m_node) {
        QList<Interface> ifs;
        for (int r = 0; r < m_ifTable->rowCount(); ++r)
            ifs << Interface{cell(m_ifTable, r, 0), cell(m_ifTable, r, 1), cell(m_ifTable, r, 2), cell(m_ifTable, r, 3)};
        setInterfaces(props, ifs);
    }
    const QStringList &standard = m_node ? standardNodeKeys() : standardLinkKeys();
    for (const QString &k : props.keys())
        if (!standard.contains(k) && !isStructuredKey(k))
            props.remove(k);
    for (int r = 0; r < m_customTable->rowCount(); ++r) {
        const QString k = cell(m_customTable, r, 0);
        if (!k.isEmpty() && !standard.contains(k) && !isStructuredKey(k))
            props.insert(k, cell(m_customTable, r, 1));
    }
    return props;
}

void PropertiesPanel::commitTables()
{
    if (!m_node && !m_link)
        return;
    const QVariantMap oldProps = m_node ? m_node->data().properties : m_link->data().properties;
    const QVariantMap props = tableProps(oldProps);
    if (props == oldProps)
        return;
    const QString label = m_node ? m_node->data().label : m_link->data().label;
    m_committing = true;
    m_scene->undoStack()->push(new EditItemCommand(m_node, m_link, label, props));
    m_committing = false;
}

void PropertiesPanel::commit()
{
    if (m_ann) {
        if (m_label->isEnabled())
            m_scene->setAnnotationText(m_ann, m_label->text());
        return;
    }
    if (!m_node && !m_link)
        return;
    QVariantMap props = m_node ? m_node->data().properties : m_link->data().properties;
    const QString oldLabel = m_node ? m_node->data().label : m_link->data().label;
    const QVariantMap oldProps = props;
    for (const Field &fd : (m_node ? m_nodeFields : m_linkFields)) {
        if (fd.edit->text().isEmpty())
            props.remove(fd.key);
        else
            props.insert(fd.key, fd.edit->text());
    }
    if (m_label->text() == oldLabel && props == oldProps)
        return;
    m_committing = true;
    m_scene->undoStack()->push(new EditItemCommand(m_node, m_link, m_label->text(), props));
    m_committing = false;
}

} // namespace netd
