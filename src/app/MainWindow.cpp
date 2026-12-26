// SPDX-License-Identifier: GPL-3.0-or-later
#include "app/MainWindow.h"
#include "app/ArrangeIcons.h"
#include "app/NotesPanel.h"
#include "app/AttachmentsPanel.h"
#include "app/FormatPanel.h"
#include "core/DrawShapes.h"
#include "app/LayersPanel.h"
#include "app/FindPanel.h"
#include "core/NetworkData.h"
#include "core/Layout.h"
#include "stencils/StencilLibrary.h"
#include "stencils/PortEditor.h"
#include "canvas/AnnotationItem.h"
#include "canvas/Commands.h"
#include <QUndoStack>
#include "app/PropertiesPanel.h"
#include "canvas/DiagramScene.h"
#include "canvas/NodeItem.h"
#include "canvas/DiagramView.h"
#include "stencils/StencilPanel.h"

#include <QActionGroup>
#include <QApplication>
#include <QClipboard>
#include <QInputDialog>
#include <QMimeData>
#include <QCloseEvent>
#include <QDockWidget>
#include <QFileDialog>
#include <QFileInfo>
#include <QGraphicsItem>
#include <QLabel>
#include <QMenuBar>
#include <QMessageBox>
#include <QPainter>
#include <QStatusBar>
#include <QSvgGenerator>
#include <QTimer>
#include <QToolBar>
#include <QUndoGroup>
#include <QTabBar>
#include <QToolButton>
#include <QBoxLayout>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QComboBox>
#include <QPdfWriter>
#include <QPageLayout>
#include <QPrinter>
#include <QPointer>
#include <QSaveFile>
#include <QPrintDialog>
#include <QSvgGenerator>
#include <QTreeWidget>
#include <QLocale>
#include <QFile>
#include <QLineEdit>
#include <algorithm>
#include <cmath>

namespace netd {

static const char *kFileFilter = QT_TRANSLATE_NOOP("MainWindow", "NetDraft diagram (*.netd)");
static const char *kOpenFilter = QT_TRANSLATE_NOOP("MainWindow", "All drawings (*.netd *.drawio *.dio *.vsdx *.vsd);;NetDraft diagram (*.netd);;draw.io diagram (*.drawio *.dio);;Visio drawing (*.vsdx *.vsd);;All files (*)");

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
    , m_undoGroup(new QUndoGroup(this))
    , m_view(new DiagramView(nullptr, this))
    , m_zoomLabel(new QLabel(QStringLiteral("100%"), this))
{
    // Start with one empty page.
    Document first;
    first.pageId = Document::newId();
    first.pageName = tr("Page 1");
    m_pages << createPage(first);
    m_scene = m_pages.first().scene;
    m_undo = m_pages.first().undo;
    m_view->setScene(m_scene);

    // Page tabs under the canvas.
    auto *central = new QWidget(this);
    auto *vl = new QVBoxLayout(central);
    vl->setContentsMargins(0, 0, 0, 0);
    vl->setSpacing(0);
    vl->addWidget(m_view, 1);
    auto *tabRow = new QHBoxLayout;
    tabRow->setContentsMargins(4, 0, 4, 2);
    m_tabs = new QTabBar(central);
    m_tabs->setShape(QTabBar::RoundedSouth);
    m_tabs->setDocumentMode(true);
    m_tabs->setExpanding(false);
    m_tabs->setMovable(false);
    m_tabs->setContextMenuPolicy(Qt::CustomContextMenu);
    auto *plus = new QToolButton(central);
    plus->setText(QStringLiteral("+"));
    plus->setToolTip(tr("Add a page"));
    plus->setAutoRaise(true);
    connect(plus, &QToolButton::clicked, this, [this] { addPage(false); });
    tabRow->addWidget(m_tabs);
    tabRow->addWidget(plus);
    tabRow->addStretch();
    vl->addLayout(tabRow);
    setCentralWidget(central);
    connect(m_tabs, &QTabBar::currentChanged, this, [this](int i) { if (i >= 0 && i != m_current) switchToPage(i); });
    connect(m_view, &DiagramView::contextMenuRequested, this, &MainWindow::showCanvasMenu);
    connect(m_tabs, &QTabBar::tabBarDoubleClicked, this, [this](int i) { if (i >= 0) renamePage(i); });

    auto *stencils = new QDockWidget(tr("Shapes"), this);
    stencils->setObjectName("shapesDock");
    stencils->setWidget(new StencilPanel(stencils));
    addDockWidget(Qt::LeftDockWidgetArea, stencils);

    auto *props = new QDockWidget(tr("Properties"), this);
    props->setObjectName("propertiesDock");
    m_props = new PropertiesPanel(m_scene, props);
    props->setWidget(m_props);
    m_propsDock = props;
    addDockWidget(Qt::RightDockWidgetArea, props);

    auto *format = new QDockWidget(tr("Format"), this);
    format->setObjectName("formatDock");
    m_format = new FormatPanel(m_scene, format);
    format->setWidget(m_format);
    addDockWidget(Qt::RightDockWidgetArea, format);
    m_formatDock = format;

    auto *layers = new QDockWidget(tr("Layers"), this);
    layers->setObjectName("layersDock");
    m_layers = new LayersPanel(m_scene, layers);
    layers->setWidget(m_layers);
    addDockWidget(Qt::RightDockWidgetArea, layers);
    m_layersDock = layers;

    m_notesDock = new QDockWidget(tr("Notes"), this);
    m_notesDock->setObjectName("notesDock");
    m_notes = new NotesPanel(m_scene, m_notesDock);
    m_notesDock->setWidget(m_notes);
    addDockWidget(Qt::RightDockWidgetArea, m_notesDock);
    splitDockWidget(props, m_notesDock, Qt::Vertical);

    m_filesDock = new QDockWidget(tr("Files and Relations"), this);
    m_filesDock->setObjectName("filesDock");
    m_files = new AttachmentsPanel(m_scene, [this] { return drawing(false); }, m_filesDock);
    m_filesDock->setWidget(m_files);
    addDockWidget(Qt::RightDockWidgetArea, m_filesDock);
    tabifyDockWidget(m_notesDock, m_filesDock);
    m_notesDock->raise();
    connect(m_files, &AttachmentsPanel::showItem, this, &MainWindow::showItem);
    tabifyDockWidget(props, format);
    tabifyDockWidget(format, layers);
    props->raise();

    statusBar()->addPermanentWidget(m_zoomLabel);
    connect(m_view, &DiagramView::zoomChanged, this,
            [this](qreal z) { m_zoomLabel->setText(QStringLiteral("%1%").arg(qRound(z * 100))); });
    connect(m_undoGroup, &QUndoGroup::cleanChanged, this, &MainWindow::updateTitle);

    buildActions();
    buildArrangeMenu();
    buildPageMenu();
    buildDataMenu();
    m_current = -1;
    switchToPage(0);
    refreshTabs();
    updateTitle();
    resize(1280, 800);
}

void MainWindow::buildActions()
{
    QMenu *file = menuBar()->addMenu(tr("&File"));
    QMenu *edit = menuBar()->addMenu(tr("&Edit"));
    QMenu *view = menuBar()->addMenu(tr("&View"));
    QMenu *insert = menuBar()->addMenu(tr("&Insert"));
    QMenu *formatMenu = menuBar()->addMenu(tr("F&ormat"));
    QToolBar *tb = addToolBar(tr("Main"));
    tb->setObjectName("mainToolbar");
    tb->setMovable(false);
    tb->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);

    auto act = [this](QMenu *m, const QString &text, QKeySequence key, auto slot) {
        QAction *a = m->addAction(text);
        a->setShortcut(key);
        connect(a, &QAction::triggered, this, slot);
        return a;
    };
    act(file, tr("&New"), QKeySequence::New, &MainWindow::newDocument);
    act(file, tr("&Open…"), QKeySequence::Open, &MainWindow::open);
    act(file, tr("&Save"), QKeySequence::Save, &MainWindow::save);
    act(file, tr("Save &As…"), QKeySequence::SaveAs, &MainWindow::saveAs);
    file->addSeparator();
    QAction *printAction = act(file, tr("&Print…"), QKeySequence::Print, &MainWindow::print);
    buildExchangeMenu(file, printAction);
    file->insertSeparator(printAction);
    file->addSeparator();
    act(file, tr("&Quit"), QKeySequence::Quit, &QWidget::close);

