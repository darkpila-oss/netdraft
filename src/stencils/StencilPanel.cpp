// SPDX-License-Identifier: GPL-3.0-or-later
#include "stencils/StencilPanel.h"
#include "stencils/StencilLibrary.h"
#include "stencils/VisioImport.h"
#include "stencils/Metafile.h"
#include "stencils/PortEditor.h"

#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDrag>
#include <QDragMoveEvent>
#include <QDropEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QImageReader>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QMimeData>
#include <QPainter>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollBar>
#include <QSvgRenderer>
#include <QTableWidget>
#include <QTimer>
#include <QToolButton>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace netd {

namespace {
enum Kind { LibraryItem, GroupItem, ShapeItem, HintItem };
constexpr int kKindRole = Qt::UserRole + 1;
constexpr int kIdRole = Qt::UserRole + 2;      // shape id
constexpr int kLibraryRole = Qt::UserRole + 3;
constexpr int kGroupRole = Qt::UserRole + 4;

int kindOf(const QTreeWidgetItem *it) { return it ? it->data(0, kKindRole).toInt() : -1; }
QString libOf(const QTreeWidgetItem *it) { return it ? it->data(0, kLibraryRole).toString() : QString(); }
const QString kPersonal = QString::fromLatin1(StencilLibrary::kPersonalId);
bool isPersonal(const QTreeWidgetItem *it) { return libOf(it) == kPersonal; }

QIcon renderIcon(const Stencil &s)
{
    QPixmap pm(64, 64);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    QSizeF sz = s.defaultSize.scaled(56, 56, Qt::KeepAspectRatio);
    s.renderer->render(&p, QRectF((64 - sz.width()) / 2, (64 - sz.height()) / 2, sz.width(), sz.height()));
    return QIcon(pm);
}
} // namespace

// The tree: shapes drag out to the page as stencil ids; inside the tree, shapes
// move between groups and groups move up and down within their library.
// "My groups" on top takes shapes (or whole groups) from any library: they are
// added there and stay in their library too.
class ShapeTree : public QTreeWidget {
public:
    std::function<void(const QString &libId)> rearranged;
    // group empty = make a new group (suggested: its proposed name)
    std::function<void(const QString &group, const QStringList &ids, const QString &suggested)> addToPersonal;

    explicit ShapeTree(QWidget *parent) : QTreeWidget(parent)
    {
        setHeaderHidden(true);
        setIconSize({32, 32});
        setSelectionMode(QAbstractItemView::ExtendedSelection);
        setDragDropMode(QAbstractItemView::DragDrop);
        setDefaultDropAction(Qt::CopyAction);
        setDropIndicatorShown(true);
        setAnimated(true);
        setIndentation(14);
    }

protected:
    // The tree's own type marks any drag from it (groups too); the stencil type
    // is what the page accepts.
    static constexpr const char *kTreeMime = "application/x-netdraft-shape-tree";
    QStringList mimeTypes() const override { return {StencilLibrary::kMimeType, kTreeMime}; }
    QMimeData *mimeData(const QList<QTreeWidgetItem *> &items) const override
    {
        auto *mime = new QMimeData;
        mime->setData(kTreeMime, QByteArray("1"));
        for (const QTreeWidgetItem *it : items)
            if (kindOf(it) == ShapeItem) {
                mime->setData(StencilLibrary::kMimeType, it->data(0, kIdRole).toString().toUtf8());
                break;
            }
        return mime;
    }
    Qt::DropActions supportedDropActions() const override { return Qt::CopyAction | Qt::MoveAction; }
    // Copy only: whatever the drop target says, the palette keeps its items.
    // The drag shows the shape's icon alone: Qt's own drag image is the whole
    // row, painted selected, which looks like the highlight is dragged along.
    void startDrag(Qt::DropActions) override
    {
        QList<QTreeWidgetItem *> items;
        for (QTreeWidgetItem *it : selectedItems())
            if (it->flags() & Qt::ItemIsDragEnabled)
                items << it;
        if (items.isEmpty())
            return;
        QMimeData *mime = mimeData(items);
        if (!mime)
            return;
        auto *drag = new QDrag(this);
        drag->setMimeData(mime);
        const QPixmap pm = dragPixmap(items);
        if (!pm.isNull()) {
            drag->setPixmap(pm);
            drag->setHotSpot(QPoint(qRound(pm.width() / pm.devicePixelRatio() / 2),
                                    qRound(pm.height() / pm.devicePixelRatio() / 2)));
        }
        drag->exec(Qt::CopyAction, Qt::CopyAction);
        // Clears the drop indicator and auto-scroll left by a drag that ended here.
        QDragLeaveEvent leave;
        QTreeWidget::dragLeaveEvent(&leave);
    }

