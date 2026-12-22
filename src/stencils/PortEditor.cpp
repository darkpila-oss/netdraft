// SPDX-License-Identifier: GPL-3.0-or-later
#include "stencils/PortEditor.h"
#include "stencils/StencilLibrary.h"

#include <QCheckBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QScrollArea>
#include <QSlider>
#include <QSpinBox>
#include <QSvgRenderer>
#include <QTableWidget>
#include <QVBoxLayout>
#include <algorithm>
#include <numeric>

namespace netd {

// The picture, enlarged, with the points on top.
class PortCanvas : public QWidget {
public:
    PortCanvas(PortEditor *ed, QWidget *parent) : QWidget(parent), m_ed(ed)
    {
        setFocusPolicy(Qt::StrongFocus);
        setMouseTracking(true);
    }

    void setZoom(double z)
    {
        m_zoom = z;
        const QSizeF base = baseSize();
        setFixedSize((base * m_zoom).toSize() + QSize(2 * kMargin, 2 * kMargin));
        update();
    }

private:
    static constexpr int kMargin = 24;
    PortEditor *m_ed;
    double m_zoom = 1;
    int m_drag = -1;
    QPointF m_pressRel;
    QList<QPointF> m_dragStart;
    bool m_moved = false;

    QSizeF baseSize() const
    {
        // Fit 760 px wide or 420 px high at zoom 1, whichever comes first.
        return m_ed->m_stencil.defaultSize.scaled(QSizeF(760, 420), Qt::KeepAspectRatio);
    }
    QRectF body() const { return QRectF(QPointF(kMargin, kMargin), baseSize() * m_zoom); }
    QPointF toWidget(QPointF rel) const
    {
        const QRectF b = body();
        return {b.left() + rel.x() * b.width(), b.top() + rel.y() * b.height()};
    }
    QPointF toRel(QPointF w) const
    {
        const QRectF b = body();
        if (b.width() <= 0 || b.height() <= 0)
            return {0.5, 0.5};   // a shape with no size
        return {std::clamp((w.x() - b.left()) / b.width(), 0.0, 1.0), std::clamp((w.y() - b.top()) / b.height(), 0.0, 1.0)};
    }
    int hit(QPointF w) const
    {
        for (int i = int(m_ed->m_ports.size()) - 1; i >= 0; --i)
            if (QLineF(toWidget(m_ed->m_ports[i]), w).length() <= 7)
                return i;
        return -1;
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.fillRect(rect(), QColor(0xf1, 0xf5, 0xf9));
        const QRectF b = body();
        p.fillRect(b, Qt::white);
        if (m_ed->m_stencil.renderer)
            m_ed->m_stencil.renderer->render(&p, b);
        p.setPen(QPen(QColor(0x94, 0xa3, 0xb8), 1, Qt::DashLine));
        p.setBrush(Qt::NoBrush);
        p.drawRect(b);
        QFont f = font();
        f.setPointSizeF(7.5);
        p.setFont(f);
        for (int i = 0; i < m_ed->m_ports.size(); ++i) {
            const QPointF c = toWidget(m_ed->m_ports[i]);
            const bool sel = m_ed->m_selected.contains(i);
            p.setPen(QPen(sel ? QColor(0xdc, 0x26, 0x26) : QColor(0x25, 0x63, 0xeb), 2));
            p.setBrush(sel ? QColor(0xfe, 0xe2, 0xe2) : QColor(0xdb, 0xea, 0xfe, 220));
            p.drawEllipse(c, 5, 5);
            const QString label = m_ed->m_names.value(i).isEmpty() ? QString::number(i + 1) : m_ed->m_names.value(i);
            p.setPen(QColor(0x0f, 0x17, 0x2a));
            p.drawText(QRectF(c.x() - 40, c.y() + 6, 80, 12), Qt::AlignHCenter | Qt::AlignTop, label);
        }
    }

