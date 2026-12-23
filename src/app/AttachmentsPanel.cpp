// SPDX-License-Identifier: GPL-3.0-or-later
#include "app/AttachmentsPanel.h"
#include "canvas/Commands.h"
#include "canvas/DiagramScene.h"
#include "canvas/LinkItem.h"
#include "canvas/NodeItem.h"
#include "core/Exchange.h"
#include "core/NetworkData.h"

#include <QComboBox>
#include <QDesktopServices>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QMessageBox>
#include <QMimeData>
#include <QMimeDatabase>
#include <QPushButton>
#include <QSaveFile>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QStyle>
#include <QTabWidget>
#include <QTableWidget>
#include <QTreeWidget>
#include <QUndoStack>
#include <QUrl>
#include <QSet>
#include <QTemporaryDir>
#include <QUuid>
#include <QApplication>
#include <QVBoxLayout>

namespace netd {

static constexpr qint64 kLargeFile = 20 * 1024 * 1024;

AttachmentsPanel::AttachmentsPanel(DiagramScene *scene, DrawingFn drawing, QWidget *parent)
    : QWidget(parent), m_scene(nullptr), m_drawing(std::move(drawing))
{
    m_header = new QLabel(this);
    m_header->setTextFormat(Qt::PlainText);   // labels come from the file
    m_header->setWordWrap(true);
    QFont hf = m_header->font();
    hf.setBold(true);
    m_header->setFont(hf);

    // --- Files & Links ---
    auto *filesPage = new QWidget(this);
    m_files = new QTreeWidget(filesPage);
    m_files->setHeaderLabels({tr("Name"), tr("Kind"), tr("Description")});
    m_files->setRootIsDecorated(false);
    m_files->setAlternatingRowColors(true);
    m_files->setAcceptDrops(true);
    m_files->viewport()->setAcceptDrops(true);
    m_files->viewport()->installEventFilter(this);
    m_files->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_files->header()->setStretchLastSection(false);
    m_files->setToolTip(tr("Drop files here to keep them in the drawing. Double-click to open."));
    connect(m_files, &QTreeWidget::itemDoubleClicked, this, &AttachmentsPanel::openCurrent);
    connect(m_files, &QTreeWidget::currentItemChanged, this, [this] {
        const bool any = m_files->currentItem();
        const int i = any ? m_files->indexOfTopLevelItem(m_files->currentItem()) : -1;
        const QList<Attachment> list = attachmentsOf(props());
        m_open->setEnabled(any);
        m_edit->setEnabled(any);
        m_remove->setEnabled(any);
        m_save->setEnabled(i >= 0 && i < list.size() && list[i].isFile());
    });

    auto *addFileBtn = new QPushButton(tr("Add File…"), filesPage);
    addFileBtn->setToolTip(tr("Keep a file inside the drawing: a configuration backup, a datasheet, a photo…"));
    connect(addFileBtn, &QPushButton::clicked, this, &AttachmentsPanel::addFile);
    auto *addLinkBtn = new QPushButton(tr("Add Link…"), filesPage);
    addLinkBtn->setToolTip(tr("Link to documentation: a vendor page, your wiki, a file on a share…"));
    connect(addLinkBtn, &QPushButton::clicked, this, &AttachmentsPanel::addLink);
    m_open = new QPushButton(tr("Open"), filesPage);
    connect(m_open, &QPushButton::clicked, this, &AttachmentsPanel::openCurrent);
    m_save = new QPushButton(tr("Save As…"), filesPage);
    connect(m_save, &QPushButton::clicked, this, &AttachmentsPanel::saveCurrent);
    m_edit = new QPushButton(tr("Edit…"), filesPage);
    connect(m_edit, &QPushButton::clicked, this, &AttachmentsPanel::editAttachment);
    m_remove = new QPushButton(tr("Remove"), filesPage);
    connect(m_remove, &QPushButton::clicked, this, &AttachmentsPanel::removeAttachment);

    auto *fl = new QVBoxLayout(filesPage);
    fl->setContentsMargins(0, 4, 0, 0);
    fl->addWidget(m_files, 1);
    auto *row1 = new QHBoxLayout;
    row1->addWidget(addFileBtn);
    row1->addWidget(addLinkBtn);
    row1->addStretch();
    fl->addLayout(row1);
    auto *row2 = new QHBoxLayout;
    row2->addWidget(m_open);
    row2->addWidget(m_save);
    row2->addWidget(m_edit);
    row2->addWidget(m_remove);
    row2->addStretch();
    fl->addLayout(row2);

    // --- Relations ---
    m_relPage = new QWidget(this);
    m_relations = new QTableWidget(0, 3, m_relPage);
    m_relations->setHorizontalHeaderLabels({tr("Relation"), tr("Device"), tr("Description")});
    m_relations->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
    m_relations->verticalHeader()->hide();
    m_relations->setSelectionBehavior(QAbstractItemView::SelectRows);
    connect(m_relations, &QTableWidget::itemChanged, this, [this] {
        if (!m_filling)
            commitRelations();
    });
    connect(m_relations, &QTableWidget::itemSelectionChanged, this, [this] {
        const bool any = !m_relations->selectedItems().isEmpty() || m_relations->currentRow() >= 0;
        m_relRemove->setEnabled(any);
        m_relGo->setEnabled(any);
    });
    auto *relAdd = new QPushButton(tr("Add"), m_relPage);
    connect(relAdd, &QPushButton::clicked, this, &AttachmentsPanel::addRelation);
    m_relRemove = new QPushButton(tr("Remove"), m_relPage);
    connect(m_relRemove, &QPushButton::clicked, this, &AttachmentsPanel::removeRelation);
    m_relGo = new QPushButton(tr("Go to Device"), m_relPage);
    connect(m_relGo, &QPushButton::clicked, this, &AttachmentsPanel::goToRelation);
    m_incoming = new QLabel(m_relPage);
    m_incoming->setWordWrap(true);
    m_incoming->setTextFormat(Qt::RichText);
    connect(m_incoming, &QLabel::linkActivated, this, [this](const QString &href) {
        emit showItem(href.section(':', 0, 0).toInt(), href.section(':', 1));
    });
    auto *rl = new QVBoxLayout(m_relPage);
    rl->setContentsMargins(0, 4, 0, 0);
    rl->addWidget(m_relations, 1);
    auto *row3 = new QHBoxLayout;
    row3->addWidget(relAdd);
    row3->addWidget(m_relRemove);
    row3->addWidget(m_relGo);
    row3->addStretch();
    rl->addLayout(row3);
    rl->addWidget(m_incoming);

    m_tabs = new QTabWidget(this);
    m_tabs->setDocumentMode(true);
    m_tabs->addTab(filesPage, tr("Files && Links"));
    m_tabs->addTab(m_relPage, tr("Relations"));

    m_none = new QWidget(this);
    m_stack = new QStackedWidget(this);
    m_stack->addWidget(m_none);
    m_stack->addWidget(m_tabs);

    auto *lay = new QVBoxLayout(this);
    lay->addWidget(m_header);
    lay->addWidget(m_stack, 1);

    setScene(scene);
}

void AttachmentsPanel::setScene(DiagramScene *scene)
{
    if (m_scene)
        disconnect(m_scene, nullptr, this, nullptr);
    m_scene = scene;
    m_node = nullptr;
    m_link = nullptr;
    connect(scene, &QGraphicsScene::selectionChanged, this, &AttachmentsPanel::refresh);
    connect(scene, &DiagramScene::documentChanged, this, &AttachmentsPanel::refresh);
    connect(scene, &DiagramScene::aboutToClear, this, [this] {
        m_node = nullptr;
        m_link = nullptr;
    });
    refresh();
}

QString AttachmentsPanel::targetId() const
{
    if (m_node) return m_node->data().id;
    if (m_link) return m_link->data().id;
    return {};
}

QVariantMap AttachmentsPanel::props() const
{
    if (m_node) return m_node->data().properties;
    if (m_link) return m_link->data().properties;
    return {};
}

void AttachmentsPanel::commit(const QVariantMap &p)
{
    if (p == props())
        return;
    if (m_node)
        m_scene->undoStack()->push(new EditItemCommand(m_node, nullptr, m_node->data().label, p));
    else if (m_link)
        m_scene->undoStack()->push(new EditItemCommand(nullptr, m_link, m_link->data().label, p));
}

void AttachmentsPanel::refresh()
{
    m_node = nullptr;
    m_link = nullptr;
    const auto sel = m_scene->selectedItems();
    if (sel.size() == 1) {
        if (sel.first()->type() == NodeItem::Type)
            m_node = static_cast<NodeItem *>(sel.first());
        else if (sel.first()->type() == LinkItem::Type)
            m_link = static_cast<LinkItem *>(sel.first());
    }
    if (m_node)
        m_header->setText(tr("Files and relations of %1").arg(oneLine(m_node->data().label)));
    else if (m_link)
        m_header->setText(tr("Files of link %1").arg(oneLine(m_link->data().label)));
    else
        m_header->setText(tr("Select one device or link to see its files, links and relations."));
    m_stack->setCurrentWidget(m_node || m_link ? static_cast<QWidget *>(m_tabs) : m_none);
    m_tabs->setTabEnabled(1, m_node != nullptr);
    if (!m_node && !m_link)
        return;
    fillFiles();
    if (m_node)
        fillRelations();
}

static QString sizeText(qint64 bytes)
{
    return QLocale().formattedDataSize(bytes, 1);
}

void AttachmentsPanel::fillFiles()
{
    const int current = m_files->currentItem() ? m_files->indexOfTopLevelItem(m_files->currentItem()) : -1;
    m_files->clear();
    const QIcon fileIcon = style()->standardIcon(QStyle::SP_FileIcon);
    const QIcon linkIcon = style()->standardIcon(QStyle::SP_FileLinkIcon);
    for (const Attachment &a : attachmentsOf(props())) {
        auto *it = new QTreeWidgetItem(m_files);
        it->setText(0, a.name);
        it->setIcon(0, a.isFile() ? fileIcon : linkIcon);
        it->setText(1, a.isFile() ? sizeText(a.data.size()) : tr("Link"));
        it->setText(2, a.description);
        it->setToolTip(0, QStringLiteral("<qt>") + (a.isFile() ? a.name : a.url).toHtmlEscaped());   // text, never markup
    }
    m_files->resizeColumnToContents(1);
    if (current >= 0 && current < m_files->topLevelItemCount())
        m_files->setCurrentItem(m_files->topLevelItem(current));
    const bool any = m_files->currentItem();
    m_open->setEnabled(any);
    m_edit->setEnabled(any);
    m_remove->setEnabled(any);
    m_save->setEnabled(any);
}

void AttachmentsPanel::fillRelations()
{
    m_filling = true;
    const Drawing d = m_drawing ? m_drawing() : Drawing{};
    m_allNodes.clear();
    for (int p = 0; p < d.pages.size(); ++p)
        for (const Node &n : d.pages[p].nodes)
            m_allNodes.append({p, n});
    const QString self = m_node->data().id;
    auto label = [&](int page, const Node &n) {
        QString s = n.label.isEmpty() ? tr("(no label)") : oneLine(n.label);
        if (d.pages.size() > 1)
            s += QStringLiteral("  ·  ") + d.pages[page].pageName;
        return s;
    };

    const QList<Relation> rels = relationsOf(props());
    const int current = m_relations->currentRow();
    m_relations->setRowCount(0);
    for (const Relation &r : rels) {
        const int row = m_relations->rowCount();
        m_relations->insertRow(row);
        auto *type = new QComboBox(m_relations);
        type->setEditable(true);
        type->addItems(relationTypes());
        type->setCurrentText(r.type);
        connect(type, &QComboBox::currentTextChanged, this, [this] {
            if (!m_filling) commitRelations();
        });
        m_relations->setCellWidget(row, 0, type);
        auto *target = new QComboBox(m_relations);
        for (const auto &[page, n] : m_allNodes)
            if (n.id != self)
                target->addItem(label(page, n), n.id);
        int ti = target->findData(r.target);
        if (ti < 0) {
            target->addItem(tr("(missing device)"), r.target);
            ti = target->count() - 1;
        }
        target->setCurrentIndex(ti);
        connect(target, &QComboBox::currentIndexChanged, this, [this] {
            if (!m_filling) commitRelations();
        });
        m_relations->setCellWidget(row, 1, target);
        m_relations->setItem(row, 2, new QTableWidgetItem(r.description));
    }
    m_relations->resizeColumnToContents(0);
    m_relations->resizeColumnToContents(1);
    if (current >= 0 && current < m_relations->rowCount())
        m_relations->selectRow(current);
    m_relRemove->setEnabled(m_relations->currentRow() >= 0);
    m_relGo->setEnabled(m_relations->currentRow() >= 0);

    // Relations of other devices that point here.
    QStringList incoming;
    for (const auto &[page, n] : m_allNodes)
        for (const Relation &r : relationsOf(n.properties))
            if (r.target == self)
                incoming << QStringLiteral("<a href=\"%1:%2\">%3</a> %4")
                                .arg(page)
                                .arg(n.id.toHtmlEscaped(), label(page, n).toHtmlEscaped(), r.type.toHtmlEscaped());
    m_incoming->setText(incoming.isEmpty() ? QString()
                                           : tr("Other devices towards this one: %1").arg(incoming.join(QStringLiteral(", "))));
    m_incoming->setVisible(!incoming.isEmpty());
    m_filling = false;
}

void AttachmentsPanel::commitRelations()
{
    if (!m_node)
        return;
    QList<Relation> rels;
    for (int r = 0; r < m_relations->rowCount(); ++r) {
        auto *type = qobject_cast<QComboBox *>(m_relations->cellWidget(r, 0));
        auto *target = qobject_cast<QComboBox *>(m_relations->cellWidget(r, 1));
        const QTableWidgetItem *desc = m_relations->item(r, 2);
        rels << Relation{type ? type->currentText().trimmed() : QString(),
                         target ? target->currentData().toString() : QString(),
                         desc ? desc->text().trimmed() : QString()};
    }
    QVariantMap p = props();
    setRelations(p, rels);
    commit(p);
}

void AttachmentsPanel::addRelation()
{
    if (!m_node)
        return;
    QString first;
    for (const auto &[page, n] : m_allNodes)
        if (n.id != m_node->data().id) {
            first = n.id;
            break;
        }
    if (first.isEmpty()) {
        QMessageBox::information(this, tr("Relations"), tr("Add another device to the drawing first."));
        return;
    }
    QVariantMap p = props();
    QList<Relation> rels = relationsOf(p);
    rels << Relation{relationTypes().first(), first, {}};
    setRelations(p, rels);
    commit(p);
    m_relations->selectRow(m_relations->rowCount() - 1);
}

void AttachmentsPanel::removeRelation()
{
    const int r = m_relations->currentRow();
    QVariantMap p = props();
    QList<Relation> rels = relationsOf(p);
    if (r < 0 || r >= rels.size())
        return;
    rels.removeAt(r);
    setRelations(p, rels);
    commit(p);
}

void AttachmentsPanel::goToRelation()
{
    const int r = m_relations->currentRow();
    const QList<Relation> rels = relationsOf(props());
    if (r < 0 || r >= rels.size())
        return;
    for (const auto &[page, n] : m_allNodes)
        if (n.id == rels[r].target) {
            emit showItem(page, n.id);
            return;
        }
}

// --- Files & links -------------------------------------------------------------------

bool AttachmentsPanel::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_files->viewport()) {
        if (event->type() == QEvent::DragEnter || event->type() == QEvent::DragMove) {
            auto *e = static_cast<QDragMoveEvent *>(event);
            if (e->mimeData()->hasUrls() && (m_node || m_link)) {
                e->acceptProposedAction();
                return true;
            }
        } else if (event->type() == QEvent::Drop) {
            auto *e = static_cast<QDropEvent *>(event);
            QStringList paths;
            QStringList links;
            for (const QUrl &u : e->mimeData()->urls())
                (u.isLocalFile() ? paths : links) << (u.isLocalFile() ? u.toLocalFile() : u.toString());
            if (!paths.isEmpty())
                addFiles(paths);
            if (!links.isEmpty()) {
                QVariantMap p = props();
                QList<Attachment> list = attachmentsOf(p);
                for (const QString &l : links)
                    list << Attachment{QUrl(l).host().isEmpty() ? l : QUrl(l).host(), l, {}, {}};
                setAttachments(p, list);
                commit(p);
            }
            e->acceptProposedAction();
            return true;
        }
    }
    return QWidget::eventFilter(watched, event);
}