    // The first shape's icon (a badge counts the others), or the group's name.
    QPixmap dragPixmap(const QList<QTreeWidgetItem *> &items) const
    {
        const qreal dpr = devicePixelRatioF();
        const QTreeWidgetItem *shape = nullptr;
        for (const QTreeWidgetItem *it : items)
            if (kindOf(it) == ShapeItem) {
                shape = it;
                break;
            }
        if (shape) {
            constexpr int side = 48;
            QPixmap pm(QSize(side, side) * dpr);
            pm.setDevicePixelRatio(dpr);
            pm.fill(Qt::transparent);
            QPainter p(&pm);
            p.setRenderHint(QPainter::Antialiasing);
            shape->icon(0).paint(&p, QRect(0, 0, side, side));
            int shapes = 0;
            for (const QTreeWidgetItem *it : items)
                shapes += kindOf(it) == ShapeItem ? 1 : 0;
            if (shapes > 1) {
                const QRectF badge(side - 20, side - 20, 20, 20);
                p.setPen(Qt::NoPen);
                p.setBrush(palette().color(QPalette::Highlight));
                p.drawEllipse(badge);
                QFont f = font();
                f.setBold(true);
                f.setPixelSize(11);
                p.setFont(f);
                p.setPen(palette().color(QPalette::HighlightedText));
                p.drawText(badge, Qt::AlignCenter, QString::number(shapes));
            }
            return pm;
        }
        const QTreeWidgetItem *first = items.first();
        const QFontMetrics fm(font());
        const QString text = first->text(0);
        const QSize size(fm.horizontalAdvance(text) + 16, fm.height() + 8);
        QPixmap pm(size * dpr);
        pm.setDevicePixelRatio(dpr);
        pm.fill(Qt::transparent);
        QPainter p(&pm);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(palette().color(QPalette::Mid));
        p.setBrush(palette().color(QPalette::Base));
        p.drawRoundedRect(QRectF(0.5, 0.5, size.width() - 1, size.height() - 1), 4, 4);
        p.setPen(palette().color(QPalette::Text));
        p.drawText(QRect(QPoint(0, 0), size), Qt::AlignCenter, text);
        return pm;
    }

    // What is being dragged inside the tree: shapes of one library, or one group.
    QList<QTreeWidgetItem *> dragged() const
    {
        QList<QTreeWidgetItem *> sel = selectedItems();
        if (sel.isEmpty())
            return {};
        const int kind = kindOf(sel.first());
        const QString lib = libOf(sel.first());
        for (QTreeWidgetItem *it : sel)
            if (kindOf(it) != kind || libOf(it) != lib || kind == LibraryItem)
                return {};
        if (kind == GroupItem && sel.size() != 1)
            return {};
        // Tree order, so they keep their order when moved together.
        std::sort(sel.begin(), sel.end(), [this](QTreeWidgetItem *a, QTreeWidgetItem *b) {
            return indexFromItem(a) < indexFromItem(b);
        });
        return sel;
    }

    bool acceptable(QDropEvent *e) const
    {
        if (e->source() != this)
            return false;
        const QList<QTreeWidgetItem *> items = dragged();
        QTreeWidgetItem *target = itemAt(e->position().toPoint());
        if (items.isEmpty() || !target)
            return false;
        if (isPersonal(target) && !isPersonal(items.first()))
            return true;   // from a library into my groups: added there
        if (libOf(target) != libOf(items.first()) || kindOf(target) == LibraryItem || kindOf(target) == HintItem)
            return false;
        return !items.contains(target);
    }

    void dragMoveEvent(QDragMoveEvent *e) override
    {
        QTreeWidget::dragMoveEvent(e);
        if (e->source() != this)
            return;
        if (acceptable(e)) {
            e->setDropAction(Qt::CopyAction);
            e->accept();
        } else {
            e->ignore();
        }
    }

    void dropEvent(QDropEvent *e) override
    {
        if (!acceptable(e)) {
            e->ignore();
            return;
        }
        const QList<QTreeWidgetItem *> items = dragged();
        QTreeWidgetItem *target = itemAt(e->position().toPoint());
        const DropIndicatorPosition where = dropIndicatorPosition();
        if (isPersonal(target) && !isPersonal(items.first())) {
            QStringList ids;
            QString suggested;
            for (QTreeWidgetItem *it : items) {
                if (kindOf(it) == GroupItem) {
                    suggested = it->data(0, kGroupRole).toString();
                    if (suggested.isEmpty() && it->parent())
                        suggested = it->parent()->text(0);   // "General" of a library: its name
                    for (int k = 0; k < it->childCount(); ++k)
                        ids << it->child(k)->data(0, kIdRole).toString();
                } else {
                    ids << it->data(0, kIdRole).toString();
                }
            }
            const QString group = kindOf(target) == GroupItem || kindOf(target) == ShapeItem
                ? target->data(0, kGroupRole).toString() : QString();
            e->setDropAction(Qt::CopyAction);
            e->accept();
            QTimer::singleShot(0, this, [this, group, ids, suggested] {
                if (addToPersonal) addToPersonal(group, ids, suggested);
            });
            return;
        }
        QTreeWidgetItem *lib = target->parent() && kindOf(target) == ShapeItem ? target->parent()->parent() : target->parent();
        if (kindOf(items.first()) == GroupItem) {
            QTreeWidgetItem *g = items.first();
            QTreeWidgetItem *targetGroup = kindOf(target) == GroupItem ? target : target->parent();
            lib->takeChild(lib->indexOfChild(g));
            int at = lib->indexOfChild(targetGroup);
            if (where == BelowItem || (kindOf(target) == ShapeItem))
                ++at;
            lib->insertChild(at, g);
        } else {
            QTreeWidgetItem *group = kindOf(target) == GroupItem ? target : target->parent();
            for (QTreeWidgetItem *it : items)
                it->parent()->takeChild(it->parent()->indexOfChild(it));
            int at = kindOf(target) == GroupItem ? group->childCount()
                                                 : group->indexOfChild(target) + (where == BelowItem ? 1 : 0);
            for (QTreeWidgetItem *it : items) {
                group->insertChild(at++, it);
                it->setData(0, kGroupRole, group->data(0, kGroupRole));
            }
            group->setExpanded(true);
        }
        e->setDropAction(Qt::CopyAction);
        e->accept();
        const QString libId = libOf(lib);
        // After the drag has finished: saving reloads the tree.
        QTimer::singleShot(0, this, [this, libId] { if (rearranged) rearranged(libId); });
    }
};

