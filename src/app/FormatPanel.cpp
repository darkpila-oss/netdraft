// SPDX-License-Identifier: GPL-3.0-or-later
#include "app/FormatPanel.h"
#include "canvas/DiagramScene.h"
#include "canvas/LinkItem.h"

#include "canvas/AnnotationItem.h"
#include "canvas/NodeItem.h"
#include "core/DrawShapes.h"

#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>

namespace netd {

static void fillCombo(QComboBox *c, const QList<QPair<QString, QString>> &items)
{
    for (const auto &[value, text] : items)
        c->addItem(text, value);
}

static void setComboValue(QComboBox *c, const QString &value)
{
    const int i = c->findData(value);
    c->setCurrentIndex(i);
}

static void paintSwatch(QPushButton *b, const QString &color)
{
    if (color.isEmpty()) {
        b->setText(QObject::tr("None"));
        b->setStyleSheet(QString());
        return;
    }
    // Only a parsed colour goes into the style sheet: the text comes from the
    // file (or an AI client) and could otherwise carry style rules of its own.
    const QColor c(color);
    if (!c.isValid()) {
        b->setText(color.left(32));
        b->setStyleSheet(QString());
        return;
    }
    b->setText(color.left(32));
    b->setStyleSheet(QStringLiteral("QPushButton { background: rgba(%1, %2, %3, %4); color: %5; }")
                         .arg(c.red())
                         .arg(c.green())
                         .arg(c.blue())
                         .arg(c.alpha())
                         .arg(c.lightness() > 140 ? "black" : "white"));
}

FormatPanel::FormatPanel(DiagramScene *scene, QWidget *parent)
    : QWidget(parent), m_scene(scene)
{
    m_lineBox = new QGroupBox(tr("Line"), this);
    auto *form = new QFormLayout(m_lineBox);
    m_route = new QComboBox(m_lineBox);
    fillCombo(m_route, {{"orthogonal", tr("Right angle")}, {"straight", tr("Straight")}, {"curved", tr("Curved")}});
    m_lineColor = new QPushButton(m_lineBox);
    m_lineWidth = new QDoubleSpinBox(m_lineBox);
    m_lineWidth->setRange(0.5, 12);
    m_lineWidth->setSingleStep(0.5);
    m_lineWidth->setSuffix(tr(" pt"));
    m_dash = new QComboBox(m_lineBox);
    fillCombo(m_dash, {{"solid", tr("Solid")}, {"dash", tr("Dashed")}, {"dot", tr("Dotted")}, {"dashdot", tr("Dash-dot")}});
    const QList<QPair<QString, QString>> arrows{{"none", tr("None")}, {"arrow", tr("Arrow")}, {"open", tr("Open arrow")}, {"dot", tr("Dot")}};
    m_arrowStart = new QComboBox(m_lineBox);
    fillCombo(m_arrowStart, arrows);
    m_arrowEnd = new QComboBox(m_lineBox);
    fillCombo(m_arrowEnd, arrows);
    m_resetRoute = new QPushButton(tr("Reset route"), m_lineBox);
    m_resetRoute->setToolTip(tr("Forget manual bend points and route automatically around shapes"));

    form->addRow(tr("Route"), m_route);
    form->addRow(tr("Colour"), m_lineColor);
    form->addRow(tr("Width"), m_lineWidth);
    form->addRow(tr("Pattern"), m_dash);
    form->addRow(tr("Start"), m_arrowStart);
    form->addRow(tr("End"), m_arrowEnd);
    form->addRow(QString(), m_resetRoute);

    for (QComboBox *c : {m_route, m_dash, m_arrowStart, m_arrowEnd})
        connect(c, &QComboBox::currentIndexChanged, this, &FormatPanel::applyLine);
    connect(m_lineWidth, &QDoubleSpinBox::valueChanged, this, &FormatPanel::applyLine);
    connect(m_lineColor, &QPushButton::clicked, this, &FormatPanel::pickLineColor);
    connect(m_resetRoute, &QPushButton::clicked, this, [this] { m_scene->resetSelectedRoutes(); });

    // Text: device labels and annotations.
    m_textBox = new QGroupBox(tr("Text"), this);
    auto *tf = new QFormLayout(m_textBox);
    m_textColor = colorButton(m_textBox, &m_textColorValue, false, [this] { applyText(); });
    m_fontSize = new QDoubleSpinBox(m_textBox);
    m_fontSize->setRange(4, 72);
    m_fontSize->setSuffix(tr(" pt"));
    m_bold = new QCheckBox(tr("Bold"), m_textBox);
    m_italic = new QCheckBox(tr("Italic"), m_textBox);
    m_align = new QComboBox(m_textBox);
    fillCombo(m_align, {{"left", tr("Left")}, {"center", tr("Centre")}, {"right", tr("Right")}});
    auto *bi = new QHBoxLayout;
    bi->addWidget(m_bold);
    bi->addWidget(m_italic);
    tf->addRow(tr("Colour"), m_textColor);
    tf->addRow(tr("Size"), m_fontSize);
    tf->addRow(QString(), bi);
    tf->addRow(tr("Align"), m_align);
    connect(m_fontSize, &QDoubleSpinBox::valueChanged, this, &FormatPanel::applyText);
    connect(m_bold, &QCheckBox::toggled, this, &FormatPanel::applyText);
    connect(m_italic, &QCheckBox::toggled, this, &FormatPanel::applyText);
    connect(m_align, &QComboBox::currentIndexChanged, this, &FormatPanel::applyText);

    // Fill and outline: text boxes, containers, callouts.
    m_shapeBox = new QGroupBox(tr("Fill and outline"), this);
    auto *sf = new QFormLayout(m_shapeBox);
    m_fill = colorButton(m_shapeBox, &m_fillValue, true, [this] { applyShape(); });
    m_outline = colorButton(m_shapeBox, &m_outlineValue, true, [this] { applyShape(); });
    m_outlineWidth = new QDoubleSpinBox(m_shapeBox);
    m_outlineWidth->setRange(0.5, 40);
    m_outlineWidth->setSingleStep(0.5);
    m_outlineWidth->setSuffix(tr(" pt"));
    m_outlineDash = new QComboBox(m_shapeBox);
    fillCombo(m_outlineDash, {{"solid", tr("Solid")}, {"dash", tr("Dashed")}, {"dot", tr("Dotted")}, {"dashdot", tr("Dash-dot")}});
    auto opacitySpin = [this](QWidget *parent) {
        auto *sp = new QDoubleSpinBox(parent);
        sp->setRange(0, 100);
        sp->setDecimals(0);
        sp->setSingleStep(10);
        sp->setSuffix(QStringLiteral(" %"));
        sp->setToolTip(tr("Opacity: 100% solid, lower values let what is behind show through"));
        connect(sp, &QDoubleSpinBox::valueChanged, this, &FormatPanel::applyShape);
        return sp;
    };
    m_fillOpacity = opacitySpin(m_shapeBox);
    m_outlineOpacity = opacitySpin(m_shapeBox);
    m_drawShape = new QComboBox(m_shapeBox);
    for (const DrawShapeInfo &d : drawShapes())
        m_drawShape->addItem(drawShapeName(d.id), d.id);
    m_shapeArrowStart = new QComboBox(m_shapeBox);
    fillCombo(m_shapeArrowStart, arrows);
    m_shapeArrowEnd = new QComboBox(m_shapeBox);
    fillCombo(m_shapeArrowEnd, arrows);
    m_closed = new QCheckBox(tr("Closed"), m_shapeBox);
    m_closed->setToolTip(tr("Join the last point to the first, making a fillable shape"));
    m_smooth = new QCheckBox(tr("Smooth"), m_shapeBox);
    m_smooth->setToolTip(tr("Draw a curve through the points instead of straight sides"));
    m_pathFlags = new QWidget(m_shapeBox);
    auto *pf = new QHBoxLayout(m_pathFlags);
    pf->setContentsMargins(0, 0, 0, 0);
    pf->addWidget(m_closed);
    pf->addWidget(m_smooth);
    m_shapeForm = sf;
    sf->addRow(tr("Shape"), m_drawShape);
    sf->addRow(tr("Fill"), m_fill);
    sf->addRow(tr("Fill opacity"), m_fillOpacity);
    sf->addRow(tr("Outline"), m_outline);
    sf->addRow(tr("Outline opacity"), m_outlineOpacity);
    sf->addRow(tr("Width"), m_outlineWidth);
    sf->addRow(tr("Pattern"), m_outlineDash);
    sf->addRow(tr("Start"), m_shapeArrowStart);
    sf->addRow(tr("End"), m_shapeArrowEnd);
    sf->addRow(QString(), m_pathFlags);
    connect(m_outlineWidth, &QDoubleSpinBox::valueChanged, this, &FormatPanel::applyShape);
    connect(m_outlineDash, &QComboBox::currentIndexChanged, this, &FormatPanel::applyShape);
    connect(m_shapeArrowStart, &QComboBox::currentIndexChanged, this, &FormatPanel::applyShape);
    connect(m_shapeArrowEnd, &QComboBox::currentIndexChanged, this, &FormatPanel::applyShape);
    connect(m_drawShape, &QComboBox::currentIndexChanged, this, &FormatPanel::applyDrawing);
    connect(m_closed, &QCheckBox::toggled, this, &FormatPanel::applyDrawing);
    connect(m_smooth, &QCheckBox::toggled, this, &FormatPanel::applyDrawing);

    auto *lay = new QVBoxLayout(this);
    lay->addWidget(m_textBox);
    lay->addWidget(m_shapeBox);
    lay->addWidget(m_lineBox);
    auto *hint = new QLabel(tr("Select a device, link, text box, container or drawing shape to format it."), this);
    hint->setWordWrap(true);
    m_empty = hint;
    lay->addWidget(m_empty);
    lay->addStretch();

    m_scene = nullptr;
    setScene(scene);
}

void FormatPanel::setScene(DiagramScene *scene)
{
    if (m_scene)
        disconnect(m_scene, nullptr, this, nullptr);
    m_scene = scene;
    connect(scene, &QGraphicsScene::selectionChanged, this, &FormatPanel::refresh);
    connect(scene, &DiagramScene::documentChanged, this, &FormatPanel::refresh);
    refresh();
}

void FormatPanel::refresh()
{
    m_updating = true;
    const QList<LinkItem *> links = m_scene->selectedLinks();
    const QList<NodeItem *> nodes = m_scene->selectedNodes();
    const QList<AnnotationItem *> anns = m_scene->selectedAnnotations();
    m_lineBox->setVisible(!links.isEmpty());
    const bool onlyLines = !anns.isEmpty() && nodes.isEmpty()
        && std::all_of(anns.begin(), anns.end(), [](AnnotationItem *a) { return a->isPath(); });
    m_textBox->setVisible((!nodes.isEmpty() || !anns.isEmpty()) && !onlyLines);
    m_shapeBox->setVisible(!anns.isEmpty());
    m_empty->setVisible(links.isEmpty() && nodes.isEmpty() && anns.isEmpty());
    if (!nodes.isEmpty() || !anns.isEmpty()) {
        const ShapeStyle st = !anns.isEmpty() ? anns.first()->data().style : nodes.first()->data().labelStyle;
        m_textColorValue = st.textColor;
        paintSwatch(m_textColor, st.textColor);
        m_fontSize->setValue(st.fontSize);
        m_bold->setChecked(st.bold);
        m_italic->setChecked(st.italic);
        setComboValue(m_align, st.align);
        if (!anns.isEmpty()) {
            bool anyShape = false, anyOpenPath = false, anyPath = false;
            for (AnnotationItem *a : anns) {
                anyShape |= a->kind() == QLatin1String("shape");
                anyPath |= a->isPath();
                anyOpenPath |= a->isPath() && !a->data().closed;
            }
            m_shapeForm->setRowVisible(m_drawShape, anyShape);
            m_shapeForm->setRowVisible(m_shapeArrowStart, anyOpenPath);
            m_shapeForm->setRowVisible(m_shapeArrowEnd, anyOpenPath);
            m_shapeForm->setRowVisible(m_pathFlags, anyPath);
            if (anyShape) {
                for (AnnotationItem *a : anns)
                    if (a->kind() == QLatin1String("shape")) {
                        setComboValue(m_drawShape, a->data().shape);
                        break;
                    }
            }
            if (anyPath) {
                for (AnnotationItem *a : anns)
                    if (a->isPath()) {
                        m_closed->setChecked(a->data().closed);
                        m_smooth->setChecked(a->data().smooth);
                        break;
                    }
            }
            m_fillOpacity->setValue(qRound(st.fillOpacity * 100));
            m_outlineOpacity->setValue(qRound(st.lineOpacity * 100));
            setComboValue(m_shapeArrowStart, st.arrowStart);
            setComboValue(m_shapeArrowEnd, st.arrowEnd);
            m_fillValue = st.fill;
            paintSwatch(m_fill, st.fill);
            m_outlineValue = st.line;
            paintSwatch(m_outline, st.line);
            m_outlineWidth->setValue(st.lineWidth);
            setComboValue(m_outlineDash, st.dash);
        }
    }
    if (!links.isEmpty()) {
        // Show the first link's values; edits go to all selected links.
        const Link d = links.first()->data();
        setComboValue(m_route, d.route);
        m_lineColorValue = d.style.color;
        paintSwatch(m_lineColor, d.style.color);
        m_lineWidth->setValue(d.style.width);
        setComboValue(m_dash, d.style.dash);
        setComboValue(m_arrowStart, d.style.arrowStart);
        setComboValue(m_arrowEnd, d.style.arrowEnd);
    }
    m_updating = false;
}

QPushButton *FormatPanel::colorButton(QWidget *parent, QString *value, bool allowNone,
                                      const std::function<void()> &onChange)
{
    auto *b = new QPushButton(parent);
    connect(b, &QPushButton::clicked, this, [this, b, value, allowNone, onChange] {
        QColorDialog dlg(QColor(value->isEmpty() ? QStringLiteral("#ffffff") : *value), this);
        const DiagramScene *scene = m_scene;
        const QList<QGraphicsItem *> selected = m_scene->selectedItems();
        bool noneChosen = false;
        if (allowNone) {
            dlg.setOption(QColorDialog::DontUseNativeDialog);   // the system dialog has no room for the button
            // "No colour" = transparent fill / no outline.
            auto *none = new QPushButton(tr("No colour"), &dlg);
            dlg.layout()->addWidget(none);
            connect(none, &QPushButton::clicked, &dlg, [&dlg, &noneChosen] { noneChosen = true; dlg.reject(); });
        }
        const int r = dlg.exec();
        // An AI assistant changed the page or the selection meanwhile: the colour
        // was meant for something else.
        if (m_scene != scene || m_scene->selectedItems() != selected)
            return;
        if (noneChosen)
            value->clear();
        else if (r == QDialog::Accepted)
            *value = dlg.selectedColor().name();
        else
            return;
        paintSwatch(b, *value);
        onChange();
    });
    return b;
}

void FormatPanel::applyText()
{
    if (m_updating)
        return;
    const QString color = m_textColorValue;
    const qreal size = m_fontSize->value();
    const bool bold = m_bold->isChecked(), italic = m_italic->isChecked();
    const QString align = m_align->currentData().toString();
    m_scene->editTextStyle([=](ShapeStyle &s) {
        s.textColor = color; s.fontSize = size; s.bold = bold; s.italic = italic;
        if (!align.isEmpty()) s.align = align;
    }, tr("Format text"));
}

void FormatPanel::applyShape()
{
    if (m_updating)
        return;
    const QString fill = m_fillValue, line = m_outlineValue;
    const qreal width = m_outlineWidth->value();
    const QString dash = m_outlineDash->currentData().toString();
    const qreal fillOpacity = m_fillOpacity->value() / 100.0, lineOpacity = m_outlineOpacity->value() / 100.0;
    const bool arrows = m_shapeForm->isRowVisible(m_shapeArrowStart);
    const QString arrowStart = m_shapeArrowStart->currentData().toString();
    const QString arrowEnd = m_shapeArrowEnd->currentData().toString();
    m_scene->editShapeStyle([=](ShapeStyle &s) {
        s.fill = fill; s.line = line; s.lineWidth = width; s.dash = dash;
        s.fillOpacity = fillOpacity; s.lineOpacity = lineOpacity;
        if (arrows) { s.arrowStart = arrowStart; s.arrowEnd = arrowEnd; }
    }, tr("Format shape"));
}

void FormatPanel::applyDrawing()
{
    if (m_updating)
        return;
    const QString shape = m_drawShape->currentData().toString();
    const bool shapeShown = m_shapeForm->isRowVisible(m_drawShape);
    const bool closed = m_closed->isChecked(), smooth = m_smooth->isChecked();
    m_scene->editAnnotations([=](Annotation &a) {
        if (a.kind == QLatin1String("shape") && shapeShown && !shape.isEmpty())
            a.shape = shape;
        if (a.kind == QLatin1String("path")) {
            a.closed = closed && a.points.size() >= 3;
            a.smooth = smooth;
        }
    }, tr("Change shape"));
}

void FormatPanel::pickLineColor()
{
    const DiagramScene *scene = m_scene;
    const QList<QGraphicsItem *> selected = m_scene->selectedItems();
    const QColor c = QColorDialog::getColor(QColor(m_lineColorValue), this, tr("Line colour"));
    if (!c.isValid() || m_scene != scene || m_scene->selectedItems() != selected)
        return;
    m_lineColorValue = c.name();
    paintSwatch(m_lineColor, m_lineColorValue);
    applyLine();
}

void FormatPanel::applyLine()
{
    if (m_updating)
        return;
    QHash<LinkItem *, Link> after;
    for (LinkItem *l : m_scene->selectedLinks()) {
        Link d = l->data();
        const Link old = d;
        const QString route = m_route->currentData().toString();
        if (route != d.route)
            d.waypoints.clear();  // bends of one route type don't suit another
        d.route = route;
        d.style.color = m_lineColorValue;
        d.style.width = m_lineWidth->value();
        d.style.dash = m_dash->currentData().toString();
        d.style.arrowStart = m_arrowStart->currentData().toString();
        d.style.arrowEnd = m_arrowEnd->currentData().toString();
        if (!(d.style == old.style) || d.route != old.route)
            after.insert(l, d);
    }
    m_scene->setLinksData(after, tr("Format line"));
}

} // namespace netd