void AttachmentsPanel::addFiles(const QStringList &paths)
{
    if (!m_node && !m_link)
        return;
    QVariantMap p = props();
    QList<Attachment> list = attachmentsOf(p);
    for (const QString &path : paths) {
        QFileInfo fi(path);
        if (!fi.isFile())
            continue;
        if (fi.size() > kLargeFile
            && QMessageBox::question(this, tr("Add file"),
                                     tr("%1 is %2. Large files make the drawing heavy to save and share. "
                                        "Keep it inside the drawing anyway?\n\n(Add a link instead to point to it.)")
                                         .arg(fi.fileName(), sizeText(fi.size())))
                   != QMessageBox::Yes)
            continue;
        QFile f(path);
        if (!f.open(QIODevice::ReadOnly)) {
            QMessageBox::warning(this, tr("Add file"), tr("Cannot read %1:\n%2").arg(path, f.errorString()));
            continue;
        }
        list << Attachment{fi.fileName(), {}, f.readAll(), {}};
    }
    setAttachments(p, list);
    commit(p);
}

void AttachmentsPanel::addFile()
{
    const QString target = targetId();
    const QStringList paths = QFileDialog::getOpenFileNames(this, tr("Add files"));
    if (targetId() != target)
        return;
    if (!paths.isEmpty())
        addFiles(paths);
}