StencilPanel::StencilPanel(QWidget *parent)
    : QWidget(parent)
    , m_tree(new ShapeTree(this))
    , m_libraries(new QComboBox(this))
    , m_search(new QLineEdit(this))
{
    m_search->setPlaceholderText(tr("Search shapes, groups, metadata…"));
    m_search->setToolTip(tr("Every word must match. Use field:value for metadata, e.g. vendor:aruba, "
                            "or group:wan, lib:aws."));
    m_search->setClearButtonEnabled(true);
    connect(m_search, &QLineEdit::textChanged, this, &StencilPanel::applyFilter);

    auto *importBtn = new QToolButton(this);
    importBtn->setText(tr("Import…"));
    importBtn->setToolTip(visioBinarySupported()
                              ? tr("Add your own shapes: SVG, PNG or JPG pictures, or Visio stencils (.vssx, .vss)")
                              : tr("Add your own shapes: SVG, PNG or JPG pictures, or Visio stencils (.vssx)"));
    connect(importBtn, &QToolButton::clicked, this, &StencilPanel::importFiles);
    connect(m_libraries, &QComboBox::currentIndexChanged, this, &StencilPanel::applyFilter);

    auto *newGroupBtn = new QToolButton(this);
    newGroupBtn->setText(QStringLiteral("+"));
    newGroupBtn->setToolTip(tr("New personal group: then drag shapes into it from any library"));
    connect(newGroupBtn, &QToolButton::clicked, this, [this] { newGroup(kPersonal); });

    m_tree->rearranged = [this](const QString &libId) { saveArrangement(libId); };
    m_tree->addToPersonal = [this](const QString &group, const QStringList &ids, const QString &suggested) {
        addToPersonal(group, ids, suggested);
    };
    m_tree->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_tree, &QTreeWidget::customContextMenuRequested, this, &StencilPanel::contextMenu);
    connect(m_tree, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem *it) {
        if (kindOf(it) == ShapeItem)
            editShape(it->data(0, kIdRole).toString());
    });
    auto remember = [this](QTreeWidgetItem *it, bool collapsed) {
        const QString key = kindOf(it) == LibraryItem ? libOf(it) : libOf(it) + '/' + it->data(0, kGroupRole).toString();
        if (!m_search->text().isEmpty())
            return;   // searching opens everything: not a choice of the user
        if (collapsed) m_collapsed.insert(key); else m_collapsed.remove(key);
    };
    connect(m_tree, &QTreeWidget::itemCollapsed, this, [remember](QTreeWidgetItem *it) { remember(it, true); });
    connect(m_tree, &QTreeWidget::itemExpanded, this, [remember](QTreeWidgetItem *it) { remember(it, false); });

    auto *lay = new QVBoxLayout(this);
    lay->setContentsMargins(6, 6, 6, 6);
    auto *row = new QHBoxLayout;
    row->addWidget(m_libraries, 1);
    row->addWidget(newGroupBtn);
    row->addWidget(importBtn);
    lay->addLayout(row);
    lay->addWidget(m_search);
    lay->addWidget(m_tree);

    connect(&StencilLibrary::instance(), &StencilLibrary::changed, this, &StencilPanel::reload);
    reload();
}

