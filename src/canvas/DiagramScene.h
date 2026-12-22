// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "canvas/NodeItem.h"
#include "core/Arrange.h"
#include "core/Document.h"

#include <QGraphicsScene>
#include <QHash>
#include <QSet>
#include <QtMath>
#include <functional>

class QUndoStack;
class QGraphicsLineItem;
class QTimer;

namespace netd {

class NodeItem;
class LinkItem;
class GuideItem;
class AnnotationItem;
struct GroupingState;


class DiagramScene : public QGraphicsScene {
    Q_OBJECT
public:
    // Shape, Line, Polyline and Freehand draw shapes and lines (annotations
    // of kind "shape" and "path"); after one drawing the scene returns to Select.
    enum class Mode { Select, Connect, Text, Shape, Line, Polyline, Freehand };
    static bool isDrawingMode(Mode m) { return m == Mode::Shape || m == Mode::Line || m == Mode::Polyline || m == Mode::Freehand; }
    static constexpr qreal kGrid = 10.0;

    explicit DiagramScene(QUndoStack *undo, QObject *parent = nullptr);
    ~DiagramScene() override;

    Mode mode() const { return m_mode; }
    void setMode(Mode m);
    // A drag in progress (move, resize, link, connect). finish: keeps what was
    // done so far as an undo step. cancel: puts everything back, no undo step
    // (safe inside undo/redo). release: cancels it only if it holds one of these items.
    void finishInteraction();
    void cancelInteraction();
    void releaseItems(const QList<NodeItem *> &nodes, const QList<LinkItem *> &links, const QList<AnnotationItem *> &anns);
    QUndoStack *undoStack() const { return m_undo; }

    bool snapToGrid() const { return m_snap; }
    void setSnapToGrid(bool on) { m_snap = on; }
    // Dynamic guides: while dragging, snap to edges and centres of nearby shapes.
    bool smartGuides() const { return m_smartGuides; }
    void setSmartGuides(bool on) { m_smartGuides = on; }

    Document toDocument() const;
    void loadDocument(const Document &doc);   // replaces content, clears undo
    // Brings the page to `target` with undoable commands (one undo step):
    // items added, removed or changed by id. Groups, layers and guides stay.
    void applyDocument(const Document &target, const QString &text);
    void clearDiagram();

    void deleteSelection();
    NodeItem *addNodeFromStencil(const QString &stencilId, const QPointF &center);

    // Arrange. Groups act as one unit: they are aligned and stacked as a block.
    QList<NodeItem *> selectedNodes() const;
    int selectedUnitCount() const;
    void alignSelection(Align how);
    void distributeSelection(Distribute how);
    void restackSelection(Restack how);
    void nudgeSelection(const QPointF &delta);
    bool canGroup() const { return selectedUnitCount() >= 2; }
    bool canUngroup() const;
    void groupSelection();
    void ungroupSelection();

    // Shape tools (phase 2).
    void rotateSelection(qreal degrees);
    void flipSelection(Qt::Orientation axis);
    enum class MatchSize { Width, Height, Both };
    void matchSizeSelection(MatchSize how);
    void spaceSelection(Distribute how, qreal gap);
    void setSelectionLocked(bool locked);
    bool selectionHasLocked() const;

    // Clipboard: a fragment is a small NetDraft document (JSON).
    static constexpr const char *kFragmentMime = "application/x-netdraft-fragment";
    QByteArray selectionFragment() const;
    void pasteFragment(const QByteArray &fragment, const QPointF &offset);

    // Ruler guides.
    QList<Guide> guides() const;
    void setGuides(const QList<Guide> &guides);
    void addGuide(Qt::Orientation o, qreal pos);
    void setGuidePreview(Qt::Orientation o, qreal pos);
    void clearGuidePreview();
    bool guidesVisible() const { return m_guidesVisible; }
    void setGuidesVisible(bool on);