    QAction *undo = m_undoGroup->createUndoAction(this, tr("&Undo"));
    undo->setShortcut(QKeySequence::Undo);
    QAction *redo = m_undoGroup->createRedoAction(this, tr("&Redo"));
    redo->setShortcut(QKeySequence::Redo);
    edit->addAction(undo);
    edit->addAction(redo);
    edit->addSeparator();
    auto clip = [this, edit](const QString &text, const QKeySequence &key, auto fn) {
        QAction *a = edit->addAction(text);
        a->setShortcut(key);
        connect(a, &QAction::triggered, this, fn);
        m_needs1 << a;
        return a;
    };
    m_cutAct = clip(tr("Cu&t"), QKeySequence::Cut, [this] { copySelection(); m_scene->deleteSelection(); });
    m_copyAct = clip(tr("&Copy"), QKeySequence::Copy, [this] { copySelection(); });
    QAction *paste = edit->addAction(tr("&Paste"));
    paste->setShortcut(QKeySequence::Paste);
    connect(paste, &QAction::triggered, this, [this] { pasteClipboard(false); });
    m_pasteAct = paste;
    QAction *pasteIn = edit->addAction(tr("Paste in P&lace"));
    pasteIn->setShortcut(QKeySequence(tr("Ctrl+Shift+V")));
    connect(pasteIn, &QAction::triggered, this, [this] { pasteClipboard(true); });
    m_pasteInAct = pasteIn;
    m_dupAct = clip(tr("D&uplicate"), QKeySequence(tr("Ctrl+D")), [this] {
        m_scene->pasteFragment(m_scene->selectionFragment(), QPointF(20, 20));
    });
    edit->addSeparator();
    QAction *del = edit->addAction(tr("&Delete"));
    del->setShortcuts({QKeySequence::Delete, QKeySequence(Qt::Key_Backspace)});
    connect(del, &QAction::triggered, this, [this] { m_scene->deleteSelection(); });
    m_delAct = del;
    QAction *selAll = edit->addAction(tr("Select &All"));
    selAll->setShortcut(QKeySequence::SelectAll);
    connect(selAll, &QAction::triggered, this, [this] {
        for (QGraphicsItem *it : m_scene->items()) it->setSelected(true);
    });
    m_selAllAct = selAll;

    auto *modes = new QActionGroup(this);
    QAction *select = modes->addAction(tr("Select"));
    select->setCheckable(true);
    select->setChecked(true);
    select->setShortcut(QKeySequence(tr("V")));
    QAction *connectA = modes->addAction(tr("Connect"));
    connectA->setCheckable(true);
    connectA->setShortcut(QKeySequence(tr("C")));
    connect(select, &QAction::triggered, this, [this] { m_scene->setMode(DiagramScene::Mode::Select); });
    connect(connectA, &QAction::triggered, this, [this] { m_scene->setMode(DiagramScene::Mode::Connect); });
    QAction *textA = modes->addAction(tr("Text"));
    textA->setCheckable(true);
    textA->setShortcut(QKeySequence(tr("T")));
    textA->setToolTip(tr("Click on the page to add a text box (T)"));
    connect(textA, &QAction::triggered, this, [this] { m_scene->setMode(DiagramScene::Mode::Text); });
    m_selectAct = select;

    // Drawing tools: shapes with fill and outline, lines, polylines, freehand.
    QAction *shapeA = modes->addAction(drawShapeIcon(QStringLiteral("rect")), tr("Shape"));
    shapeA->setCheckable(true);
    shapeA->setShortcut(QKeySequence(tr("S")));
    shapeA->setToolTip(tr("Drag on the page to draw the chosen shape (S). Ctrl: square or circle, "
                          "Shift: from the centre, Alt: off the grid"));
    auto *shapeMenu = new QMenu(tr("Shapes"), this);
    auto chooseShape = [this, shapeA](const QString &id) {
        m_scene->setDrawShape(id);
        shapeA->setIcon(drawShapeIcon(id));
        shapeA->setChecked(true);
        m_scene->setMode(DiagramScene::Mode::Shape);
    };
    for (const DrawShapeInfo &d : drawShapes()) {
        QAction *a = shapeMenu->addAction(drawShapeIcon(d.id), drawShapeName(d.id));
        connect(a, &QAction::triggered, this, [chooseShape, id = d.id] { chooseShape(id); });
    }
    connect(shapeA, &QAction::triggered, this, [this, shapeA] {
        shapeA->setIcon(drawShapeIcon(m_scene->drawShape()));
        m_scene->setMode(DiagramScene::Mode::Shape);
    });
    // Quick keys as in vector editors: R rectangle, E ellipse.
    auto *rectKey = new QAction(this);
    rectKey->setShortcut(QKeySequence(tr("R")));
    connect(rectKey, &QAction::triggered, this, [chooseShape] { chooseShape(QStringLiteral("rect")); });
    auto *ellipseKey = new QAction(this);
    ellipseKey->setShortcut(QKeySequence(tr("E")));
    connect(ellipseKey, &QAction::triggered, this, [chooseShape] { chooseShape(QStringLiteral("ellipse")); });
    addActions({rectKey, ellipseKey});
    QAction *lineA = modes->addAction(drawToolIcon(DrawToolIcon::Line), tr("Line"));
    lineA->setCheckable(true);
    lineA->setShortcut(QKeySequence(tr("L")));
    lineA->setToolTip(tr("Drag to draw a straight line (L). Ctrl: steps of 15°"));
    connect(lineA, &QAction::triggered, this, [this] { m_scene->setMode(DiagramScene::Mode::Line); });
    QAction *polyA = modes->addAction(drawToolIcon(DrawToolIcon::Polyline), tr("Polyline"));
    polyA->setCheckable(true);
    polyA->setShortcut(QKeySequence(tr("B")));
    polyA->setToolTip(tr("Click to place each corner (B). Double-click or Enter to finish, "
                         "click the first corner to close a polygon, Backspace removes the last corner"));
    connect(polyA, &QAction::triggered, this, [this] { m_scene->setMode(DiagramScene::Mode::Polyline); });
    QAction *penA = modes->addAction(drawToolIcon(DrawToolIcon::Freehand), tr("Pencil"));
    penA->setCheckable(true);
    penA->setShortcut(QKeySequence(tr("P")));
    penA->setToolTip(tr("Draw freehand (P). End where you started to close the shape"));
    connect(penA, &QAction::triggered, this, [this] { m_scene->setMode(DiagramScene::Mode::Freehand); });

    QAction *zin = view->addAction(tr("Zoom &In"));
    zin->setShortcut(QKeySequence::ZoomIn);
    connect(zin, &QAction::triggered, this, [this] { m_view->zoomBy(1.25); });
    QAction *zout = view->addAction(tr("Zoom &Out"));
    zout->setShortcut(QKeySequence::ZoomOut);
    connect(zout, &QAction::triggered, this, [this] { m_view->zoomBy(0.8); });
    QAction *zfit = view->addAction(tr("Zoom to &Fit"));
    zfit->setShortcut(QKeySequence(tr("Ctrl+0")));
    connect(zfit, &QAction::triggered, m_view, &DiagramView::zoomToFit);
    m_zoomFitAct = zfit;
    QAction *z100 = view->addAction(tr("Actual &Size"));
    z100->setShortcut(QKeySequence(tr("Ctrl+1")));
    connect(z100, &QAction::triggered, m_view, &DiagramView::resetZoom);
    m_zoom100Act = z100;

    tb->addAction(undo);
    tb->addAction(redo);
    tb->addSeparator();
    tb->addAction(select);
    tb->addAction(connectA);
    tb->addAction(textA);
    tb->addSeparator();
    auto *shapeButton = new QToolButton(tb);
    shapeButton->setDefaultAction(shapeA);
    shapeButton->setMenu(shapeMenu);
    shapeButton->setPopupMode(QToolButton::MenuButtonPopup);
    shapeButton->setToolButtonStyle(Qt::ToolButtonIconOnly);
    tb->addWidget(shapeButton);
    for (QAction *a : {lineA, polyA, penA}) {
        tb->addAction(a);
        if (auto *b = qobject_cast<QToolButton *>(tb->widgetForAction(a)))
            b->setToolButtonStyle(Qt::ToolButtonIconOnly);
    }
    tb->addSeparator();
    tb->addAction(zout);
    tb->addAction(zin);
    tb->addAction(zfit);

    QAction *insText = insert->addAction(tr("&Text Box"));
    connect(insText, &QAction::triggered, this, [this] {
        const QPointF c = m_view->mapToScene(m_view->viewport()->rect().center());
        AnnotationItem *a = m_scene->addAnnotation(QStringLiteral("text"), c);
        editAnnotation(a);
    });
    QAction *insCont = insert->addAction(tr("&Container"));
    insCont->setShortcut(QKeySequence(tr("Ctrl+Shift+R")));
    insCont->setToolTip(tr("A titled frame for a VLAN, rack, site or zone. With shapes selected it wraps them."));
    connect(insCont, &QAction::triggered, this, [this] { m_scene->addContainerAroundSelection(); });
    QMenu *insShapes = insert->addMenu(tr("&Shape"));
    for (const DrawShapeInfo &d : drawShapes()) {
        QAction *a = insShapes->addAction(drawShapeIcon(d.id), drawShapeName(d.id));
        connect(a, &QAction::triggered, this, [this, id = d.id] {
            const QPointF c = m_view->mapToScene(m_view->viewport()->rect().center());
            m_scene->addShape(id, QRectF(c - QPointF(60, 40), QSizeF(120, 80)));
        });
    }
    QAction *insLine = insert->addAction(drawToolIcon(DrawToolIcon::Line), tr("&Line"));
    connect(insLine, &QAction::triggered, this, [this] {
        const QPointF c = m_view->mapToScene(m_view->viewport()->rect().center());
        m_scene->addPath({c - QPointF(60, 0), c + QPointF(60, 0)}, false, false);
    });
    QAction *insCallout = insert->addAction(tr("Call&out with Text"));
    connect(insCallout, &QAction::triggered, this, [this] {
        const QPointF c = m_view->mapToScene(m_view->viewport()->rect().center());
        AnnotationItem *a = m_scene->addAnnotation(QStringLiteral("callout"), c);
        editAnnotation(a);
    });