void StencilPanel::reload()
{
    const StencilLibrary &lib = StencilLibrary::instance();
    const QString current = m_libraries->currentData().toString();
    {
        const QSignalBlocker block(m_libraries);
        m_libraries->clear();
        m_libraries->addItem(tr("All libraries"), QString());
        m_libraries->addItem(tr("My groups"), kPersonal);
        for (const StencilLibraryInfo &l : lib.libraries())
            m_libraries->addItem(l.embedded ? tr("%1 (from drawing)").arg(l.name) : l.name, l.id);
        m_libraries->setCurrentIndex(std::max(0, m_libraries->findData(current)));
    }

    const int scroll = m_tree->verticalScrollBar() ? m_tree->verticalScrollBar()->value() : 0;
    m_tree->clear();
    QFont bold = m_tree->font();
    bold.setBold(true);
    auto makeShape = [this](QTreeWidgetItem *parent, const Stencil *s, const QString &libId, const QString &group) {
        auto *si = new QTreeWidgetItem(parent, {s->name});
        si->setIcon(0, renderIcon(*s));
        si->setData(0, kKindRole, ShapeItem);
        si->setData(0, kIdRole, s->fullId);
        si->setData(0, kLibraryRole, libId);
        si->setData(0, kGroupRole, group);
        si->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsDragEnabled | Qt::ItemIsDropEnabled);
        QStringList tip{QStringLiteral("<b>%1</b>").arg(s->name.toHtmlEscaped())};
        if (libId == kPersonal)
            if (const StencilLibraryInfo *info = StencilLibrary::instance().libraryInfo(s->library))
                tip << tr("Library: %1").arg(info->name.toHtmlEscaped());
        if (!s->description.isEmpty())
            tip << s->description.toHtmlEscaped();
        for (auto it = s->metadata.cbegin(); it != s->metadata.cend(); ++it)
            tip << QStringLiteral("%1: %2").arg(it.key().toHtmlEscaped(), it.value().toString().toHtmlEscaped());
        if (!s->keywords.isEmpty())
            tip << QStringLiteral("<i>%1</i>").arg(s->keywords.join(QStringLiteral(", ")).toHtmlEscaped());
        si->setToolTip(0, tip.join(QStringLiteral("<br>")));
        return si;
    };

    // My groups: always first, so shapes can be dragged into it from any library.
    {
        auto *pi = new QTreeWidgetItem(m_tree, {tr("My groups")});
        pi->setData(0, kKindRole, LibraryItem);
        pi->setData(0, kLibraryRole, kPersonal);
        pi->setFont(0, bold);
        pi->setFlags(Qt::ItemIsEnabled | Qt::ItemIsDropEnabled);
        pi->setToolTip(0, tr("Your own groups: drag shapes here from any library, and between groups. "
                             "The shapes stay in their library too."));
        const QList<PersonalGroup> groups = lib.personalGroups();
        for (const PersonalGroup &g : groups) {
            auto *gi = new QTreeWidgetItem(pi, {g.name});
            gi->setData(0, kKindRole, GroupItem);
            gi->setData(0, kLibraryRole, kPersonal);
            gi->setData(0, kGroupRole, g.name);
            gi->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsDragEnabled | Qt::ItemIsDropEnabled);
            for (const QString &id : g.shapes)
                if (const Stencil *s = lib.find(id))
                    makeShape(gi, s, kPersonal, g.name);
            gi->setText(0, QStringLiteral("%1 (%2)").arg(g.name).arg(gi->childCount()));
        }
        if (groups.isEmpty()) {
            auto *hint = new QTreeWidgetItem(pi, {tr("Drag shapes here to make a group")});
            hint->setData(0, kKindRole, HintItem);
            hint->setData(0, kLibraryRole, kPersonal);
            hint->setFlags(Qt::ItemIsEnabled | Qt::ItemIsDropEnabled);
            QFont f = m_tree->font();
            f.setItalic(true);
            hint->setFont(0, f);
            hint->setForeground(0, m_tree->palette().brush(QPalette::Disabled, QPalette::Text));
        }
    }

    for (const StencilLibraryInfo &l : lib.libraries()) {
        auto *li = new QTreeWidgetItem(m_tree, {l.embedded ? tr("%1 (from drawing)").arg(l.name) : l.name});
        li->setData(0, kKindRole, LibraryItem);
        li->setData(0, kLibraryRole, l.id);
        li->setFont(0, bold);
        li->setFlags(Qt::ItemIsEnabled);
        QHash<QString, QTreeWidgetItem *> groups;
        for (const QString &g : lib.groupsOf(l.id)) {
            auto *gi = new QTreeWidgetItem(li, {g.isEmpty() ? tr("General") : g});
            gi->setData(0, kKindRole, GroupItem);
            gi->setData(0, kLibraryRole, l.id);
            gi->setData(0, kGroupRole, g);
            gi->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsDragEnabled | Qt::ItemIsDropEnabled);
            QFont f = m_tree->font();
            f.setItalic(g.isEmpty());
            gi->setFont(0, f);
            groups.insert(g, gi);
        }
        for (const Stencil *s : lib.stencilsOf(l.id))
            makeShape(groups.value(s->category), s, l.id, s->category);
        // Groups show how many shapes they hold.
        for (QTreeWidgetItem *gi : std::as_const(groups))
            gi->setText(0, QStringLiteral("%1 (%2)").arg(gi->text(0)).arg(gi->childCount()));
    }
    applyFilter();
    QTimer::singleShot(0, m_tree, [this, scroll] { m_tree->verticalScrollBar()->setValue(scroll); });
}

void StencilPanel::setSearch(const QString &text)
{
    m_search->setText(text);
}