    // Connectors (phase 3).
    const DocSettings &settings() const { return m_settings; }
    void setSettings(const DocSettings &s);
    void scheduleRelations();   // redraw relation arrows soon (a device moved)
    NodeItem *nodeById(const QString &id) const;
    QGraphicsItem *itemById(const QString &id) const;   // device, link or annotation
    // Hierarchical layout of the selected devices (or all, if none or !selectionOnly).
    void autoLayout(bool selectionOnly);
    QList<LinkItem *> selectedLinks() const;
    void setLinksData(const QHash<LinkItem *, Link> &after, const QString &text);
    void resetSelectedRoutes();
    // Moves link labels and interface names so that they don't cover each
    // other, devices, texts or other lines: the labels of `linkIds` (all
    // links when empty), the others stay put. One undo step; returns how
    // many links changed.
    int arrangeLabels(const QStringList &linkIds = {});
    // The same for the selected links and the links of the selected devices
    // (the whole page when nothing is selected).
    int arrangeSelectedLabels();
    void rerouteAll();

    // Body of a device or box of an annotation, in scene coordinates.
    static QRectF itemRect(const QGraphicsItem *it);
    static bool itemLocked(const QGraphicsItem *it);

    // Text, containers, callouts and formatting (phase 4).
    LinkItem *linkById(const QString &id) const;
    QList<AnnotationItem *> selectedAnnotations() const;
    AnnotationItem *addAnnotation(const QString &kind, const QPointF &topLeft, const QString &text = {});
    void addContainerAroundSelection();
    // Shows note `noteIndex` of the selected device/link on the page.
    void addCalloutForNote(int noteIndex);
    void setAnnotationText(AnnotationItem *a, const QString &text);
    void editTextStyle(const std::function<void(ShapeStyle &)> &edit, const QString &text);
    void editShapeStyle(const std::function<void(ShapeStyle &)> &edit, const QString &text);
    // Any change to the selected annotations (e.g. which shape), one undo step.
    void editAnnotations(const std::function<void(Annotation &)> &edit, const QString &text);
    void copyFormat();
    void pasteFormat();
    bool hasCopiedFormat() const { return m_formatClip.valid; }
    struct Theme {
        QString name;
        QString link, container, containerFill, text, calloutFill, calloutLine;
    };
    static QList<Theme> themes();
    void applyTheme(const Theme &t);
    void notifyCallouts();

    // Drawing shapes and lines. New ones take the look of the last shape (or
    // line) that was formatted, as in vector editors.
    QString drawShape() const { return m_drawShape; }
    void setDrawShape(const QString &shape);
    AnnotationItem *addShape(const QString &shape, const QRectF &rect);
    AnnotationItem *addPath(const QList<QPointF> &scenePoints, bool closed, bool smooth);
    ShapeStyle defaultDrawStyle(bool path) const { return path ? m_pathStyle : m_shapeStyle; }
    void finishPolyline();
    void cancelDrawing();
    // Same chosen shape and remembered looks as `other` (another page).
    void copyDrawingDefaults(const DiagramScene *other);
    bool isDrawingInProgress() const { return m_drawing; }

    // Pages, layers, printing (phase 5).
    const Document &pageInfo() const { return m_page; }   // page fields only, no content
    void setPageInfo(const Document &info);                  // id, name, background, setup, layers
    void setBackgroundScene(DiagramScene *bg);
    DiagramScene *backgroundScene() const { return m_bgScene; }
    std::function<QString(const QString &)> pageNameResolver;
    void setPrintMode(bool on);
    bool printMode() const { return m_printMode; }
    QRectF contentRect() const;          // everything drawn on the page, without the guides
    QRectF printRect() const;            // what a printout / PDF / image of this page shows
    void renderPage(QPainter *p, const QRectF &target);  // print-mode render of printRect()
    // An OpenStreetMap map is drawn under this page (its own or its background page's).
    bool showsMap() const;

