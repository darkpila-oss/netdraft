// SPDX-License-Identifier: GPL-3.0-or-later
#include "app/FindPanel.h"
#include "core/NetworkData.h"

#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QTimer>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace netd {

FindPanel::FindPanel(std::function<Drawing()> source, QWidget *parent)
    : QWidget(parent), m_source(std::move(source))
{
    m_edit = new QLineEdit(this);
    m_edit->setPlaceholderText(tr("Find in names, IPs, fields and notes…"));
    m_edit->setClearButtonEnabled(true);
    m_tree = new QTreeWidget(this);
    m_tree->setHeaderLabels({tr("Item"), tr("Where"), tr("Text"), tr("Page")});
    m_tree->setRootIsDecorated(false);
    m_tree->setAlternatingRowColors(true);
    m_tree->header()->setSectionResizeMode(QHeaderView::Interactive);
    m_tree->setColumnWidth(0, 110);
    m_tree->setColumnWidth(1, 110);
    m_tree->setColumnWidth(2, 200);
    m_status = new QLabel(this);
    m_status->setStyleSheet(QStringLiteral("color: palette(mid)"));
    m_timer = new QTimer(this);
    m_timer->setSingleShot(true);
    m_timer->setInterval(200);
    connect(m_timer, &QTimer::timeout, this, &FindPanel::search);
    connect(m_edit, &QLineEdit::textChanged, m_timer, qOverload<>(&QTimer::start));
    connect(m_edit, &QLineEdit::returnPressed, this, [this] {
        search();
        if (m_tree->topLevelItemCount() > 0) {
            m_tree->setCurrentItem(m_tree->topLevelItem(0));
            emit resultActivated(m_tree->topLevelItem(0)->data(0, Qt::UserRole).toInt(),
                                 m_tree->topLevelItem(0)->data(0, Qt::UserRole + 1).toString());
        }
    });
    auto activate = [this](QTreeWidgetItem *it) {
        if (it)
            emit resultActivated(it->data(0, Qt::UserRole).toInt(), it->data(0, Qt::UserRole + 1).toString());
    };
    connect(m_tree, &QTreeWidget::itemActivated, this, activate);
    connect(m_tree, &QTreeWidget::itemClicked, this, activate);

    auto *lay = new QVBoxLayout(this);
    lay->setContentsMargins(6, 6, 6, 6);
    lay->addWidget(m_edit);
    lay->addWidget(m_tree, 1);
    lay->addWidget(m_status);
}

void FindPanel::focusSearch()
{
    m_edit->setFocus();
    m_edit->selectAll();
}

void FindPanel::search()
{
    m_tree->clear();
    const QString q = m_edit->text().trimmed();
    if (q.isEmpty()) {
        m_status->clear();
        return;
    }
    const Drawing d = m_source();
    const QList<SearchHit> hits = searchDrawing(d, q);
    for (const SearchHit &h : hits) {
        auto *it = new QTreeWidgetItem(m_tree, {h.title, h.where, h.snippet, d.pages.value(h.page).pageName});
        it->setData(0, Qt::UserRole, h.page);
        it->setData(0, Qt::UserRole + 1, h.itemId);
        it->setToolTip(2, QStringLiteral("<qt>") + h.snippet.toHtmlEscaped());   // text, never markup
    }
    m_status->setText(hits.isEmpty() ? tr("No matches") : tr("%1 match(es)").arg(hits.size()));
}

} // namespace netd