void StencilPanel::applyFilter()
{
    const QString q = m_search->text().trimmed();
    const QString onlyLib = m_libraries->currentData().toString();
    const StencilLibrary &lib = StencilLibrary::instance();
    for (int i = 0; i < m_tree->topLevelItemCount(); ++i) {
        QTreeWidgetItem *li = m_tree->topLevelItem(i);
        const QString libId = libOf(li);
        const StencilLibraryInfo *info = lib.libraryInfo(libId);
        int libShown = 0;
        for (int g = 0; g < li->childCount(); ++g) {
            QTreeWidgetItem *gi = li->child(g);
            int shown = 0;
            for (int k = 0; k < gi->childCount(); ++k) {
                QTreeWidgetItem *si = gi->child(k);
                const Stencil *s = lib.find(si->data(0, kIdRole).toString());
                const StencilLibraryInfo *own = s && libId == kPersonal ? lib.libraryInfo(s->library) : info;
                const bool ok = s && (q.isEmpty() || StencilLibrary::matches(*s, q, own ? own->name : QString()));
                si->setHidden(!ok);
                shown += ok;
            }
            gi->setHidden(!q.isEmpty() && (shown == 0 || kindOf(gi) == HintItem));
            gi->setExpanded(!q.isEmpty() || !m_collapsed.contains(libId + '/' + gi->data(0, kGroupRole).toString()));
            libShown += shown;
        }
        // My groups stays visible with a single library chosen, as a place to drag shapes to.
        const bool otherLib = !onlyLib.isEmpty() && libId != onlyLib && !(libId == kPersonal && onlyLib != kPersonal);
        li->setHidden(otherLib || (!q.isEmpty() && libShown == 0));
        li->setExpanded(!q.isEmpty() || !onlyLib.isEmpty() || !m_collapsed.contains(libId));
    }
}

void StencilPanel::saveArrangement(const QString &libId)
{
    if (libId == kPersonal) {
        QList<PersonalGroup> groups;
        for (int i = 0; i < m_tree->topLevelItemCount(); ++i) {
            QTreeWidgetItem *pi = m_tree->topLevelItem(i);
            if (libOf(pi) != kPersonal)
                continue;
            for (int g = 0; g < pi->childCount(); ++g) {
                QTreeWidgetItem *gi = pi->child(g);
                if (kindOf(gi) != GroupItem)
                    continue;
                PersonalGroup pg{gi->data(0, kGroupRole).toString(), {}};
                for (int k = 0; k < gi->childCount(); ++k)
                    pg.shapes << gi->child(k)->data(0, kIdRole).toString();
                groups << pg;
            }
        }
        QString err;
        if (!StencilLibrary::instance().setPersonalGroups(groups, &err))
            QMessageBox::warning(this, tr("My groups"), err);
        return;
    }
    QStringList groups;
    QList<std::pair<QString, QString>> shapes;
    for (int i = 0; i < m_tree->topLevelItemCount(); ++i) {
        QTreeWidgetItem *li = m_tree->topLevelItem(i);
        if (libOf(li) != libId)
            continue;
        for (int g = 0; g < li->childCount(); ++g) {
            const QString name = li->child(g)->data(0, kGroupRole).toString();
            groups << name;
            for (int k = 0; k < li->child(g)->childCount(); ++k)
                shapes << std::pair{li->child(g)->child(k)->data(0, kIdRole).toString(), name};
        }
    }
    QString err;
    if (!StencilLibrary::instance().arrangeLibrary(libId, groups, shapes, &err))
        QMessageBox::warning(this, tr("Organise shapes"), err);
}

void StencilPanel::newGroup(const QString &libId)
{
    bool ok = false;
    const QString name = QInputDialog::getText(this, tr("New group"), tr("Group name:"), QLineEdit::Normal, {}, &ok).trimmed();
    if (!ok || name.isEmpty())
        return;
    m_collapsed.remove(libId);
    if (libId == kPersonal) {
        QList<PersonalGroup> groups = StencilLibrary::instance().personalGroups();
        for (const PersonalGroup &g : groups)
            if (g.name == name)
                return;
        groups << PersonalGroup{name, {}};
        QString err;
        if (!StencilLibrary::instance().setPersonalGroups(groups, &err))
            QMessageBox::warning(this, tr("New group"), err);
        return;
    }
    QStringList groups = StencilLibrary::instance().groupsOf(libId);
    if (groups.contains(name))
        return;
    groups << name;
    QList<std::pair<QString, QString>> shapes;
    for (const Stencil *s : StencilLibrary::instance().stencilsOf(libId))
        shapes << std::pair{s->fullId, s->category};
    m_collapsed.remove(libId);
    StencilLibrary::instance().arrangeLibrary(libId, groups, shapes);
}

void StencilPanel::renameGroup(const QString &libId, const QString &group)
{
    bool ok = false;
    const QString name = QInputDialog::getText(this, tr("Rename group"), tr("Group name:"), QLineEdit::Normal, group, &ok)
                             .trimmed();
    if (!ok || name.isEmpty() || name == group)
        return;
    if (libId == kPersonal) {
        QList<PersonalGroup> groups = StencilLibrary::instance().personalGroups();
        for (const PersonalGroup &g : groups)
            if (g.name == name) {
                QMessageBox::information(this, tr("Rename group"), tr("There is already a group called \"%1\".").arg(name));
                return;
            }
        for (PersonalGroup &g : groups)
            if (g.name == group)
                g.name = name;
        if (m_collapsed.remove(libId + '/' + group))
            m_collapsed.insert(libId + '/' + name);
        QString err;
        if (!StencilLibrary::instance().setPersonalGroups(groups, &err))
            QMessageBox::warning(this, tr("Rename group"), err);
        return;
    }
    QStringList groups = StencilLibrary::instance().groupsOf(libId);
    if (groups.contains(name)) {
        QMessageBox::information(this, tr("Rename group"), tr("There is already a group called \"%1\".").arg(name));
        return;
    }
    const qsizetype at = groups.indexOf(group);
    if (at < 0)
        return;   // gone meanwhile
    groups.replace(at, name);
    QList<std::pair<QString, QString>> shapes;
    for (const Stencil *s : StencilLibrary::instance().stencilsOf(libId))
        shapes << std::pair{s->fullId, s->category == group ? name : s->category};
    StencilLibrary::instance().arrangeLibrary(libId, groups, shapes);
}