    const QList<Layer> &layers() const { return m_page.layers; }
    void setLayers(const QList<Layer> &layers);          // undoable
    QString activeLayer() const { return m_activeLayer; }
    void setActiveLayer(const QString &id) { m_activeLayer = id; }
    void assignSelectionToLayer(const QString &id);
    static QString itemLayer(const QGraphicsItem *it);
    void applyLayers();

    // Off-page reference to `pageId`, at the centre of the view.
    AnnotationItem *addPageReference(const QString &pageId, const QPointF &topLeft);

    GroupingState groupingState() const;
    void setGroupingState(const GroupingState &state);
    QString outermostGroupOf(const NodeItem *node) const;

    // Called by NodeItem while it is dragged: keeps the whole selection moving
    // by the same, grid-snapped offset.
    QPointF constrainDrag(const QGraphicsItem *item, const QPointF &proposed) const;

    friend class RelationsItem;
signals:
    void documentChanged();
    void notesRequested();
    void editAnnotationRequested(netd::AnnotationItem *item);
    void pageLinkActivated(const QString &pageId);
    void layersChanged();
    void aboutToClear();   // items are about to be destroyed
    void mapChanged();     // the page's map background was turned on/off or moved
    void modeChanged();    // the scene changed its own mode (e.g. back to Select after drawing)

protected:
    void drawBackground(QPainter *p, const QRectF &rect) override;
    void drawForeground(QPainter *p, const QRectF &rect) override;
    void dragEnterEvent(QGraphicsSceneDragDropEvent *e) override;
    void dragMoveEvent(QGraphicsSceneDragDropEvent *e) override;
    void dropEvent(QGraphicsSceneDragDropEvent *e) override;
    void mousePressEvent(QGraphicsSceneMouseEvent *e) override;
    void mouseMoveEvent(QGraphicsSceneMouseEvent *e) override;
    void mouseReleaseEvent(QGraphicsSceneMouseEvent *e) override;
    void keyPressEvent(QKeyEvent *e) override;
    void mouseDoubleClickEvent(QGraphicsSceneMouseEvent *e) override;

private:
    NodeItem *createNode(const Node &n);
    NodeItem *nodeAt(const QPointF &scenePos) const;
    // The device a link end dropped here belongs to: the one with a connection
    // point within reach (dots lie on the edge, so half of each is outside the
    // shape), else the one under the pointer. `port` is -1 when no point is near.
    NodeItem *linkTargetAt(const QPointF &scenePos, int *port, const NodeItem *exclude = nullptr) const;
    QList<NodeItem *> allNodes() const;
    void showAllPorts(bool show);
    QPointF snapPoint(const QPointF &p) const;
    QHash<QString, QString> groupParents() const;
    // Selected nodes split into units: one list per outermost group or loose node.
    QList<QList<NodeItem *>> selectedUnits() const;
    static QRectF unitRect(const QList<NodeItem *> &unit);
    // Units for align/distribute/nudge: node units plus annotations.
    QList<QList<QGraphicsItem *>> arrangeUnits() const;
    // Items lying inside a container (by centre), not counting `exclude`.
    QList<QGraphicsItem *> containerMembers(const AnnotationItem *container) const;
    void applyOffsets(const QList<QList<QGraphicsItem *>> &units, const QList<QPointF> &offsets,
                      const QString &text);
    void syncGroupSelection();
    void updateHandles();
    // Resize, rotate or move cursor over the handle under the mouse.
    void updateHoverCursor(const QPointF &scenePos);
    void setViewCursor(const QCursor *cursor);
    qreal viewZoom() const;
    QList<NodeItem *> selectedMovableNodes() const;
    void clearInteraction();
    bool touchesInteraction(const Document &target) const;
    void commitHandleDrag();
    void commitAnnotationDrag();
    void commitMove();
    void beginHandleDrag(NodeItem *node, int handle, const QPointF &scenePos);
    void updateHandleDrag(const QPointF &scenePos, Qt::KeyboardModifiers mods);
    QList<GuideItem *> guideItems() const;
    void updateLinkDrag(const QPointF &scenePos);
    void finishLinkDrag(const QPointF &scenePos);
    void updateAnnotationDrag(const QPointF &scenePos, Qt::KeyboardModifiers mods);
    AnnotationItem *createAnnotationItem(const Annotation &a);
    QList<AnnotationItem *> allAnnotations() const;
    AnnotationItem *addDrawing(Annotation a, const QString &text);
    void updateDrawPreview(const QPointF &scenePos, Qt::KeyboardModifiers mods);
    void finishDrawing(const QPointF &scenePos, Qt::KeyboardModifiers mods);
    QPointF drawPoint(const QPointF &scenePos, Qt::KeyboardModifiers mods) const;
    void endDrawingMode();