    QAction *copyFmt = formatMenu->addAction(tr("&Copy Format"));
    copyFmt->setShortcut(QKeySequence(tr("Ctrl+Shift+C")));
    connect(copyFmt, &QAction::triggered, this, [this] { m_scene->copyFormat(); });
    m_copyFmtAct = copyFmt;
    QAction *pasteFmt = formatMenu->addAction(tr("&Paste Format"));
    pasteFmt->setShortcut(QKeySequence(tr("Ctrl+Shift+P")));
    connect(pasteFmt, &QAction::triggered, this, [this] { m_scene->pasteFormat(); });
    m_pasteFmtAct = pasteFmt;
    formatMenu->addSeparator();
    QMenu *themes = formatMenu->addMenu(tr("&Theme"));
    for (const DiagramScene::Theme &t : DiagramScene::themes())
        connect(themes->addAction(t.name), &QAction::triggered, this, [this, t] { m_scene->applyTheme(t); });

    view->addSeparator();
    QAction *snap = view->addAction(tr("&Snap to Grid"));
    m_snapAct = snap;
    snap->setCheckable(true);
    snap->setChecked(m_scene->snapToGrid());
    snap->setShortcut(QKeySequence(tr("Ctrl+Shift+;")));
    connect(snap, &QAction::toggled, this, [this](bool on) { for (const Page &pg : m_pages) pg.scene->setSnapToGrid(on); });
}

void MainWindow::buildArrangeMenu()
{
    // Inserted before View so the order reads File, Edit, Arrange, View.
    QMenu *arrange = new QMenu(tr("&Arrange"), this);
    menuBar()->insertMenu(menuBar()->actions().value(2), arrange);
    QToolBar *tb = addToolBar(tr("Arrange"));
    tb->setObjectName("arrangeToolbar");
    tb->setIconSize(QSize(20, 20));

    auto add = [&](QMenu *menu, ArrangeIcon icon, const QString &text, const QKeySequence &key,
                   QList<QAction *> *bucket, auto fn) {
        QAction *a = menu->addAction(arrangeIcon(icon), text);
        if (!key.isEmpty())
            a->setShortcut(key);
        a->setToolTip(key.isEmpty() ? text : QStringLiteral("%1 (%2)").arg(QString(text).remove('&'),
                                                                        key.toString(QKeySequence::NativeText)));
        connect(a, &QAction::triggered, this, fn);
        if (bucket)
            bucket->append(a);
        tb->addAction(a);
        return a;
    };

    QMenu *align = arrange->addMenu(tr("&Align"));
    m_alignMenu = align;
    add(align, ArrangeIcon::AlignLeft, tr("Align &Left"), QKeySequence(tr("Ctrl+Alt+Left")), &m_needs2,
        [this] { m_scene->alignSelection(Align::Left); });
    add(align, ArrangeIcon::AlignHCenter, tr("Align &Center"), QKeySequence(), &m_needs2,
        [this] { m_scene->alignSelection(Align::HCenter); });
    add(align, ArrangeIcon::AlignRight, tr("Align &Right"), QKeySequence(tr("Ctrl+Alt+Right")), &m_needs2,
        [this] { m_scene->alignSelection(Align::Right); });
    align->addSeparator();
    tb->addSeparator();
    add(align, ArrangeIcon::AlignTop, tr("Align &Top"), QKeySequence(tr("Ctrl+Alt+Up")), &m_needs2,
        [this] { m_scene->alignSelection(Align::Top); });
    add(align, ArrangeIcon::AlignVCenter, tr("Align &Middle"), QKeySequence(), &m_needs2,
        [this] { m_scene->alignSelection(Align::VCenter); });
    add(align, ArrangeIcon::AlignBottom, tr("Align &Bottom"), QKeySequence(tr("Ctrl+Alt+Down")), &m_needs2,
        [this] { m_scene->alignSelection(Align::Bottom); });

    tb->addSeparator();
    QMenu *dist = arrange->addMenu(tr("&Distribute"));
    add(dist, ArrangeIcon::DistributeH, tr("Distribute &Horizontally"), QKeySequence(),
        &m_needs3, [this] { m_scene->distributeSelection(Distribute::Horizontal); });
    add(dist, ArrangeIcon::DistributeV, tr("Distribute &Vertically"), QKeySequence(),
        &m_needs3, [this] { m_scene->distributeSelection(Distribute::Vertical); });

    tb->addSeparator();
    QMenu *order = arrange->addMenu(tr("&Order"));
    m_orderMenu = order;
    add(order, ArrangeIcon::ToFront, tr("Bring to &Front"), QKeySequence(tr("Ctrl+Shift+F")), &m_needs1,
        [this] { m_scene->restackSelection(Restack::ToFront); });
    QAction *fwd = order->addAction(tr("Bring &Forward"));
    connect(fwd, &QAction::triggered, this, [this] { m_scene->restackSelection(Restack::Forward); });
    QAction *bwd = order->addAction(tr("Send &Backward"));
    connect(bwd, &QAction::triggered, this, [this] { m_scene->restackSelection(Restack::Backward); });
    m_needs1 << fwd << bwd;
    add(order, ArrangeIcon::ToBack, tr("Send to Bac&k"), QKeySequence(tr("Ctrl+Shift+B")), &m_needs1,
        [this] { m_scene->restackSelection(Restack::ToBack); });

    arrange->addSeparator();
    tb->addSeparator();
    m_groupAct = add(arrange, ArrangeIcon::Group, tr("&Group"), QKeySequence(tr("Ctrl+G")), nullptr,
                     [this] { m_scene->groupSelection(); });
    m_ungroupAct = add(arrange, ArrangeIcon::Ungroup, tr("&Ungroup"), QKeySequence(tr("Ctrl+Shift+G")),
                       nullptr, [this] { m_scene->ungroupSelection(); });

    arrange->addSeparator();
    QMenu *rot = arrange->addMenu(tr("&Rotate or Flip"));
    m_rotateMenu = rot;
    auto plain = [this](QMenu *menu, const QString &text, const QKeySequence &key, QList<QAction *> *bucket, auto fn) {
        QAction *a = menu->addAction(text);
        if (!key.isEmpty()) a->setShortcut(key);
        connect(a, &QAction::triggered, this, fn);
        if (bucket) bucket->append(a);
        return a;
    };
    plain(rot, tr("Rotate &Right 90°"), QKeySequence(tr("Ctrl+R")), &m_needs1, [this] { m_scene->rotateSelection(90); });
    plain(rot, tr("Rotate &Left 90°"), QKeySequence(tr("Ctrl+L")), &m_needs1, [this] { m_scene->rotateSelection(-90); });
    plain(rot, tr("Flip &Horizontal"), QKeySequence(tr("Ctrl+H")), &m_needs1,
          [this] { m_scene->flipSelection(Qt::Horizontal); });
    plain(rot, tr("Flip &Vertical"), QKeySequence(tr("Ctrl+J")), &m_needs1,
          [this] { m_scene->flipSelection(Qt::Vertical); });

    QMenu *same = arrange->addMenu(tr("&Same Size"));
    plain(same, tr("Same &Width"), {}, &m_needs2Nodes, [this] { m_scene->matchSizeSelection(DiagramScene::MatchSize::Width); });
    plain(same, tr("Same &Height"), {}, &m_needs2Nodes, [this] { m_scene->matchSizeSelection(DiagramScene::MatchSize::Height); });
    plain(same, tr("Same &Size"), {}, &m_needs2Nodes, [this] { m_scene->matchSizeSelection(DiagramScene::MatchSize::Both); });
    plain(dist, tr("&Spacing…"), {}, &m_needs2, [this] {
        bool ok = false;
        const QPointer<DiagramScene> scene = m_scene;
        const QStringList dirs{tr("Horizontal"), tr("Vertical")};
        const QString dir = QInputDialog::getItem(this, tr("Space evenly"), tr("Direction:"), dirs, 0, false, &ok);
        if (!ok) return;
        const double gap = QInputDialog::getDouble(this, tr("Space evenly"), tr("Gap between shapes:"), 40, 0, 2000, 0, &ok);
        if (ok && scene)
            scene->spaceSelection(dir == dirs[0] ? Distribute::Horizontal : Distribute::Vertical, gap);
    });

    arrange->addSeparator();
    m_lockAct = plain(arrange, tr("Loc&k Position and Size"), QKeySequence(tr("Ctrl+Shift+K")), &m_needs1, [this] {
        m_scene->setSelectionLocked(!m_scene->selectionHasLocked());
    });

    arrange->addSeparator();
    tb->addSeparator();
    m_notesAct = add(arrange, ArrangeIcon::Notes, tr("Edit &Notes…"), QKeySequence(tr("Ctrl+Shift+N")), nullptr,
        [this] { showNotes(); });

    QMenu *view = menuBar()->actions().value(3)->menu();
    view->addSeparator();
    QAction *rulers = view->addAction(tr("&Rulers"));
    rulers->setCheckable(true);
    rulers->setChecked(true);
    connect(rulers, &QAction::toggled, m_view, &DiagramView::setRulersVisible);
    QAction *guides = view->addAction(tr("&Guides"));
    m_guidesAct = guides;
    guides->setCheckable(true);
    guides->setChecked(true);
    guides->setToolTip(tr("Show ruler guides (drag from a ruler to add one)"));
    connect(guides, &QAction::toggled, this, [this](bool on) { for (const Page &pg : m_pages) pg.scene->setGuidesVisible(on); });
    QAction *smart = view->addAction(tr("&Dynamic Guides"));
    m_smartAct = smart;
    smart->setCheckable(true);
    smart->setChecked(true);
    smart->setToolTip(tr("While dragging, snap to edges and centres of nearby shapes"));
    connect(smart, &QAction::toggled, this, [this](bool on) { for (const Page &pg : m_pages) pg.scene->setSmartGuides(on); });
    view->addSeparator();
    auto setting = [this, view](const QString &text, bool DocSettings::*field) {
        QAction *a = view->addAction(text);
        a->setCheckable(true);
        connect(a, &QAction::triggered, this, [this, field](bool on) {
            DocSettings before = m_scene->settings(), after = before;
            after.*field = on;
            m_undo->push(new FunctionCommand(tr("Change view option"),
                                             [this, after] { m_scene->setSettings(after); },
                                             [this, before] { m_scene->setSettings(before); }));
        });
        // Follows the current page (switch, open, undo): see switchToPage.
        m_settingActions.append({a, field});
        a->setChecked(m_scene->settings().*field);
        return a;
    };
    setting(tr("Line &Jumps"), &DocSettings::lineJumps);
    setting(tr("&Interface Names on Links"), &DocSettings::interfaceLabels);
    setting(tr("&Relations Between Devices"), &DocSettings::relations);
    view->addSeparator();
    view->addAction(m_notesDock->toggleViewAction());
    view->addAction(m_filesDock->toggleViewAction());
    view->addAction(m_formatDock->toggleViewAction());
    view->addAction(m_layersDock->toggleViewAction());
    view->addAction(tb->toggleViewAction());
}