void StencilPanel::deleteGroup(const QString &libId, const QString &group)
{
    if (libId == kPersonal) {
        QList<PersonalGroup> groups = StencilLibrary::instance().personalGroups();
        groups.erase(std::remove_if(groups.begin(), groups.end(), [&](const PersonalGroup &g) { return g.name == group; }),
                     groups.end());
        QString err;
        if (!StencilLibrary::instance().setPersonalGroups(groups, &err))
            QMessageBox::warning(this, tr("Delete group"), err);
        return;
    }
    QStringList groups = StencilLibrary::instance().groupsOf(libId);
    groups.removeAll(group);
    QList<std::pair<QString, QString>> shapes;
    int moved = 0;
    for (const Stencil *s : StencilLibrary::instance().stencilsOf(libId)) {
        moved += s->category == group;
        shapes << std::pair{s->fullId, s->category == group ? QString() : s->category};
    }
    if (moved && !groups.contains(QString()))
        groups.prepend(QString());
    StencilLibrary::instance().arrangeLibrary(libId, groups, shapes);
}

void StencilPanel::addToPersonal(const QString &group, const QStringList &ids, const QString &suggested)
{
    QString name = group;
    if (name.isEmpty()) {
        bool ok = false;
        name = QInputDialog::getText(this, tr("New group"), tr("Group name:"), QLineEdit::Normal, suggested, &ok).trimmed();
        if (!ok || name.isEmpty())
            return;
    }
    m_collapsed.remove(kPersonal);
    m_collapsed.remove(kPersonal + '/' + name);
    QString err;
    if (!StencilLibrary::instance().addToPersonalGroup(name, ids, &err))
        QMessageBox::warning(this, tr("My groups"), err);
}

void StencilPanel::removeFromPersonal(const QString &group, const QStringList &ids)
{
    QList<PersonalGroup> groups = StencilLibrary::instance().personalGroups();
    for (PersonalGroup &g : groups)
        if (g.name == group)
            for (const QString &id : ids)
                g.shapes.removeAll(id);
    QString err;
    if (!StencilLibrary::instance().setPersonalGroups(groups, &err))
        QMessageBox::warning(this, tr("My groups"), err);
}

void StencilPanel::editShape(const QString &fullId)
{
    StencilLibrary &lib = StencilLibrary::instance();
    const Stencil *s = lib.find(fullId);
    if (!s)
        return;
    QDialog dlg(this);
    dlg.setWindowTitle(tr("Shape properties — %1").arg(s->name));
    auto *form = new QFormLayout(&dlg);
    auto *name = new QLineEdit(s->name, &dlg);
    auto *group = new QComboBox(&dlg);
    group->setEditable(true);
    for (const QString &g : lib.groupsOf(s->library))
        if (!g.isEmpty())
            group->addItem(g);
    group->setCurrentText(s->category);
    group->lineEdit()->setPlaceholderText(tr("General"));
    auto *keywords = new QLineEdit(s->keywords.join(QStringLiteral(", ")), &dlg);
    keywords->setPlaceholderText(tr("Comma separated: core, l3, datacenter"));
    auto *desc = new QPlainTextEdit(s->description, &dlg);
    desc->setMaximumHeight(70);
    auto *meta = new QTableWidget(0, 2, &dlg);
    meta->setHorizontalHeaderLabels({tr("Field"), tr("Value")});
    meta->horizontalHeader()->setStretchLastSection(true);
    meta->verticalHeader()->hide();
    for (auto it = s->metadata.cbegin(); it != s->metadata.cend(); ++it) {
        meta->insertRow(meta->rowCount());
        meta->setItem(meta->rowCount() - 1, 0, new QTableWidgetItem(it.key()));
        meta->setItem(meta->rowCount() - 1, 1, new QTableWidgetItem(it.value().toString()));
    }
    auto *metaButtons = new QHBoxLayout;
    auto *add = new QPushButton(QStringLiteral("+"), &dlg);
    auto *del = new QPushButton(QStringLiteral("−"), &dlg);
    add->setMaximumWidth(28);
    del->setMaximumWidth(28);
    connect(add, &QPushButton::clicked, &dlg, [meta] {
        meta->insertRow(meta->rowCount());
        meta->setItem(meta->rowCount() - 1, 0, new QTableWidgetItem);
        meta->setItem(meta->rowCount() - 1, 1, new QTableWidgetItem);
        meta->editItem(meta->item(meta->rowCount() - 1, 0));
    });
    connect(del, &QPushButton::clicked, &dlg, [meta] { if (meta->currentRow() >= 0) meta->removeRow(meta->currentRow()); });
    metaButtons->addWidget(add);
    metaButtons->addWidget(del);
    metaButtons->addStretch();
    auto *hint = new QLabel(tr("Metadata is searchable (field:value) and is copied into the device's fields "
                               "when you drop the shape on a page."), &dlg);
    hint->setWordWrap(true);
    form->addRow(tr("Name:"), name);
    form->addRow(tr("Group:"), group);
    form->addRow(tr("Keywords:"), keywords);
    form->addRow(tr("Description:"), desc);
    form->addRow(tr("Metadata:"), meta);
    form->addRow(QString(), metaButtons);
    form->addRow(hint);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    dlg.resize(460, 480);
    if (dlg.exec() != QDialog::Accepted)
        return;
    StencilMeta m;
    m.name = name->text();
    m.category = group->currentText().trimmed();
    for (const QString &k : keywords->text().split(','))
        if (!k.trimmed().isEmpty())
            m.keywords << k.trimmed();
    m.description = desc->toPlainText().trimmed();
    for (int r = 0; r < meta->rowCount(); ++r) {
        const QString k = meta->item(r, 0) ? meta->item(r, 0)->text().trimmed() : QString();
        const QString v = meta->item(r, 1) ? meta->item(r, 1)->text().trimmed() : QString();
        if (!k.isEmpty())
            m.metadata.insert(k, v);
    }
    QString err;
    if (!lib.updateStencil(fullId, m, &err))
        QMessageBox::warning(this, tr("Shape properties"), err);
}