    QUndoStack *m_undo;
    Mode m_mode = Mode::Select;
    bool m_snap = true;
    QHash<QGraphicsItem *, QPointF> m_pressPositions;
    QGraphicsItem *m_dragAnchor = nullptr;
    bool m_dragMoved = false;      // the mouse moved the pressed items
    QHash<QGraphicsItem *, QPointF> m_carried;     // container members moving along
    AnnotationItem *m_carrier = nullptr;
    NodeItem *m_connectFrom = nullptr;
    int m_connectFromPort = -1;
    QGraphicsLineItem *m_rubberLine = nullptr;
    int m_nodeCounter = 0;
    QHash<QString, Group> m_groups;
    QSet<QString> m_fullySelectedGroups;
    bool m_syncingSelection = false;

    // Handle drag (resize / rotate).
    NodeItem *m_handleNode = nullptr;
    int m_handle = -1;
    NodeState m_handleStart;
    NodeItem *m_primary = nullptr;   // last clicked node: reference for "same size"

    // Dynamic guides while dragging.
    bool m_smartGuides = true;
    QRectF m_pressBounds;
    mutable QPointF m_cacheRaw{qQNaN(), qQNaN()};
    mutable QPointF m_cacheDelta;
    mutable QList<QLineF> m_snapLines;

    // Ruler guides.
    bool m_guidesVisible = true;
    QList<Guide> m_guidesAtPress;
    bool m_guidePreviewOn = false;
    Qt::Orientation m_guidePreviewOrientation = Qt::Vertical;
    qreal m_guidePreviewPos = 0;
    DocSettings m_settings;
    // Link handle drag.
    LinkItem *m_linkDrag = nullptr;
    int m_linkHandleKind = 0;
    int m_linkHandleIndex = -1;
    Link m_linkStart;
    Link m_linkOriginal;   // state at press, for undo
    bool m_linkMoved = false;
    QList<QPointF> m_linkStartPoints;
    class RelationsItem *m_relationsItem = nullptr;
    QTimer *m_relationsTimer = nullptr;
    void refreshRelations();
    QTimer *m_rerouteTimer = nullptr;
    // Annotation resize.
    AnnotationItem *m_annDrag = nullptr;
    int m_annHandle = -1;
    bool m_handleCursor = false;   // the views show a handle cursor we set
    Annotation m_annStart;
    // Drawing tools.
    QString m_drawShape = QStringLiteral("rect");
    ShapeStyle m_shapeStyle, m_pathStyle;
    bool m_drawing = false;
    QPointF m_drawStart;
    QList<QPointF> m_drawPoints;   // scene coordinates (polyline, freehand)
    bool m_previewOn = false;
    Annotation m_preview;          // in scene coordinates (rect = position)
    // Format painter clipboard.
    struct FormatClip {
        bool valid = false;
        bool hasLine = false, hasShape = false;
        LineStyle line;
        QString route;
        ShapeStyle shape;   // text fields always; fill/line when hasShape
    } m_formatClip;

    Document m_page;
    DiagramScene *m_bgScene = nullptr;
    bool m_printMode = false;
    bool m_drawingAsBackground = false;
    bool m_mapConnected = false;
    static qreal viewScale(const QPainter *p);
    QString m_activeLayer;
    void setItemLayer(QGraphicsItem *it, const QString &id);
};

} // namespace netd