void MainWindow::updateArrangeActions()
{
    const int units = m_scene->selectedUnitCount();
    for (QAction *a : m_needs1) a->setEnabled(units >= 1);
    for (QAction *a : m_needs2) a->setEnabled(units >= 2);
    for (QAction *a : m_needs3) a->setEnabled(units >= 3);
    for (QAction *a : m_needs2Nodes) a->setEnabled(m_scene->selectedNodes().size() >= 2);
    m_lockAct->setText(m_scene->selectionHasLocked() ? tr("Unloc&k Position and Size") : tr("Loc&k Position and Size"));
    m_groupAct->setEnabled(units >= 2);
    m_ungroupAct->setEnabled(m_scene->canUngroup());
}

void MainWindow::editAnnotation(AnnotationItem *a)
{
    if (a->isPath())
        return;   // lines carry no text
    // One text box at a time: back to the pointer after placing it.
    if (m_scene->mode() == DiagramScene::Mode::Text) {
        m_scene->setMode(DiagramScene::Mode::Select);
        m_selectAct->setChecked(true);
    }
    const QString title = a->isContainer() ? tr("Container title") : tr("Text");
    // The dialog runs its own event loop: the AI server or an undo may delete
    // the text box meanwhile. Find it again by id afterwards.
    const QPointer<DiagramScene> scene = m_scene;
    const QString id = a->data().id;
    bool ok = false;
    const QString text = a->isContainer()
        ? QInputDialog::getText(this, title, tr("Title:"), QLineEdit::Normal, a->data().text, &ok)
        : QInputDialog::getMultiLineText(this, title, tr("Text:"), a->data().text, &ok);
    if (!ok || !scene)
        return;
    QGraphicsItem *item = scene->itemById(id);
    if (item && item->type() == AnnotationItem::Type)
        scene->setAnnotationText(static_cast<AnnotationItem *>(item), text);
}

void MainWindow::copySelection()
{
    const QByteArray frag = m_scene->selectionFragment();
    if (frag.isEmpty())
        return;
    auto *mime = new QMimeData;
    mime->setData(DiagramScene::kFragmentMime, frag);
    QApplication::clipboard()->setMimeData(mime);
    m_pasteCount = 0;
}

void MainWindow::pasteClipboard(bool inPlace)
{
    const QMimeData *mime = QApplication::clipboard()->mimeData();
    if (!mime || !mime->hasFormat(DiagramScene::kFragmentMime))
        return;
    const qreal step = inPlace ? 0 : 20.0 * ++m_pasteCount;  // repeated pastes cascade
    m_scene->pasteFragment(mime->data(DiagramScene::kFragmentMime), QPointF(step, step));
}

void MainWindow::showNotes()
{
    m_notesDock->show();
    m_notesDock->raise();
    m_notes->focusEditor();
}

// --- Pages ---------------------------------------------------------------------------

MainWindow::Page MainWindow::createPage(const Document &doc)
{
    Page pg;
    pg.undo = new QUndoStack(this);
    m_undoGroup->addStack(pg.undo);
    pg.scene = new DiagramScene(pg.undo, this);
    pg.scene->loadDocument(doc);
    pg.undo->clear();
    pg.scene->pageNameResolver = [this](const QString &id) { return pageName(id); };
    if (m_snapAct) pg.scene->setSnapToGrid(m_snapAct->isChecked());
    if (m_guidesAct) pg.scene->setGuidesVisible(m_guidesAct->isChecked());
    if (m_smartAct) pg.scene->setSmartGuides(m_smartAct->isChecked());
    // A background page shows through the pages that use it: repaint them on change.
    DiagramScene *s = pg.scene;
    connect(s, &DiagramScene::documentChanged, this, [this, s] {
        if (!s->pageInfo().isBackground)
            return;
        for (const Page &other : std::as_const(m_pages))
            if (other.scene->backgroundScene() == s)
                other.scene->update();
    });
    return pg;
}

void MainWindow::setDrawing(const Drawing &d)
{
    for (const QJsonObject &st : d.stencils)
        StencilLibrary::instance().registerEmbedded(st);
    const QList<Page> old = m_pages;
    m_pages.clear();
    for (const Document &doc : d.pages)
        m_pages << createPage(doc);
    if (m_pages.isEmpty()) {
        Document first;
        first.pageId = Document::newId();
        first.pageName = tr("Page 1");
        m_pages << createPage(first);
    }
    m_title = d.title;
    m_pagesDirty = false;
    updateBackgrounds();
    m_current = -1;
    int start = 0;
    while (start < m_pages.size() - 1 && m_pages[start].scene->pageInfo().isBackground)
        ++start;
    refreshTabs();
    switchToPage(start);
    for (const Page &pg : old) {
        m_undoGroup->removeStack(pg.undo);
        delete pg.scene;
        delete pg.undo;
    }
}

Drawing MainWindow::drawing(bool embedStencils) const
{
    Drawing d;
    d.title = m_title;
    QSet<QString> used;
    for (const Page &pg : m_pages) {
        d.pages << pg.scene->toDocument();
        for (const Node &n : d.pages.last().nodes)
            used.insert(n.stencilId);
    }
    // Shapes that did not come with NetDraft travel inside the file.
    if (!embedStencils)
        return d;
    QStringList ids(used.begin(), used.end());
    ids.sort();
    for (const QString &id : ids)
        if (StencilLibrary::instance().find(id) && !StencilLibrary::instance().isBuiltin(id))
            d.stencils << StencilLibrary::instance().embedJson(id);
    return d;
}

void MainWindow::switchToPage(int index)
{
    if (index < 0 || index >= m_pages.size())
        return;
    for (const QMetaObject::Connection &c : std::as_const(m_sceneConns))
        disconnect(c);
    m_sceneConns.clear();
    if (m_scene) {
        m_scene->finishInteraction();
        if (m_scene->mode() != DiagramScene::Mode::Select)
            m_scene->setMode(DiagramScene::Mode::Select);
    }
    if (m_selectAct)
        m_selectAct->setChecked(true);

    m_current = index;
    DiagramScene *previous = m_scene;
    m_scene = m_pages[index].scene;
    if (previous && previous != m_scene && m_pages.size() > 1)
        m_scene->copyDrawingDefaults(previous);
    m_undo = m_pages[index].undo;
    m_view->setScene(m_scene);
    m_undoGroup->setActiveStack(m_undo);
    m_props->setScene(m_scene);
    m_format->setScene(m_scene);
    m_layers->setScene(m_scene);
    m_notes->setScene(m_scene);
    m_files->setScene(m_scene);

    auto syncSettings = [this] {
        for (const auto &[a, field] : std::as_const(m_settingActions))
            a->setChecked(m_scene->settings().*field);
    };
    m_sceneConns << connect(m_scene, &QGraphicsScene::selectionChanged, this, &MainWindow::updateArrangeActions)
                 << connect(m_scene, &DiagramScene::documentChanged, this, &MainWindow::updateArrangeActions)
                 << connect(m_scene, &DiagramScene::documentChanged, this, syncSettings)
                 << connect(m_scene, &DiagramScene::notesRequested, this, &MainWindow::showNotes)
                 << connect(m_scene, &DiagramScene::editAnnotationRequested, this, &MainWindow::editAnnotation)
                 << connect(m_scene, &DiagramScene::pageLinkActivated, this, [this](const QString &id) {
                        goToPage(id, m_scene->pageInfo().pageId);
                    })
                 << connect(m_scene, &DiagramScene::mapChanged, this, &MainWindow::updateMapAttribution)
                 << connect(m_scene, &DiagramScene::modeChanged, this, [this] {
                        if (m_scene->mode() == DiagramScene::Mode::Select && m_selectAct)
                            m_selectAct->setChecked(true);
                    });
    syncSettings();
    updateMapAttribution();
    updateArrangeActions();
    {
        const QSignalBlocker block(m_tabs);
        m_tabs->setCurrentIndex(index);
    }
}