QString StencilPanel::importPaths(const QStringList &paths, QStringList *addedIds)
{
    StencilLibrary &lib = StencilLibrary::instance();
    int added = 0;
    QStringList problems, libs;
    for (const QString &path : paths) {
        const QFileInfo fi(path);
        const QString ext = fi.suffix().toLower();
        QString err;
        if (ext == QLatin1String("vssx") || ext == QLatin1String("vstx") || ext == QLatin1String("vsdx")
            || (ext == QLatin1String("vss") && visioBinarySupported())) {
            const VisioImportResult r = importVisioStencil(path);
            if (!r.error.isEmpty()) {
                problems << QStringLiteral("%1: %2").arg(fi.fileName(), r.error);
                continue;
            }
            const QString libId = QStringLiteral("visio-") + StencilLibrary::slug(fi.completeBaseName());
            for (const VisioShape &sh : r.shapes) {
                Stencil proto;
                proto.name = sh.name;
                proto.svg = sh.svg;
                proto.ports = sh.ports;
                proto.defaultSize = sh.size;
                proto.description = sh.description;
                proto.metadata = sh.metadata;
                const QString id = lib.addToUserLibrary(libId, fi.completeBaseName(), proto, &err);
                if (id.isEmpty()) {
                    problems << QStringLiteral("%1 / %2: %3").arg(fi.fileName(), sh.name, err);
                } else {
                    ++added;
                    if (addedIds) *addedIds << id;
                }
            }
            if (!r.shapes.isEmpty())
                libs << fi.completeBaseName();
            for (const QString &s : r.skipped)
                problems << QStringLiteral("%1: %2").arg(fi.fileName(), s);
            continue;
        }
        QByteArray svg;
        if (ext == QLatin1String("svg")) {
            QFile f(path);
            if (f.open(QIODevice::ReadOnly))
                svg = f.readAll();
        } else if (ext == QLatin1String("emf") || ext == QLatin1String("wmf")) {
            QFile f(path);
            if (f.open(QIODevice::ReadOnly))
                svg = metafile::toSvg(f.readAll());
            if (svg.isEmpty()) {
                problems << QStringLiteral("%1: %2").arg(fi.fileName(), tr("picture NetDraft cannot draw"));
                continue;
            }
        } else {
            QImageReader reader(path);
            const QImage img = reader.read();
            if (img.isNull()) {
                problems << QStringLiteral("%1: %2").arg(fi.fileName(), reader.errorString());
                continue;
            }
            svg = StencilLibrary::imageToSvg(img);
        }
        const QString id = lib.addToUserLibrary(QStringLiteral("my-shapes"), tr("My shapes"), fi.completeBaseName(),
                                                svg, QString(), {}, QSizeF(), &err);
        if (id.isEmpty()) {
            problems << QStringLiteral("%1: %2").arg(fi.fileName(), err);
        } else {
            ++added;
            if (addedIds) *addedIds << id;
            if (!libs.contains(tr("My shapes")))
                libs << tr("My shapes");
        }
    }
    QString msg = tr("%n shape(s) added", nullptr, added);
    if (!libs.isEmpty())
        msg += tr(" to: %1").arg(libs.join(QStringLiteral(", ")));
    msg += '.';
    if (!problems.isEmpty()) {
        QStringList shown = problems.mid(0, 15);
        if (problems.size() > 15)
            shown << tr("…and %1 more").arg(problems.size() - 15);
        msg += QStringLiteral("\n\n") + tr("Not imported:") + QStringLiteral("\n") + shown.join('\n');
    }
    return msg;
}