    void mousePressEvent(QMouseEvent *e) override
    {
        setFocus();
        const QPointF pos = e->position();
        const int i = hit(pos);
        m_moved = false;
        if (e->button() != Qt::LeftButton)
            return;
        if (i < 0) {
            // Empty place: a new point.
            m_ed->m_ports << toRel(pos);
            m_ed->m_names << QString();
            m_ed->m_selected = {int(m_ed->m_ports.size()) - 1};
            m_drag = int(m_ed->m_ports.size()) - 1;
            m_ed->changed();
        } else {
            if (e->modifiers() & Qt::ControlModifier) {
                if (m_ed->m_selected.contains(i)) m_ed->m_selected.remove(i); else m_ed->m_selected.insert(i);
            } else if (!m_ed->m_selected.contains(i)) {
                m_ed->m_selected = {i};
            }
            m_drag = i;
            m_ed->refreshTable();
        }
        m_pressRel = toRel(pos);
        m_dragStart = m_ed->m_ports;
        update();
    }

    void mouseMoveEvent(QMouseEvent *e) override
    {
        const int i = hit(e->position());
        setCursor(i >= 0 ? Qt::SizeAllCursor : Qt::CrossCursor);
        if (m_drag < 0 || !(e->buttons() & Qt::LeftButton))
            return;
        QPointF d = toRel(e->position()) - m_pressRel;
        if (e->modifiers() & Qt::ShiftModifier) {   // keep the row or the column
            if (qAbs(d.x()) * baseSize().width() >= qAbs(d.y()) * baseSize().height()) d.setY(0); else d.setX(0);
        }
        for (int k : std::as_const(m_ed->m_selected))
            if (k < m_dragStart.size())
                m_ed->m_ports[k] = QPointF(std::clamp(m_dragStart[k].x() + d.x(), 0.0, 1.0),
                                           std::clamp(m_dragStart[k].y() + d.y(), 0.0, 1.0));
        m_moved = true;
        update();
    }

    void mouseReleaseEvent(QMouseEvent *) override
    {
        if (m_drag >= 0 && m_moved)
            m_ed->changed();
        m_drag = -1;
    }

    void mouseDoubleClickEvent(QMouseEvent *e) override
    {
        const int i = hit(e->position());
        if (i >= 0)
            m_ed->renamePort(i);
    }