void MainWindow::goToPage(const QString &id, const QString &fromId)
{
    const int i = pageIndex(id);
    if (i < 0) {
        statusBar()->showMessage(tr("That page no longer exists."), 3000);
        return;
    }
    switchToPage(i);
    // Land on the reference that leads back, if there is one.
    for (QGraphicsItem *it : m_scene->items()) {
        if (it->type() != AnnotationItem::Type)
            continue;
        auto *a = static_cast<AnnotationItem *>(it);
        if (a->data().kind == QLatin1String("pageref") && a->data().target == fromId) {
            m_scene->clearSelection();
            a->setSelected(true);
            m_view->centerOn(a);
            return;
        }
    }
}

int MainWindow::pageIndex(const QString &id) const
{
    for (int i = 0; i < m_pages.size(); ++i)
        if (m_pages[i].scene->pageInfo().pageId == id)
            return i;
    return -1;
}

// While a dialog is open an AI assistant can still change the drawing and the
// page on screen: dialogs remember the page they were opened for, not its index.
int MainWindow::pageOf(const DiagramScene *scene) const
{
    for (int i = 0; scene && i < m_pages.size(); ++i)
        if (m_pages[i].scene == scene)
            return i;
    return -1;
}

QString MainWindow::pageName(const QString &id) const
{
    const int i = pageIndex(id);
    return i < 0 ? tr("(missing page)") : m_pages[i].scene->pageInfo().pageName;
}

void MainWindow::refreshTabs()
{
    const QSignalBlocker block(m_tabs);
    while (m_tabs->count() > m_pages.size())
        m_tabs->removeTab(m_tabs->count() - 1);
    while (m_tabs->count() < m_pages.size())
        m_tabs->addTab(QString());
    for (int i = 0; i < m_pages.size(); ++i) {
        const Document &info = m_pages[i].scene->pageInfo();
        m_tabs->setTabText(i, info.isBackground ? tr("%1 (background)").arg(info.pageName) : info.pageName);
        m_tabs->setTabTextColor(i, info.isBackground ? QColor(0x64, 0x74, 0x8b) : QColor());
        QString tip = info.isBackground ? tr("Background page: shows behind the pages that use it")
                                        : tr("Double-click to rename, right-click for more");
        if (!info.backgroundPage.isEmpty())
            tip += QLatin1Char('\n') + tr("Background: %1").arg(pageName(info.backgroundPage));
        m_tabs->setTabToolTip(i, tip);
    }
    if (m_current >= 0)
        m_tabs->setCurrentIndex(m_current);
    // References show page names: repaint them.
    for (const Page &pg : std::as_const(m_pages))
        pg.scene->update();
}

void MainWindow::updateBackgrounds()
{
    for (const Page &pg : std::as_const(m_pages)) {
        const QString bg = pg.scene->pageInfo().backgroundPage;
        const int i = bg.isEmpty() ? -1 : pageIndex(bg);
        pg.scene->setBackgroundScene(i >= 0 && m_pages[i].scene != pg.scene ? m_pages[i].scene : nullptr);
    }
}

void MainWindow::setPageInfo(int index, const Document &info, const QString &text)
{
    // Undoable on that page's history; the tabs and backgrounds follow.
    DiagramScene *s = m_pages[index].scene;
    const Document before = s->pageInfo();
    auto apply = [this, s](const Document &d) {
        s->setPageInfo(d);
        updateBackgrounds();
        refreshTabs();
    };
    m_pages[index].undo->push(new FunctionCommand(text, [apply, info] { apply(info); },
                                                  [apply, before] { apply(before); }));
}

void MainWindow::addPage(bool background)
{
    Document doc;
    doc.pageId = Document::newId();
    int n = 1;
    QStringList names;
    for (const Page &pg : std::as_const(m_pages))
        names << pg.scene->pageInfo().pageName;
    const QString pattern = background ? tr("Background %1") : tr("Page %1");
    while (names.contains(pattern.arg(n)))
        ++n;
    doc.pageName = pattern.arg(n);
    doc.isBackground = background;
    if (m_current >= 0) {
        const Document &cur = m_scene->pageInfo();
        doc.setup = cur.setup;   // a new page looks like the one you are on
        if (!background && !cur.isBackground)
            doc.backgroundPage = cur.backgroundPage;
    }
    appendPage(doc);
}

void MainWindow::appendPage(Document doc)
{
    if (doc.pageId.isEmpty())
        doc.pageId = Document::newId();
    m_pages << createPage(doc);
    m_pagesDirty = true;
    updateBackgrounds();
    refreshTabs();
    switchToPage(m_pages.size() - 1);
    updateTitle();
}

void MainWindow::renamePage(int index)
{
    if (index < 0 || index >= m_pages.size())
        return;
    const QPointer<DiagramScene> scene = m_pages[index].scene;
    const QString oldName = scene->pageInfo().pageName;
    bool ok = false;
    const QString name = QInputDialog::getText(this, tr("Rename page"), tr("Page name:"), QLineEdit::Normal,
                                               oldName, &ok).trimmed();
    index = pageOf(scene);
    if (!ok || name.isEmpty() || name == oldName || index < 0)
        return;
    Document info = scene->pageInfo();
    info.pageName = name;
    setPageInfo(index, info, tr("Rename page"));
}

void MainWindow::deletePage(int index)
{
    if (index < 0 || index >= m_pages.size())
        return;
    const QPointer<DiagramScene> scene = m_pages[index].scene;
    int foreground = 0;
    for (const Page &pg : std::as_const(m_pages))
        foreground += pg.scene->pageInfo().isBackground ? 0 : 1;
    const Document info = scene->pageInfo();
    if (!info.isBackground && foreground <= 1) {
        QMessageBox::information(this, tr("Delete page"), tr("A drawing needs at least one page."));
        return;
    }
    {
        QMessageBox ask(QMessageBox::Question, tr("Delete page"),
                        tr("Delete the page \"%1\" and everything on it? This cannot be undone.").arg(info.pageName),
                        QMessageBox::Yes | QMessageBox::No, this);
        ask.setDefaultButton(QMessageBox::No);
        ask.setTextFormat(Qt::PlainText);
        if (ask.exec() != QMessageBox::Yes)
            return;
    }
    index = pageOf(scene);
    if (index < 0)
        return;
    // Pages that used it as background lose it.
    for (const Page &pg : std::as_const(m_pages))
        if (pg.scene->pageInfo().backgroundPage == info.pageId) {
            Document d = pg.scene->pageInfo();
            d.backgroundPage.clear();
            pg.scene->setPageInfo(d);
        }
    const Page gone = m_pages.takeAt(index);
    int next = qMin(index, int(m_pages.size()) - 1);
    m_current = -1;
    m_scene = nullptr;
    updateBackgrounds();
    refreshTabs();
    switchToPage(next);
    m_undoGroup->removeStack(gone.undo);
    delete gone.scene;
    delete gone.undo;
    m_pagesDirty = true;
    refreshTabs();
    updateTitle();
}

void MainWindow::movePage(int delta)
{
    const int to = m_current + delta;
    if (to < 0 || to >= m_pages.size())
        return;
    m_pages.move(m_current, to);
    m_current = to;
    m_pagesDirty = true;
    refreshTabs();
    updateTitle();
}

void MainWindow::pageSetup()
{
    const QPointer<DiagramScene> scene = m_scene;
    const Document info = scene->pageInfo();
    QDialog dlg(this);
    dlg.setWindowTitle(tr("Page Setup — %1").arg(info.pageName));
    auto *form = new QFormLayout(&dlg);
    auto *paper = new QComboBox(&dlg);
    paper->addItem(tr("Fit to drawing"), QStringLiteral("fit"));
    for (const char *p : {"A4", "A3", "Letter", "Tabloid"})
        paper->addItem(QString::fromLatin1(p), QString::fromLatin1(p));
    paper->setCurrentIndex(qMax(0, paper->findData(info.setup.paper)));
    auto *orient = new QComboBox(&dlg);
    orient->addItem(tr("Landscape"), true);
    orient->addItem(tr("Portrait"), false);
    orient->setCurrentIndex(info.setup.landscape ? 0 : 1);
    auto *bg = new QComboBox(&dlg);
    bg->addItem(tr("(none)"), QString());
    for (const Page &pg : std::as_const(m_pages)) {
        const Document &o = pg.scene->pageInfo();
        if (o.isBackground && o.pageId != info.pageId)
            bg->addItem(o.pageName, o.pageId);
    }
    bg->setCurrentIndex(qMax(0, bg->findData(info.backgroundPage)));
    form->addRow(tr("Paper:"), paper);
    form->addRow(tr("Orientation:"), orient);
    form->addRow(tr("Background page:"), bg);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    if (dlg.exec() != QDialog::Accepted)
        return;
    const int index = pageOf(scene);
    if (index < 0)
        return;
    Document after = scene->pageInfo();
    after.setup.paper = paper->currentData().toString();
    after.setup.landscape = orient->currentData().toBool();
    after.backgroundPage = bg->currentData().toString();
    if (after.setup.paper == info.setup.paper && after.setup.landscape == info.setup.landscape
        && after.backgroundPage == info.backgroundPage)
        return;
    setPageInfo(index, after, tr("Page setup"));
}

