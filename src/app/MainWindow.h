// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/Document.h"
#include "core/Exchange.h"
#include "core/McpEngine.h"

#include <QMainWindow>
#include <QPointer>

class QUndoStack;
class QUndoGroup;
class QTabBar;
class QPainter;
class QPagedPaintDevice;
class QLabel;
class QAction;
class QMenu;
class QSlider;
class QDockWidget;

namespace netd {

class DiagramScene;
class DiagramView;
class NotesPanel;
class AttachmentsPanel;
class PropertiesPanel;
class FormatPanel;
class LayersPanel;
class FindPanel;
class AnnotationItem;

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(QWidget *parent = nullptr);
    bool openFile(const QString &path);

protected:
    void closeEvent(QCloseEvent *e) override;

private:
    void buildActions();
    void buildArrangeMenu();
    void updateArrangeActions();
    void showNotes();
    // Right-click menu on the page and its objects (MainWindowContext.cpp)
    void showCanvasMenu(const QPoint &globalPos, const QPointF &scenePos, bool byMouse);
    void copySelection();
    void editAnnotation(netd::AnnotationItem *a);
    void pasteClipboard(bool inPlace);
    void newDocument();
    void open();
    bool save();
    bool saveAs();
    void exportImage();
    // Export / import with other tools (MainWindowExchange.cpp)
    void buildExchangeMenu(QMenu *file, QAction *before);
    ShapeLookup shapeLookup() const;
    QString exportBaseName() const;
    void exportAllImages();
    void exportNotesMarkdown();
    void exportNotesFolder();
    void exportDrawioFile();
    void exportVsdxFile();
    void exportContainerlabFile();
    void exportGns3File();
    void exportNetboxFiles();
    void importDrawioFile();
    bool importDrawioPath(const QString &path);
    void importVisioFile();
    bool importVisioPath(const QString &path);
    QString stencilForDrawioStyle(const QString &text) const;
    // AI assistants through MCP (MainWindowAi.cpp)
    void buildAiMenu();
    void setAiServer(bool on);
    void showAiConnectDialog();
    void applyAiChange(const Drawing &d, const McpEngine::Change &change);
    QString saveForAi(QString *done);
    bool writeDrawing(QString *error);   // the drawing to m_path, no dialogs
    // Help: user manual and interface language (MainWindowHelp.cpp)
    void buildHelpMenu();
    void buildLanguageMenu(QMenu *view);
    void showManual();
    bool maybeSave();
    void updateTitle();

    // Pages (phase 5): one scene and one undo history per page.
    struct Page {
        DiagramScene *scene = nullptr;
        QUndoStack *undo = nullptr;
    };
    Page createPage(const Document &doc);
    void setDrawing(const Drawing &d);
    Drawing drawing(bool embedStencils = true) const;
    void switchToPage(int index);
    int pageIndex(const QString &id) const;
    int pageOf(const DiagramScene *scene) const;   // -1 when that page is gone
    QString pageName(const QString &id) const;
    void refreshTabs();
    void updateBackgrounds();
    void addPage(bool background);
    void renamePage(int index);
    void deletePage(int index);
    void movePage(int delta);
    void pageSetup();
    void chooseBackground();
    void insertPageReference();
    bool anyModified() const;
    void exportPdf();
    void print();
    bool paintPages(QPagedPaintDevice *device, QPainter *p, const QList<DiagramScene *> &pages);
    void buildPageMenu();
    // OpenStreetMap background (MainWindowMap.cpp)
    void buildMapMenu(QMenu *page);
    void mapBackground();
    void updateMapAttribution();
    void buildMapBar();
    void syncMapBar();
    void setMapZoom(int zoom, bool live);
    void setMapStrength(int percent, bool live);
    void commitMapEdit(const MapBackground &after);
    QAction *m_onlineMapsAct = nullptr;
    QWidget *m_mapBar = nullptr;
    QSlider *m_mapZoom = nullptr;
    QSlider *m_mapStrength = nullptr;
    QLabel *m_mapZoomLabel = nullptr;
    bool m_mapEditing = false;         // a slider is being dragged: changes are a preview
    QPointer<DiagramScene> m_mapScene; // the page being dragged on
    MapBackground m_mapBefore;         // the map when the drag began, for undo
    // Network data (phase 6)
    void buildDataMenu();
    void showItem(int page, const QString &id);
    void exportInventory();
    void checkIpAddresses();
    void importFromCsv();
    QString stencilForType(const QString &type) const;
    void appendPage(Document doc);
    void goToPage(const QString &id, const QString &fromId);
    void setPageInfo(int index, const Document &info, const QString &text);

    QUndoGroup *m_undoGroup;
    QList<Page> m_pages;
    int m_current = -1;
    QTabBar *m_tabs = nullptr;
    QUndoStack *m_undo = nullptr;     // current page's
    DiagramScene *m_scene = nullptr;  // current page's
    DiagramView *m_view;
    PropertiesPanel *m_props = nullptr;
    FormatPanel *m_format = nullptr;
    LayersPanel *m_layers = nullptr;
    QList<QMetaObject::Connection> m_sceneConns;
    QList<std::pair<QAction *, bool DocSettings::*>> m_settingActions;
    QLabel *m_zoomLabel;
    NotesPanel *m_notes = nullptr;
    QDockWidget *m_notesDock = nullptr;
    AttachmentsPanel *m_files = nullptr;
    QDockWidget *m_filesDock = nullptr;
    QDockWidget *m_formatDock = nullptr;
    QDockWidget *m_layersDock = nullptr;
    QDockWidget *m_findDock = nullptr;
    FindPanel *m_find = nullptr;
    class McpServer *m_mcp = nullptr;
    QAction *m_aiAction = nullptr;
    QAction *m_aiSaveAction = nullptr;
    QLabel *m_aiLabel = nullptr;
    QAction *m_snapAct = nullptr, *m_guidesAct = nullptr, *m_smartAct = nullptr;
    bool m_pagesDirty = false;   // pages added, removed, renamed or reordered
    QString m_title;
    QList<QAction *> m_needs2, m_needs3, m_needs1, m_needs2Nodes;
    QAction *m_lockAct = nullptr;
    QAction *m_selectAct = nullptr;
    int m_pasteCount = 0;
    QAction *m_groupAct = nullptr, *m_ungroupAct = nullptr;
    QString m_path;
    QString m_aiBackup;   // file whose .bak was made for the assistants' saves
    // Kept for the context menu: the same actions as the menu bar.
    QAction *m_cutAct = nullptr, *m_copyAct = nullptr, *m_pasteAct = nullptr, *m_pasteInAct = nullptr;
    QAction *m_dupAct = nullptr, *m_delAct = nullptr, *m_selAllAct = nullptr;
    QAction *m_copyFmtAct = nullptr, *m_pasteFmtAct = nullptr, *m_notesAct = nullptr, *m_portsAct = nullptr;
    QAction *m_zoomFitAct = nullptr, *m_zoom100Act = nullptr;
    QMenu *m_alignMenu = nullptr, *m_orderMenu = nullptr, *m_rotateMenu = nullptr;
    QDockWidget *m_propsDock = nullptr;
};

} // namespace netd