// Name, URL and description; url == nullptr edits a file (no URL field).
static bool editDialog(QWidget *parent, const QString &title, QString *name, QString *url, QString *description)
{
    QDialog dlg(parent);
    dlg.setWindowTitle(title);
    auto *form = new QFormLayout(&dlg);
    auto *urlEdit = new QLineEdit(url ? *url : QString(), &dlg);
    urlEdit->setPlaceholderText(QStringLiteral("https://…"));
    auto *nameEdit = new QLineEdit(*name, &dlg);
    auto *descEdit = new QLineEdit(*description, &dlg);
    if (url) {
        form->addRow(QObject::tr("Address:"), urlEdit);
        QObject::connect(urlEdit, &QLineEdit::textEdited, &dlg, [=](const QString &t) {
            if (nameEdit->isModified())
                return;
            const QUrl u = QUrl::fromUserInput(t);
            nameEdit->setText(u.host().isEmpty() ? QFileInfo(t).fileName() : u.host() + u.path());
        });
    }
    form->addRow(QObject::tr("Name:"), nameEdit);
    form->addRow(QObject::tr("Description:"), descEdit);
    auto *bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    form->addRow(bb);
    QObject::connect(bb, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    QObject::connect(bb, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    dlg.resize(460, dlg.sizeHint().height());
    if (dlg.exec() != QDialog::Accepted)
        return false;
    if (url) {
        *url = urlEdit->text().trimmed();
        if (url->isEmpty())
            return false;
    }
    *name = nameEdit->text().trimmed();
    if (name->isEmpty())
        *name = url ? *url : QObject::tr("file");
    *description = descEdit->text().trimmed();
    return true;
}

void AttachmentsPanel::addLink()
{
    if (!m_node && !m_link)
        return;
    const QString target = targetId();
    QString name, url, desc;
    if (!editDialog(this, tr("Add link"), &name, &url, &desc) || targetId() != target)
        return;   // cancelled, or another item (or none) is shown now
    QVariantMap p = props();
    QList<Attachment> list = attachmentsOf(p);
    list << Attachment{name, url, {}, desc};
    setAttachments(p, list);
    commit(p);
}

void AttachmentsPanel::editAttachment()
{
    const int i = m_files->currentItem() ? m_files->indexOfTopLevelItem(m_files->currentItem()) : -1;
    QVariantMap p = props();
    QList<Attachment> list = attachmentsOf(p);
    if (i < 0 || i >= list.size())
        return;
    const QString target = targetId();
    Attachment &a = list[i];
    if (!editDialog(this, a.isFile() ? tr("Edit file") : tr("Edit link"), &a.name, a.isFile() ? nullptr : &a.url,
                    &a.description))
        return;
    // The drawing may have changed while the dialog was open (AI, undo).
    if (targetId() != target || attachmentsOf(props()).size() != list.size())
        return;
    p = props();
    setAttachments(p, list);
    commit(p);
}

// Temporary copies of opened files, removed when NetDraft quits.
static QList<QTemporaryDir *> &openedCopies()
{
    static QList<QTemporaryDir *> dirs;
    static const bool hooked = [] {
        QObject::connect(qApp, &QCoreApplication::aboutToQuit, [] {
            qDeleteAll(dirs);   // auto-remove
            dirs.clear();
        });
        return true;
    }();
    Q_UNUSED(hooked);
    return dirs;
}

void AttachmentsPanel::openAttachment(const Attachment &a, QWidget *parent)
{
    if (!a.isFile()) {
        // Web and mail links open straight away; anything else (a local file,
        // a network share, another program's scheme) only after the user has
        // seen the whole address. The drawing may come from someone else.
        const QUrl url = QUrl::fromUserInput(a.url.trimmed());
        const QString scheme = url.scheme().toLower();
        if (!url.isValid() || url.isEmpty())
            return;
        const bool web = scheme == QLatin1String("https") || scheme == QLatin1String("http")
                         || scheme == QLatin1String("mailto");
        if (!web) {
            const QString shown = url.isLocalFile() ? QDir::toNativeSeparators(url.toLocalFile())
                                                    : url.toDisplayString();
            QMessageBox ask(QMessageBox::Warning, tr("Open link"),
                            tr("This link does not lead to a web page:\n\n%1\n\nOpen it only if you "
                               "trust who made the drawing. Open it?")
                                .arg(shown),
                            QMessageBox::Open | QMessageBox::Cancel, parent);
            ask.setDefaultButton(QMessageBox::Cancel);
            ask.setTextFormat(Qt::PlainText);
            if (ask.exec() != QMessageBox::Open)
                return;
        }
        QDesktopServices::openUrl(url);
        return;
    }
    bool program = false;
    const QString name = attachmentOpenName(a, &program);
    if (name.isEmpty()) {
        const QString shown = a.name.isEmpty() ? QStringLiteral("attachment") : a.name;
        QMessageBox box(QMessageBox::Warning, tr("Open file"),
                        program ? tr("%1 is a program, a script or a document with macros: NetDraft does not open it "
                                     "directly. Use Save As and check it before you open it.")
                                      .arg(shown)
                                : tr("%1 is not one of the document, picture or text formats that NetDraft opens "
                                     "directly. Use Save As and check it before you open it.")
                                      .arg(shown),
                        QMessageBox::Ok, parent);
        box.setTextFormat(Qt::PlainText);   // the name comes from the file
        box.exec();
        return;
    }
    // A private folder (owner only) per opened file, so two attachments with the
    // same name don't clash.
    auto *dir = new QTemporaryDir(QStandardPaths::writableLocation(QStandardPaths::TempLocation)
                                  + QStringLiteral("/netdraft-XXXXXX"));
    if (!dir->isValid()) {
        QMessageBox box(QMessageBox::Warning, tr("Open file"), dir->errorString(), QMessageBox::Ok, parent);
        box.setTextFormat(Qt::PlainText);
        box.exec();
        delete dir;
        return;
    }
    const QString path = dir->filePath(name);
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly) || f.write(a.data) != a.data.size()) {
        QMessageBox box(QMessageBox::Warning, tr("Open file"),
                        tr("Cannot write %1:\n%2").arg(path, f.errorString()), QMessageBox::Ok, parent);
        box.setTextFormat(Qt::PlainText);
        box.exec();
        delete dir;
        return;
    }
    f.close();
#ifdef Q_OS_WIN
    // Mark extracted attachments as untrusted (Internet zone / Mark-of-the-Web).
    QFile motw(path + QStringLiteral(":Zone.Identifier"));
    if (motw.open(QIODevice::WriteOnly)) {
        motw.write("[ZoneTransfer]\r\nZoneId=3\r\n");
        motw.close();
    }
#endif
    openedCopies() << dir;
    if (!QDesktopServices::openUrl(QUrl::fromLocalFile(path))) {
        QMessageBox box(QMessageBox::Information, tr("Open file"),
                        tr("No program opens this kind of file. It was saved to:\n%1").arg(path),
                        QMessageBox::Ok, parent);
        box.setTextFormat(Qt::PlainText);
        box.exec();
    }
}