void MainWindow::chooseBackground()
{
    const QPointer<DiagramScene> scene = m_scene;
    Document info = m_scene->pageInfo();
    QStringList names{tr("(none)")};
    QStringList ids{QString()};
    for (const Page &pg : std::as_const(m_pages)) {
        const Document &o = pg.scene->pageInfo();
        if (o.isBackground && o.pageId != info.pageId) {
            names << o.pageName;
            ids << o.pageId;
        }
    }
    if (ids.size() == 1) {
        QMessageBox::information(this, tr("Background"),
                                 tr("There is no background page yet. Use Page ▸ New Background Page first."));
        return;
    }
    bool ok = false;
    const QString pick = QInputDialog::getItem(this, tr("Background"), tr("Show behind this page:"), names,
                                               qMax(0, int(ids.indexOf(info.backgroundPage))), false, &ok);
    const int index = pageOf(scene);
    if (!ok || index < 0)
        return;
    const QString id = ids.value(names.indexOf(pick));
    info = scene->pageInfo();
    if (id == info.backgroundPage)
        return;
    info.backgroundPage = id;
    setPageInfo(index, info, tr("Set background"));
}

void MainWindow::insertPageReference()
{
    const QPointer<DiagramScene> scene = m_scene;
    const QPointF c = m_view->mapToScene(m_view->viewport()->rect().center());
    QStringList names;
    QList<QPointer<DiagramScene>> scenes;
    for (int i = 0; i < m_pages.size(); ++i)
        if (i != m_current && !m_pages[i].scene->pageInfo().isBackground) {
            names << m_pages[i].scene->pageInfo().pageName;
            scenes << m_pages[i].scene;
        }
    if (names.isEmpty()) {
        QMessageBox::information(this, tr("Off-page reference"),
                                 tr("Add another page first: a reference points to a different page."));
        return;
    }
    bool ok = false;
    const QString pick = QInputDialog::getItem(this, tr("Off-page reference"), tr("Go to page:"), names, 0,
                                               false, &ok);
    const QPointer<DiagramScene> other = scenes.value(names.indexOf(pick));
    if (!ok || !scene || !other)
        return;
    const QString here = scene->pageInfo().pageId;
    const QString there = other->pageInfo().pageId;
    scene->addPageReference(there, c);
    // The page it leads to gets a reference back, like a pair of connectors.
    bool hasReturn = false;
    for (QGraphicsItem *it : other->items())
        if (it->type() == AnnotationItem::Type
            && static_cast<AnnotationItem *>(it)->data().kind == QLatin1String("pageref")
            && static_cast<AnnotationItem *>(it)->data().target == here)
            hasReturn = true;
    if (!hasReturn) {
        const QRectF r = other->contentRect();
        const QPointF at = r.isNull() ? QPointF(40, 40) : QPointF(r.left(), r.top() - 60);
        other->addPageReference(here, at);
        other->clearSelection();
    }
    statusBar()->showMessage(tr("Double-click a page reference to jump to its page."), 4000);
}

void MainWindow::buildPageMenu()
{
    QMenu *page = new QMenu(tr("&Page"), this);
    menuBar()->insertMenu(menuBar()->actions().value(5), page);   // after Insert
    auto add = [this, page](const QString &text, const QKeySequence &key, auto fn) {
        QAction *a = page->addAction(text);
        if (!key.isEmpty())
            a->setShortcut(key);
        connect(a, &QAction::triggered, this, fn);
        return a;
    };
    add(tr("&New Page"), QKeySequence(tr("Ctrl+Shift+Ins")), [this] { addPage(false); });
    add(tr("New &Background Page"), {}, [this] { addPage(true); });
    add(tr("&Rename Page…"), {}, [this] { renamePage(m_current); });
    add(tr("&Delete Page…"), {}, [this] { deletePage(m_current); });
    page->addSeparator();
    add(tr("Move Page &Left"), {}, [this] { movePage(-1); });
    add(tr("Move Page R&ight"), {}, [this] { movePage(+1); });
    page->addSeparator();
    add(tr("Previous Page"), QKeySequence(tr("Ctrl+PgUp")), [this] { switchToPage(m_current - 1); });
    add(tr("Next Page"), QKeySequence(tr("Ctrl+PgDown")), [this] { switchToPage(m_current + 1); });
    page->addSeparator();
    add(tr("&Background…"), {}, [this] { chooseBackground(); });
    add(tr("Page &Setup…"), {}, [this] { pageSetup(); });
    buildMapMenu(page);

    // Insert ▸ Off-page Reference
    QMenu *insert = menuBar()->actions().value(4)->menu();
    insert->addSeparator();
    QAction *ref = insert->addAction(tr("&Off-page Reference…"));
    ref->setToolTip(tr("A tag that jumps to another page, with a matching tag back"));
    connect(ref, &QAction::triggered, this, [this] { insertPageReference(); });

    connect(m_tabs, &QTabBar::customContextMenuRequested, this, [this, page](const QPoint &pos) {
        const int i = m_tabs->tabAt(pos);
        if (i >= 0 && i != m_current)
            switchToPage(i);
        page->exec(m_tabs->mapToGlobal(pos));
    });
}

bool MainWindow::anyModified() const
{
    if (m_pagesDirty)
        return true;
    for (const Page &pg : m_pages)
        if (!pg.undo->isClean())
            return true;
    return false;
}

// --- Network data -----------------------------------------------------------------

void MainWindow::buildDataMenu()
{
    m_findDock = new QDockWidget(tr("Find"), this);
    m_findDock->setObjectName("findDock");
    m_find = new FindPanel([this] { return drawing(false); }, m_findDock);
    m_findDock->setWidget(m_find);
    addDockWidget(Qt::LeftDockWidgetArea, m_findDock);
    m_findDock->hide();
    connect(m_find, &FindPanel::resultActivated, this, &MainWindow::showItem);

    QMenu *edit = menuBar()->actions().value(1)->menu();
    edit->addSeparator();
    QAction *find = edit->addAction(tr("&Find…"));
    find->setShortcut(QKeySequence::Find);
    connect(find, &QAction::triggered, this, [this] {
        m_findDock->show();
        m_findDock->raise();
        m_find->focusSearch();
    });

    QMenu *arrange = menuBar()->actions().value(2)->menu();
    arrange->addSeparator();
    QAction *layout = arrange->addAction(tr("Auto &Layout"));
    layout->setShortcut(QKeySequence(tr("Ctrl+Shift+L")));
    layout->setToolTip(tr("Arrange the selected devices (or the whole page) in tiers: Internet, firewalls, routers, switches, hosts"));
    connect(layout, &QAction::triggered, this, [this] { m_scene->autoLayout(true); });

    QAction *labels = arrange->addAction(tr("Arrange Link Lab&els"));
    labels->setToolTip(tr("Move the labels and interface names of the selected links (or of the whole page) so "
                          "that they don't cover each other, devices or other lines"));
    connect(labels, &QAction::triggered, this, [this] {
        if (m_scene->arrangeSelectedLabels() == 0)
            statusBar()->showMessage(tr("The labels already fit."), 3000);
    });

    QAction *ports = arrange->addAction(tr("Connection &Points of Shape…"));
    m_portsAct = ports;
    ports->setToolTip(tr("Place the connection points on the ports drawn on the selected device (all devices of that shape follow)"));
    connect(ports, &QAction::triggered, this, [this] {
        const QList<NodeItem *> nodes = m_scene->selectedNodes();
        if (nodes.size() != 1) {
            QMessageBox::information(this, tr("Connection points"), tr("Select one device first."));
            return;
        }
        PortEditor::editStencil(nodes.first()->data().stencilId, this);
    });

    QMenu *data = new QMenu(tr("&Data"), this);
    menuBar()->addMenu(data);   // last, after Format
    QAction *imp = data->addAction(tr("&Import from CSV…"));
    imp->setToolTip(tr("Build a new page from a list of devices (and links) exported from Excel or an inventory"));
    connect(imp, &QAction::triggered, this, &MainWindow::importFromCsv);
    QAction *exp = data->addAction(tr("&Export Inventory (CSV)…"));
    connect(exp, &QAction::triggered, this, &MainWindow::exportInventory);
    data->addSeparator();
    QAction *ips = data->addAction(tr("&Check IP Addresses…"));
    ips->setToolTip(tr("Find duplicate and invalid IP addresses on every page"));
    connect(ips, &QAction::triggered, this, &MainWindow::checkIpAddresses);
    data->addSeparator();
    data->addAction(layout);
    data->addAction(find);
    QMenu *view = menuBar()->actions().value(3)->menu();
    view->addAction(m_findDock->toggleViewAction());

    buildLanguageMenu(view);
    buildAiMenu();
    buildHelpMenu();
}