    void keyPressEvent(QKeyEvent *e) override
    {
        if (e->key() == Qt::Key_Delete || e->key() == Qt::Key_Backspace) {
            m_ed->deleteSelected();
            return;
        }
        QPointF d;
        const double step = (e->modifiers() & Qt::ShiftModifier) ? 0.02 : 0.0025;
        switch (e->key()) {
        case Qt::Key_Left: d = {-step, 0}; break;
        case Qt::Key_Right: d = {step, 0}; break;
        case Qt::Key_Up: d = {0, -step}; break;
        case Qt::Key_Down: d = {0, step}; break;
        default: QWidget::keyPressEvent(e); return;
        }
        for (int k : std::as_const(m_ed->m_selected))
            m_ed->m_ports[k] = QPointF(std::clamp(m_ed->m_ports[k].x() + d.x(), 0.0, 1.0),
                                       std::clamp(m_ed->m_ports[k].y() + d.y(), 0.0, 1.0));
        m_ed->changed();
    }
};

PortEditor::PortEditor(const Stencil &stencil, QWidget *parent)
    : QDialog(parent), m_stencil(stencil), m_ports(stencil.ports), m_names(stencil.portNames)
{
    setWindowTitle(tr("Connection points — %1").arg(stencil.name));
    while (m_names.size() < m_ports.size())
        m_names << QString();

    m_canvas = new PortCanvas(this, this);
    m_scroll = new QScrollArea(this);
    m_scroll->setWidget(m_canvas);
    m_scroll->setAlignment(Qt::AlignCenter);
    m_scroll->setMinimumSize(680, 300);

    auto *zoom = new QSlider(Qt::Horizontal, this);
    zoom->setRange(50, 800);
    zoom->setValue(100);
    zoom->setMaximumWidth(160);
    connect(zoom, &QSlider::valueChanged, this, [this](int v) { m_canvas->setZoom(v / 100.0); });
    m_canvas->setZoom(1);

    m_table = new QTableWidget(0, 2, this);
    m_table->setHorizontalHeaderLabels({tr("#"), tr("Port name")});
    m_table->horizontalHeader()->setStretchLastSection(true);
    m_table->verticalHeader()->hide();
    m_table->setColumnWidth(0, 36);
    m_table->setMinimumWidth(200);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    connect(m_table, &QTableWidget::itemSelectionChanged, this, &PortEditor::selectionFromTable);
    connect(m_table, &QTableWidget::itemChanged, this, [this](QTableWidgetItem *it) {
        if (m_updating || it->column() != 1 || it->row() < 0 || it->row() >= m_names.size()) return;
        m_names[it->row()] = it->text().trimmed();
        m_canvas->update();
    });

    auto *row = new QPushButton(tr("Row of Ports…"), this);
    row->setToolTip(tr("Select the first and the last port of a row, then fill the ports in between"));
    connect(row, &QPushButton::clicked, this, &PortEditor::rowOfPorts);
    auto *del = new QPushButton(tr("Delete"), this);
    connect(del, &QPushButton::clicked, this, &PortEditor::deleteSelected);
    auto *sort = new QPushButton(tr("Sort"), this);
    sort->setToolTip(tr("Number the points top to bottom, left to right"));
    connect(sort, &QPushButton::clicked, this, &PortEditor::sortPorts);
    auto *reset = new QPushButton(tr("Default"), this);
    reset->setToolTip(tr("Back to one point in the middle of each side"));
    connect(reset, &QPushButton::clicked, this, [this] {
        m_ports = StencilLibrary::defaultPorts();
        m_names = QStringList(m_ports.size(), QString());
        m_selected.clear();
        changed();
    });
    auto *clear = new QPushButton(tr("Clear"), this);
    connect(clear, &QPushButton::clicked, this, [this] {
        m_ports.clear();
        m_names.clear();
        m_selected.clear();
        changed();
    });

    m_status = new QLabel(this);
    auto *help = new QLabel(tr("Click on a port in the picture to add a point. Drag to move (Shift: straight), "
                               "arrows to nudge, Delete to remove, double-click to name. Ctrl+click selects more."), this);
    help->setWordWrap(true);

    auto *side = new QVBoxLayout;
    side->addWidget(m_table, 1);
    auto *b1 = new QHBoxLayout;
    b1->addWidget(row);
    b1->addWidget(del);
    side->addLayout(b1);
    auto *b2 = new QHBoxLayout;
    b2->addWidget(sort);
    b2->addWidget(reset);
    b2->addWidget(clear);
    side->addLayout(b2);

    auto *main = new QHBoxLayout;
    auto *left = new QVBoxLayout;
    left->addWidget(m_scroll, 1);
    auto *zoomRow = new QHBoxLayout;
    zoomRow->addWidget(new QLabel(tr("Zoom"), this));
    zoomRow->addWidget(zoom);
    zoomRow->addStretch();
    zoomRow->addWidget(m_status);
    left->addLayout(zoomRow);
    main->addLayout(left, 3);
    main->addLayout(side, 1);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    auto *lay = new QVBoxLayout(this);
    lay->addWidget(help);
    lay->addLayout(main, 1);
    lay->addWidget(buttons);
    resize(980, 560);
    refreshTable();
}

void PortEditor::changed()
{
    refreshTable();
    m_canvas->update();
}

void PortEditor::refreshTable()
{
    m_updating = true;
    m_table->setRowCount(int(m_ports.size()));
    for (int i = 0; i < m_ports.size(); ++i) {
        auto *num = new QTableWidgetItem(QString::number(i + 1));
        num->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
        m_table->setItem(i, 0, num);
        m_table->setItem(i, 1, new QTableWidgetItem(m_names.value(i)));
    }
    m_table->clearSelection();
    for (int i : std::as_const(m_selected))
        if (i < m_table->rowCount())
            m_table->selectionModel()->select(m_table->model()->index(i, 0),
                                              QItemSelectionModel::Select | QItemSelectionModel::Rows);
    m_updating = false;
    m_status->setText(tr("%n point(s)", nullptr, int(m_ports.size())));
}

void PortEditor::selectionFromTable()
{
    if (m_updating)
        return;
    m_selected.clear();
    for (const QModelIndex &i : m_table->selectionModel()->selectedRows())
        m_selected.insert(i.row());
    m_canvas->update();
}

void PortEditor::renamePort(int index)
{
    bool ok = false;
    const QString n = QInputDialog::getText(this, tr("Port name"), tr("Name of point %1:").arg(index + 1),
                                            QLineEdit::Normal, m_names.value(index), &ok);
    if (ok) {
        m_names[index] = n.trimmed();
        changed();
    }
}

void PortEditor::deleteSelected()
{
    QList<int> sel(m_selected.begin(), m_selected.end());
    std::sort(sel.begin(), sel.end(), std::greater<int>());
    for (int i : sel) {
        m_ports.removeAt(i);
        m_names.removeAt(i);
    }
    m_selected.clear();
    changed();
}

void PortEditor::sortPorts()
{
    QList<int> idx(m_ports.size());
    std::iota(idx.begin(), idx.end(), 0);
    // Rows first (within ~2% of height), then left to right.
    // By height first; then points that follow each other within 2% of the
    // height make one row, sorted left to right. (A "close enough" comparison
    // inside the sort itself is not a strict weak order: undefined behaviour.)
    std::stable_sort(idx.begin(), idx.end(), [this](int a, int b) { return m_ports[a].y() < m_ports[b].y(); });
    for (qsizetype start = 0; start < idx.size();) {
        qsizetype end = start + 1;
        while (end < idx.size() && m_ports[idx[end]].y() - m_ports[idx[end - 1]].y() <= 0.02)
            ++end;
        std::stable_sort(idx.begin() + start, idx.begin() + end,
                         [this](int a, int b) { return m_ports[a].x() < m_ports[b].x(); });
        start = end;
    }
    QList<QPointF> p;
    QStringList n;
    for (int i : idx) {
        p << m_ports[i];
        n << m_names.value(i);
    }
    m_ports = p;
    m_names = n;
    m_selected.clear();
    changed();
}

void PortEditor::rowOfPorts()
{
    if (m_selected.size() != 2) {
        QMessageBox::information(this, tr("Row of ports"),
                                 tr("Place the first and the last port of the row, select both (Ctrl+click), "
                                    "then use Row of Ports to fill in the ones between."));
        return;
    }
    QList<int> ends(m_selected.begin(), m_selected.end());
    std::sort(ends.begin(), ends.end());
    QDialog dlg(this);
    dlg.setWindowTitle(tr("Row of ports"));
    auto *form = new QFormLayout(&dlg);
    auto *count = new QSpinBox(&dlg);
    count->setRange(3, 128);
    count->setValue(12);
    auto *prefix = new QLineEdit(&dlg);
    prefix->setPlaceholderText(tr("e.g. Gi1/0/ (optional)"));
    auto *first = new QSpinBox(&dlg);
    first->setRange(0, 9999);
    first->setValue(1);
    auto *step = new QSpinBox(&dlg);
    step->setRange(1, 8);
    step->setValue(1);
    step->setToolTip(tr("2 for rows of odd or even ports"));
    auto *named = new QCheckBox(tr("Name the ports"), &dlg);
    named->setChecked(true);
    form->addRow(tr("Ports in the row (both ends included):"), count);
    form->addRow(tr("Name prefix:"), prefix);
    form->addRow(tr("First number:"), first);
    form->addRow(tr("Step:"), step);
    form->addRow(named);
    auto *bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    form->addRow(bb);
    connect(bb, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    if (dlg.exec() != QDialog::Accepted)
        return;
    const QPointF a = m_ports[ends[0]], b = m_ports[ends[1]];
    const int n = count->value();
    // The two ends are replaced by the full row, in order, where the first end was.
    m_ports.removeAt(ends[1]);
    m_names.removeAt(ends[1]);
    m_ports.removeAt(ends[0]);
    m_names.removeAt(ends[0]);
    m_selected.clear();
    for (int i = 0; i < n; ++i) {
        const double t = double(i) / (n - 1);
        m_ports.insert(ends[0] + i, a + (b - a) * t);
        m_names.insert(ends[0] + i, named->isChecked() ? prefix->text() + QString::number(first->value() + i * step->value())
                                                       : QString());
        m_selected.insert(ends[0] + i);
    }
    changed();
}

bool PortEditor::editStencil(const QString &fullId, QWidget *parent)
{
    const Stencil *s = StencilLibrary::instance().find(fullId);
    if (!s)
        return false;
    PortEditor ed(*s, parent);
    if (ed.exec() != QDialog::Accepted)
        return false;
    QString err;
    if (!StencilLibrary::instance().setPorts(fullId, ed.ports(), ed.names(), &err)) {
        QMessageBox::warning(parent, tr("Connection points"), err);
        return false;
    }
    return true;
}

} // namespace netd