void AttachmentsPanel::openCurrent()
{
    const int i = m_files->currentItem() ? m_files->indexOfTopLevelItem(m_files->currentItem()) : -1;
    const QList<Attachment> list = attachmentsOf(props());
    if (i >= 0 && i < list.size())
        openAttachment(list[i], this);
}

void AttachmentsPanel::saveCurrent()
{
    const int i = m_files->currentItem() ? m_files->indexOfTopLevelItem(m_files->currentItem()) : -1;
    const QList<Attachment> list = attachmentsOf(props());
    if (i < 0 || i >= list.size() || !list[i].isFile())
        return;
    const QString path = QFileDialog::getSaveFileName(this, tr("Save file"), safeFileName(QFileInfo(list[i].name).fileName()));
    if (path.isEmpty())
        return;
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly) || f.write(list[i].data) != list[i].data.size() || !f.commit())
        QMessageBox::warning(this, tr("Save file"), f.errorString());
}

void AttachmentsPanel::removeAttachment()
{
    const int i = m_files->currentItem() ? m_files->indexOfTopLevelItem(m_files->currentItem()) : -1;
    QVariantMap p = props();
    QList<Attachment> list = attachmentsOf(p);
    if (i < 0 || i >= list.size())
        return;
    list.removeAt(i);
    setAttachments(p, list);
    commit(p);
}

} // namespace netd