void MainWindow::showItem(int page, const QString &id)
{
    if (page < 0 || page >= m_pages.size())
        return;
    if (page != m_current)
        switchToPage(page);
    QGraphicsItem *it = m_scene->itemById(id);
    if (!it)
        return;
    m_scene->clearSelection();
    it->setSelected(true);
    m_view->centerOn(it);
}

QString MainWindow::stencilForType(const QString &type) const
{
    return StencilLibrary::instance().stencilForType(type);
}

static QString readText(const QString &path, QString *error)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        *error = f.errorString();
        return {};
    }
    const QByteArray bytes = f.readAll();
    QString text = QString::fromUtf8(bytes);
    if (text.contains(QChar::ReplacementCharacter))   // not UTF-8: Excel's "CSV" is often Windows-1252
        text = QString::fromLatin1(bytes);
    return text;
}

void MainWindow::importFromCsv()
{
    QDialog dlg(this);
    dlg.setWindowTitle(tr("Import from CSV"));
    auto *form = new QFormLayout(&dlg);
    auto *intro = new QLabel(tr("Devices: one row each, with columns such as <i>name, type, hostname, vendor, model, ip</i>. "
                                "Other columns become custom fields.<br>Links (optional): <i>from, to, fromIf, toIf, speed, vlan</i>, "
                                "using the device names."), &dlg);
    intro->setWordWrap(true);
    form->addRow(intro);
    auto picker = [&dlg, this](QLineEdit *&edit) {
        auto *row = new QWidget(&dlg);
        auto *h = new QHBoxLayout(row);
        h->setContentsMargins(0, 0, 0, 0);
        edit = new QLineEdit(row);
        auto *browse = new QToolButton(row);
        browse->setText(QStringLiteral("…"));
        QLineEdit *e = edit;
        connect(browse, &QToolButton::clicked, &dlg, [this, e] {
            const QString p = QFileDialog::getOpenFileName(this, tr("CSV file"), {}, tr("CSV files (*.csv *.txt);;All files (*)"));
            if (!p.isEmpty()) e->setText(p);
        });
        h->addWidget(edit, 1);
        h->addWidget(browse);
        return row;
    };
    QLineEdit *devEdit = nullptr, *linkEdit = nullptr;
    form->addRow(tr("Devices:"), picker(devEdit));
    form->addRow(tr("Links:"), picker(linkEdit));
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    dlg.resize(520, dlg.sizeHint().height());
    if (dlg.exec() != QDialog::Accepted || devEdit->text().isEmpty())
        return;

    QString err;
    const CsvTable devices = parseCsv(readText(devEdit->text(), &err));
    CsvTable links;
    if (err.isEmpty() && !linkEdit->text().isEmpty())
        links = parseCsv(readText(linkEdit->text(), &err));
    if (!err.isEmpty()) {
        QMessageBox::warning(this, tr("Import from CSV"), err);
        return;
    }
    QStringList warnings;
    Document doc = importCsv(devices, links, [this](const QString &t) { return stencilForType(t); }, &warnings);
    if (doc.nodes.isEmpty()) {
        QMessageBox::warning(this, tr("Import from CSV"),
                             tr("No devices found. The first row must name the columns (e.g. name, type, ip).")
                                 + (warnings.isEmpty() ? QString() : QStringLiteral("\n\n") + warnings.join('\n')));
        return;
    }
    QList<LayoutNode> ln;
    for (Node &n : doc.nodes) {
        if (const Stencil *s = StencilLibrary::instance().find(n.stencilId))
            n.size = s->defaultSize;
        ln << LayoutNode{n.id, n.size, typeRank(n.stencilId)};
    }
    QList<QPair<QString, QString>> edges;
    for (const Link &l : doc.links)
        edges << qMakePair(l.fromNode, l.toNode);
    const QHash<QString, QPointF> pos = layeredLayout(ln, edges, QPointF(40, 40), 60, 100);
    for (Node &n : doc.nodes)
        n.pos = pos.value(n.id);
    doc.pageName = QFileInfo(devEdit->text()).completeBaseName();
    doc.setup = m_scene->pageInfo().setup;
    appendPage(doc);
    QTimer::singleShot(0, m_view, &DiagramView::zoomToFit);
    const QString done = tr("Imported %1 devices and %2 links into the page \"%3\".")
                             .arg(doc.nodes.size()).arg(doc.links.size()).arg(doc.pageName);
    if (warnings.isEmpty()) {
        statusBar()->showMessage(done, 5000);
    } else {
        QMessageBox box(QMessageBox::Information, tr("Import from CSV"),
                        done + QStringLiteral("\n\n") + warnings.join('\n'), QMessageBox::Ok, this);
        box.setTextFormat(Qt::PlainText);
        box.exec();
    }
}

void MainWindow::exportInventory()
{
    QString base = m_path.isEmpty() ? tr("inventory") : QFileInfo(m_path).completeBaseName();
    QString path = QFileDialog::getSaveFileName(this, tr("Export inventory"), base + QStringLiteral("-devices.csv"),
                                                tr("CSV files (*.csv)"));
    if (path.isEmpty())
        return;
    if (!path.endsWith(QLatin1String(".csv"), Qt::CaseInsensitive))
        path += QStringLiteral(".csv");
    // Excel in locales with a decimal comma (Italian included) expects ';'.
    const QChar sep = QLocale::system().decimalPoint() == QLatin1Char(',') ? QChar(';') : QChar(',');
    const Drawing d = drawing(false);
    auto typeName = [](const QString &id) {
        const Stencil *s = StencilLibrary::instance().find(id);
        return s ? s->name : id;
    };
    QString stem = path.left(path.size() - 4);
    if (stem.endsWith(QLatin1String("-devices")))
        stem.chop(8);
    const QList<std::pair<QString, QList<QStringList>>> files{
        {path, deviceInventory(d, typeName)},
        {stem + QStringLiteral("-links.csv"), linkInventory(d)},
        {stem + QStringLiteral("-interfaces.csv"), interfaceInventory(d)},
    };
    QStringList written;
    for (const auto &[file, rows] : files) {
        QFile f(file);
        if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            QMessageBox::warning(this, tr("Export inventory"), tr("Cannot write %1:\n%2").arg(file, f.errorString()));
            return;
        }
        const QByteArray csv = "\xEF\xBB\xBF" + writeCsv(rows, sep).toUtf8();   // BOM: Excel then reads accents correctly
        if (f.write(csv) != csv.size() || !f.flush()) {
            QMessageBox::warning(this, tr("Export inventory"), tr("Cannot write %1:\n%2").arg(file, f.errorString()));
            return;
        }
        written << QFileInfo(file).fileName();
    }
    statusBar()->showMessage(tr("Exported %1").arg(written.join(QStringLiteral(", "))), 5000);
}

void MainWindow::checkIpAddresses()
{
    const Drawing d = drawing(false);
    const QList<IpIssue> issues = netd::checkIpAddresses(d);
    if (issues.isEmpty()) {
        QMessageBox::information(this, tr("Check IP addresses"), tr("No duplicate or invalid IP addresses."));
        return;
    }
    auto *dlg = new QDialog(this);
    dlg->setAttribute(Qt::WA_DeleteOnClose);
    dlg->setWindowTitle(tr("Check IP addresses"));
    auto *lay = new QVBoxLayout(dlg);
    auto *tree = new QTreeWidget(dlg);
    tree->setHeaderLabels({tr("Address"), tr("Device"), tr("Where"), tr("Page")});
    for (const IpIssue &is : issues) {
        auto *top = new QTreeWidgetItem(tree, {is.ip, is.duplicate ? tr("used %1 times").arg(is.uses.size())
                                                                    : tr("not a valid address")});
        top->setForeground(0, is.duplicate ? QColor(0xb9, 0x1c, 0x1c) : QColor(0xb4, 0x53, 0x09));
        for (const IpUse &u : is.uses) {
            auto *c = new QTreeWidgetItem(top, {QString(), u.device, u.where, d.pages.value(u.page).pageName});
            c->setData(0, Qt::UserRole, d.pages.value(u.page).pageId);   // pages can move while the list is open
            c->setData(0, Qt::UserRole + 1, u.nodeId);
        }
        top->setExpanded(true);
    }
    for (int c = 0; c < 4; ++c)
        tree->resizeColumnToContents(c);
    connect(tree, &QTreeWidget::itemActivated, this, [this](QTreeWidgetItem *it) {
        if (it->parent())
            showItem(pageIndex(it->data(0, Qt::UserRole).toString()), it->data(0, Qt::UserRole + 1).toString());
    });
    auto *hint = new QLabel(tr("Double-click a device to show it."), dlg);
    lay->addWidget(tree);
    lay->addWidget(hint);
    dlg->resize(560, 360);
    dlg->show();
}

// --- Files -------------------------------------------------------------------------