void StencilPanel::importFiles()
{
    const QString filter = visioBinarySupported()
        ? tr("Shapes (*.svg *.png *.jpg *.jpeg *.emf *.wmf *.vssx *.vss);;SVG pictures (*.svg);;Pictures (*.png *.jpg *.jpeg);;"
             "Windows metafiles (*.emf *.wmf);;Visio stencils (*.vssx *.vss)")
        : tr("Shapes (*.svg *.png *.jpg *.jpeg *.emf *.wmf *.vssx);;SVG pictures (*.svg);;Pictures (*.png *.jpg *.jpeg);;"
             "Windows metafiles (*.emf *.wmf);;Visio stencils (*.vssx)");
    const QStringList paths = QFileDialog::getOpenFileNames(this, tr("Import shapes"), {}, filter);
    if (paths.isEmpty())
        return;
    const QString msg = importPaths(paths);
    QMessageBox::information(this, tr("Import shapes"), msg);
}

void StencilPanel::contextMenu(const QPoint &pos)
{
    QTreeWidgetItem *item = m_tree->itemAt(pos);
    StencilLibrary &lib = StencilLibrary::instance();
    QMenu menu(this);
    const QString libId = libOf(item);
    const QString id = kindOf(item) == ShapeItem ? item->data(0, kIdRole).toString() : QString();
    if (!id.isEmpty()) {
        // Every selected shape, for the personal group actions.
        QStringList ids;
        for (QTreeWidgetItem *it : m_tree->selectedItems())
            if (kindOf(it) == ShapeItem && libOf(it) == libId && !ids.contains(it->data(0, kIdRole).toString()))
                ids << it->data(0, kIdRole).toString();
        if (!ids.contains(id))
            ids = QStringList{id};
        if (libId == kPersonal) {
            const QString g = item->data(0, kGroupRole).toString();
            menu.addAction(tr("Remove from \"%1\"").arg(g), this, [this, g, ids] { removeFromPersonal(g, ids); })
                ->setToolTip(tr("The shape stays in its library"));
        }
        QMenu *mine = menu.addMenu(tr("Add to &My Group"));
        for (const PersonalGroup &g : lib.personalGroups())
            if (!(libId == kPersonal && g.name == item->data(0, kGroupRole).toString()))
                mine->addAction(g.name, this, [this, n = g.name, ids] { addToPersonal(n, ids, {}); });
        if (!mine->isEmpty())
            mine->addSeparator();
        mine->addAction(tr("New Group…"), this, [this, ids] { addToPersonal({}, ids, {}); });
        menu.addSeparator();
        menu.addAction(tr("Shape &Properties…"), this, [this, id] { editShape(id); });
        menu.addAction(tr("&Connection Points…"), this, [this, id] { PortEditor::editStencil(id, this); });
        if (lib.isUserStencil(id)) {
            menu.addAction(tr("Remove from Library"), this, [this, id, &lib] {
                const Stencil *s = lib.find(id);
                if (!s)
                    return;
                if (QMessageBox::question(this, tr("Remove shape"),
                                          tr("Remove \"%1\" from your library? Drawings that use it keep their own copy.")
                                              .arg(s->name))
                    != QMessageBox::Yes)
                    return;
                QString err;
                if (!lib.removeUserStencil(id, &err))
                    QMessageBox::warning(this, tr("Remove shape"), err);
            });
        }
        const StencilLibraryInfo *info = lib.find(id) ? lib.libraryInfo(lib.find(id)->library) : nullptr;
        if (info && !info->user) {
            menu.addAction(tr("Copy to My Shapes"), this, [this, id, &lib] {
                const Stencil *s = lib.find(id);
                if (!s)
                    return;
                QString err;
                if (lib.addToUserLibrary(QStringLiteral("my-shapes"), tr("My shapes"), *s, &err).isEmpty())
                    QMessageBox::warning(this, tr("Copy to My Shapes"), err);
            });
        }
        menu.addSeparator();
    }
    if (!libId.isEmpty()) {
        if (kindOf(item) == GroupItem && libId != kPersonal) {
            QStringList ids;
            for (int k = 0; k < item->childCount(); ++k)
                ids << item->child(k)->data(0, kIdRole).toString();
            const QString suggested = item->data(0, kGroupRole).toString().isEmpty()
                ? item->parent()->text(0) : item->data(0, kGroupRole).toString();
            if (!ids.isEmpty())
                menu.addAction(tr("Copy Group to My Groups"), this, [this, ids, suggested] {
                    addToPersonal({}, ids, suggested);
                });
        }
        menu.addAction(libId == kPersonal ? tr("&New Personal Group…") : tr("&New Group…"), this,
                       [this, libId] { newGroup(libId); });
        if (kindOf(item) == GroupItem && !item->data(0, kGroupRole).toString().isEmpty()) {
            const QString g = item->data(0, kGroupRole).toString();
            menu.addAction(tr("&Rename Group…"), this, [this, libId, g] { renameGroup(libId, g); });
            menu.addAction(tr("&Delete Group"), this, [this, libId, g] { deleteGroup(libId, g); })
                ->setToolTip(libId == kPersonal ? tr("The shapes stay in their libraries") : tr("Its shapes go to General"));
        }
        menu.addSeparator();
    }
    menu.addAction(tr("&Import Shapes…"), this, &StencilPanel::importFiles);
    menu.exec(m_tree->viewport()->mapToGlobal(pos));
}

} // namespace netd
