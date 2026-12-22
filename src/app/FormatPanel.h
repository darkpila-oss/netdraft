// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QWidget>
#include <functional>

class QComboBox;
class QDoubleSpinBox;
class QPushButton;
class QGroupBox;
class QCheckBox;
class QToolButton;
class QFormLayout;

namespace netd {

class DiagramScene;

// Line and text formatting of the selection. Changes apply to every
// selected object of the right kind, as one undo step.
class FormatPanel : public QWidget {
    Q_OBJECT
public:
    FormatPanel(DiagramScene *scene, QWidget *parent = nullptr);
    void setScene(DiagramScene *scene);

private:
    void refresh();
    void applyLine();
    void pickLineColor();
    void applyText();
    void applyShape();
    QPushButton *colorButton(QWidget *parent, QString *value, bool allowNone, const std::function<void()> &onChange);

    DiagramScene *m_scene;
    bool m_updating = false;

    QGroupBox *m_lineBox;
    QComboBox *m_route;
    QPushButton *m_lineColor;
    QString m_lineColorValue;
    QDoubleSpinBox *m_lineWidth;
    QComboBox *m_dash;
    QComboBox *m_arrowStart, *m_arrowEnd;
    QPushButton *m_resetRoute;
    QWidget *m_empty;

    QGroupBox *m_textBox;
    QPushButton *m_textColor;
    QString m_textColorValue;
    QDoubleSpinBox *m_fontSize;
    QCheckBox *m_bold, *m_italic;
    QComboBox *m_align;

    QGroupBox *m_shapeBox;
    QPushButton *m_fill, *m_outline;
    QString m_fillValue, m_outlineValue;
    QDoubleSpinBox *m_outlineWidth;
    QComboBox *m_outlineDash;
    QDoubleSpinBox *m_fillOpacity, *m_outlineOpacity;
    QComboBox *m_drawShape;           // which shape (drawing shapes only)
    QComboBox *m_shapeArrowStart, *m_shapeArrowEnd;   // open lines only
    QCheckBox *m_closed, *m_smooth;   // lines only
    QFormLayout *m_shapeForm;
    QWidget *m_pathFlags;
    void applyDrawing();
};

} // namespace netd