void MainWindow::newDocument()
{
    if (!maybeSave())
        return;
    setDrawing(Drawing());
    m_path.clear();
    updateTitle();
}

void MainWindow::open()
{
    if (!maybeSave())
        return;
    const QString path = QFileDialog::getOpenFileName(this, tr("Open diagram"), {}, tr(kOpenFilter));
    if (!path.isEmpty())
        openFile(path);
}

bool MainWindow::openFile(const QString &path)
{
    const QString suffix = QFileInfo(path).suffix().toLower();
    if (suffix == QLatin1String("drawio") || suffix == QLatin1String("dio"))
        return importDrawioPath(path);
    if (suffix == QLatin1String("vsdx") || suffix == QLatin1String("vsd"))
        return importVisioPath(path);
    QString err;
    const Drawing d = Drawing::load(path, &err);
    if (!err.isEmpty()) {
        QMessageBox::warning(this, tr("Open diagram"), tr("Cannot open %1:\n%2").arg(path, err));
        return false;
    }
    setDrawing(d);
    m_path = path;
    m_aiBackup.clear();
    updateTitle();
    QTimer::singleShot(0, m_view, &DiagramView::zoomToFit);  // after layout
    return true;
}

bool MainWindow::save()
{
    if (m_path.isEmpty())
        return saveAs();
    QString err;
    if (!writeDrawing(&err)) {
        QMessageBox::warning(this, tr("Save diagram"), err);
        return false;
    }
    m_aiBackup.clear();   // the user's version: an assistant that saves later backs it up first
    return true;
}

bool MainWindow::writeDrawing(QString *error)
{
    if (!drawing().save(m_path, error))
        return false;
    for (const Page &pg : std::as_const(m_pages))
        pg.undo->setClean();
    m_pagesDirty = false;
    updateTitle();
    statusBar()->showMessage(tr("Saved %1").arg(m_path), 3000);
    return true;
}

bool MainWindow::saveAs()
{
    QString path = QFileDialog::getSaveFileName(this, tr("Save diagram"), m_path, tr(kFileFilter));
    if (path.isEmpty())
        return false;
    if (QFileInfo(path).suffix().isEmpty())
        path += ".netd";
    const QString before = m_path;
    m_path = path;
    if (save())
        return true;
    m_path = before;   // nothing was written there: Save must not go on trying
    updateTitle();
    return false;
}

void MainWindow::exportImage()
{
    const QPointer<DiagramScene> scene = m_scene;
    const QString path = QFileDialog::getSaveFileName(this, tr("Export current page"), {},
                                                      tr("PNG image (*.png);;SVG image (*.svg)"));
    if (path.isEmpty() || !scene)
        return;
    const QSizeF size = scene->printRect().size();
    if (path.endsWith(".svg", Qt::CaseInsensitive)) {
        QSaveFile file(path);
        QSvgGenerator gen;
        gen.setOutputDevice(&file);
        gen.setSize(size.toSize());
        gen.setViewBox(QRectF(QPointF(0, 0), size));
        gen.setTitle(scene->pageInfo().pageName);
        bool ok = file.open(QIODevice::WriteOnly);
        if (ok) {
            QPainter p;
            ok = p.begin(&gen);
            if (ok) {
                scene->renderPage(&p, QRectF(QPointF(0, 0), size));
                ok = p.end();
            }
        }
        if (!ok || !file.commit()) {
            QMessageBox::warning(this, tr("Export"), tr("Cannot write %1").arg(path));
            return;
        }
    } else {
        // Twice the size for sharpness, but never past ~100 megapixels.
        const qreal scale = std::min(2.0, std::sqrt(100e6 / std::max(1.0, size.width() * size.height())));
        QImage img((size * scale).toSize().expandedTo(QSize(1, 1)), QImage::Format_ARGB32);
        if (img.isNull()) {
            QMessageBox::warning(this, tr("Export"), tr("Cannot write %1").arg(path));
            return;
        }
        img.fill(Qt::white);
        QPainter p(&img);
        p.setRenderHint(QPainter::Antialiasing);
        scene->renderPage(&p, QRectF(img.rect()));
        p.end();
        if (!img.save(path)) {
            QMessageBox::warning(this, tr("Export"), tr("Cannot write %1").arg(path));
            return;
        }
    }
    statusBar()->showMessage(tr("Exported %1").arg(path), 3000);
}

static QPageLayout layoutFor(DiagramScene *s)
{
    const PageSetup &setup = s->pageInfo().setup;
    const QPageLayout::Orientation o = setup.landscape ? QPageLayout::Landscape : QPageLayout::Portrait;
    QPageSize size;
    if (setup.paper == QLatin1String("A4")) size = QPageSize(QPageSize::A4);
    else if (setup.paper == QLatin1String("A3")) size = QPageSize(QPageSize::A3);
    else if (setup.paper == QLatin1String("Letter")) size = QPageSize(QPageSize::Letter);
    else if (setup.paper == QLatin1String("Tabloid")) size = QPageSize(QPageSize::Tabloid);
    else {
        // Fit: the page is as big as the drawing (96 scene units per inch, 72 points).
        const QSizeF pts = s->printRect().size() * 0.75;
        return QPageLayout(QPageSize(pts, QPageSize::Point, QString(), QPageSize::ExactMatch),
                           QPageLayout::Portrait, QMarginsF());
    }
    return QPageLayout(size, o, QMarginsF());
}

bool MainWindow::paintPages(QPagedPaintDevice *device, QPainter *p, const QList<DiagramScene *> &pages)
{
    const bool pdf = dynamic_cast<QPdfWriter *>(device) != nullptr;
    bool first = true;
    for (DiagramScene *s : pages) {
        if (pdf)
            device->setPageLayout(layoutFor(s));
        if (first) {
            if (!p->begin(device))
                return false;
            p->setRenderHint(QPainter::Antialiasing);
            first = false;
        } else {
            device->newPage();
        }
        s->renderPage(p, QRectF(0, 0, device->width(), device->height()));
    }
    return first || p->end();
}

void MainWindow::exportPdf()
{
    QString base = m_path.isEmpty() ? QString() : QFileInfo(m_path).completeBaseName() + ".pdf";
    QString path = QFileDialog::getSaveFileName(this, tr("Export PDF"), base, tr("PDF document (*.pdf)"));
    if (path.isEmpty())
        return;
    if (QFileInfo(path).suffix().isEmpty())
        path += ".pdf";
    QList<DiagramScene *> pages;
    for (const Page &pg : std::as_const(m_pages))
        if (!pg.scene->pageInfo().isBackground)
            pages << pg.scene;
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        QMessageBox::warning(this, tr("Export"), tr("Cannot write %1").arg(path));
        return;
    }
    QPdfWriter writer(&file);
    writer.setTitle(m_title.isEmpty() ? QFileInfo(m_path).completeBaseName() : m_title);
    writer.setCreator(QStringLiteral("NetDraft"));
    writer.setResolution(300);
    QPainter p;
    if (!paintPages(&writer, &p, pages) || !file.commit()) {
        QMessageBox::warning(this, tr("Export"), tr("Cannot write %1").arg(path));
        return;
    }
    statusBar()->showMessage(tr("Exported %1 page(s) to %2").arg(pages.size()).arg(path), 4000);
}

void MainWindow::print()
{
    DiagramScene *const current = m_scene;   // pages are only added while the dialog is open, never removed
    QList<DiagramScene *> foreground;
    for (const Page &pg : std::as_const(m_pages))
        if (!pg.scene->pageInfo().isBackground)
            foreground << pg.scene;
    QPrinter printer(QPrinter::HighResolution);
    printer.setPageLayout(layoutFor(m_scene));
    printer.setFromTo(1, int(foreground.size()));
    QPrintDialog dlg(&printer, this);
    dlg.setOption(QAbstractPrintDialog::PrintPageRange);
    dlg.setOption(QAbstractPrintDialog::PrintCurrentPage);
    if (dlg.exec() != QDialog::Accepted)
        return;
    QList<DiagramScene *> pages;
    if (printer.printRange() == QPrinter::CurrentPage) {
        pages << current;
    } else if (printer.printRange() == QPrinter::PageRange) {
        for (int n = std::max(1, printer.fromPage()); n <= printer.toPage() && n <= foreground.size(); ++n)
            pages << foreground[n - 1];   // pages count from 1; 0 means "not set"
    } else {
        pages = foreground;
    }
    QPainter p;
    paintPages(&printer, &p, pages);
}

bool MainWindow::maybeSave()
{
    if (!anyModified())
        return true;
    const auto r = QMessageBox::question(this, tr("Unsaved changes"),
                                         tr("Save changes to the current diagram?"),
                                         QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel);
    if (r == QMessageBox::Save)
        return save();
    return r == QMessageBox::Discard;
}

void MainWindow::updateTitle()
{
    const QString name = m_path.isEmpty() ? tr("Untitled") : QFileInfo(m_path).fileName();
    setWindowTitle(QStringLiteral("%1%2 — NetDraft").arg(name, anyModified() ? "*" : ""));
}

void MainWindow::closeEvent(QCloseEvent *e)
{
    if (maybeSave())
        e->accept();
    else
        e->ignore();
}

} // namespace netd
