// SPDX-License-Identifier: GPL-3.0-or-later
#include "canvas/Commands.h"
#include "canvas/DiagramScene.h"
#include "canvas/LinkItem.h"
#include "canvas/AnnotationItem.h"
#include "canvas/NodeItem.h"

#include "canvas/DiagramView.h"
#include <QFontMetricsF>
#include <QImage>
#include <QPainter>
#include <QApplication>
#include <QGraphicsSceneMouseEvent>
#include <QScopeGuard>
#include <QTest>
#include <QTextDocument>
#include <QSignalSpy>
#include <QPainter>
#include <QUndoStack>

using namespace netd;

class TestScene : public QObject {
    Q_OBJECT

    QUndoStack undo;
    DiagramScene *scene = nullptr;

    NodeItem *node(const QString &id) const
    {
        for (QGraphicsItem *it : scene->items())
            if (it->type() == NodeItem::Type && static_cast<NodeItem *>(it)->id() == id)
                return static_cast<NodeItem *>(it);
        return nullptr;
    }

    void select(const QStringList &ids)
    {
        scene->clearSelection();
        for (const QString &id : ids)
            node(id)->setSelected(true);
    }

    const Node *docNode(const Document &d, const QString &id)
    {
        for (const Node &n : d.nodes)
            if (n.id == id) return &n;
        return nullptr;
    }

private slots:
    void applyDocumentIsOneUndoStep()
    {
        QUndoStack undo;
        DiagramScene scene(&undo);
        Document doc;
        Node a; a.id = "a"; a.stencilId = "generic/router"; a.label = "R1"; a.pos = {0, 0};
        Node b; b.id = "b"; b.stencilId = "generic/switch"; b.label = "S1"; b.pos = {0, 200};
        Link l; l.id = "l"; l.fromNode = "a"; l.toNode = "b";
        doc.nodes << a << b;
        doc.links << l;
        scene.loadDocument(doc);
        const Document before = scene.toDocument();

        // As an AI tool would: rename and move R1, delete S1 (and its link),
        // add a firewall linked to R1, a note and a text box.
        Document target = before;
        target.nodes[0].label = "R1-core";
        target.nodes[0].pos = {100, 40};
        target.nodes[0].notes << Note{"cfg", "hostname R1"};
        target.nodes.removeAt(1);
        target.links.clear();
        Node c; c.id = "c"; c.stencilId = "generic/firewall"; c.label = "FW"; c.pos = {100, -200};
        target.nodes << c;
        Link l2; l2.id = "l2"; l2.fromNode = "c"; l2.toNode = "a"; l2.label = "uplink";
        target.links << l2;
        Annotation t = makeAnnotation("text");
        t.text = "hello";
        target.annotations << t;
        scene.applyDocument(target, "AI");
        QCOMPARE(undo.count(), 1);
        const Document now = scene.toDocument();
        QCOMPARE(now.nodes.size(), 2);
        QCOMPARE(now.links.size(), 1);
        QCOMPARE(now.links.first().label, QString("uplink"));
        QCOMPARE(now.annotations.size(), 1);
        QCOMPARE(scene.nodeById("a")->data().label, QString("R1-core"));
        QCOMPARE(scene.nodeById("a")->pos(), QPointF(100, 40));
        QCOMPARE(scene.nodeById("a")->data().notes.size(), 1);

        undo.undo();
        const Document back = scene.toDocument();
        QCOMPARE(back.nodes.size(), 2);
        QVERIFY(scene.nodeById("b"));
        QVERIFY(!scene.nodeById("c"));
        QCOMPARE(scene.nodeById("a")->data().label, QString("R1"));
        QCOMPARE(scene.nodeById("a")->pos(), QPointF(0, 0));
        QCOMPARE(back.links.size(), 1);
        QCOMPARE(back.links.first().id, QString("l"));
        QCOMPARE(back.annotations.size(), 0);
        undo.redo();
        QCOMPARE(scene.toDocument().nodes.size(), 2);
        QVERIFY(scene.nodeById("c"));
    }

    void init()
    {
        scene = new DiagramScene(&undo, this);
        Document d;
        d.nodes = {
            Node{"a", "x/y", "A", {0, 0}, {64, 64}, {}},
            Node{"b", "x/y", "B", {100, 50}, {80, 40}, {}},
            Node{"c", "x/y", "C", {33, 200}, {64, 64}, {}},
            Node{"d", "x/y", "D", {400, 10}, {64, 64}, {}},
        };
        scene->loadDocument(d);
    }

    void cleanup()
    {
        undo.clear();
        delete scene;
        scene = nullptr;
    }

    void alignLeftIsExactAndUndoable()
    {
        select({"a", "b", "c"});
        scene->alignSelection(Align::Left);
        QCOMPARE(node("b")->pos().x(), 0.0);
        QCOMPARE(node("c")->pos().x(), 0.0);
        undo.undo();
        QCOMPARE(node("b")->pos(), QPointF(100, 50));
        QCOMPARE(node("c")->pos(), QPointF(33, 200));
    }

    void alignCentersNotSnapped()
    {
        // 64 and 80 wide: centres can only match off-grid. Must not be rounded.
        select({"a", "b"});
        scene->alignSelection(Align::HCenter);
        QCOMPARE(node("a")->bodySceneRect().center().x(), node("b")->bodySceneRect().center().x());
    }

    void groupSelectsAndMovesAsUnit()
    {
        select({"a", "b"});
        QVERIFY(scene->canGroup());
        scene->groupSelection();
        QVERIFY(!node("a")->group().isEmpty());
        QCOMPARE(node("a")->group(), node("b")->group());
        QCOMPARE(scene->toDocument().groups.size(), 1);

        // Picking one member picks the whole group.
        select({"a"});
        QVERIFY(node("b")->isSelected());
        QCOMPARE(scene->selectedUnitCount(), 1);

        // Aligning the group with another node moves the group as a block.
        node("c")->setSelected(true);
        const QPointF relBefore = node("b")->pos() - node("a")->pos();
        scene->alignSelection(Align::Top);
        QCOMPARE(node("b")->pos() - node("a")->pos(), relBefore);

        // Undo the align, then the grouping.
        undo.undo();
        undo.undo();
        QVERIFY(node("a")->group().isEmpty());
        QVERIFY(scene->toDocument().groups.isEmpty());
    }

    void nestedUngroupKeepsInnerGroup()
    {
        select({"a", "b"});
        scene->groupSelection();
        const QString inner = node("a")->group();
        select({"a", "c"});  // selects a, b (group) and c
        QCOMPARE(scene->selectedUnitCount(), 2);
        scene->groupSelection();
        QCOMPARE(scene->toDocument().groups.size(), 2);

        select({"c"});
        QVERIFY(node("a")->isSelected());  // whole outer group
        scene->ungroupSelection();
        QCOMPARE(node("a")->group(), inner);
        QVERIFY(node("c")->group().isEmpty());
        QCOMPARE(scene->toDocument().groups.size(), 1);
    }

    void groupingSurvivesSaveLoad()
    {
        select({"a", "d"});
        scene->groupSelection();
        const Document saved = scene->toDocument();
        scene->loadDocument(saved);
        select({"d"});
        QVERIFY(node("a")->isSelected());
    }

    void restackToBackAndFront()
    {
        select({"d"});
        scene->restackSelection(Restack::ToBack);
        const Document doc = scene->toDocument();
        QVERIFY(docNode(doc, "d")->z < docNode(doc, "a")->z);
        QVERIFY(docNode(doc, "d")->z > 0);  // still above links
        scene->restackSelection(Restack::ToFront);
        const Document doc2 = scene->toDocument();
        QVERIFY(docNode(doc2, "d")->z > docNode(doc2, "c")->z);
    }

    void notesUndoAndMerge()
    {
        NodeItem *a = node("a");
        undo.push(new EditNotesCommand(a, nullptr, {{"cfg", "h"}}, false));
        undo.push(new EditNotesCommand(a, nullptr, {{"cfg", "ho"}}, true));
        undo.push(new EditNotesCommand(a, nullptr, {{"cfg", "host"}}, true));
        QCOMPARE(undo.count(), 2);  // typing merged
        QCOMPARE(a->notes().value(0).body, QString("host"));
        undo.undo();
        QCOMPARE(a->notes().value(0).body, QString("h"));
        undo.undo();
        QVERIFY(a->notes().isEmpty());
        undo.redo();
        undo.redo();
        QCOMPARE(scene->toDocument().nodes.size(), 4);
        QCOMPARE(docNode(scene->toDocument(), "a")->notes.value(0).body, QString("host"));
    }

    void mouse(QEvent::Type type, const QPointF &pos, Qt::KeyboardModifiers mods = {})
    {
        QGraphicsSceneMouseEvent e(type);
        e.setScenePos(pos);
        e.setButton(type == QEvent::GraphicsSceneMouseMove ? Qt::NoButton : Qt::LeftButton);
        e.setButtons(type == QEvent::GraphicsSceneMouseRelease ? Qt::NoButton : Qt::LeftButton);
        e.setModifiers(mods);
        QApplication::sendEvent(scene, &e);
    }

    void resizeWithHandle()
    {
        select({"a"});  // a: 0,0 64x64
        const QRectF r0 = node("a")->bodySceneRect();
        // Bottom-right handle sits 3 px outside the body; drag it 36 px out.
        const QPointF h = r0.bottomRight() + QPointF(3, 3);
        mouse(QEvent::GraphicsSceneMousePress, h);
        mouse(QEvent::GraphicsSceneMouseMove, h + QPointF(36, 36));
        mouse(QEvent::GraphicsSceneMouseRelease, h + QPointF(36, 36));
        QCOMPARE(node("a")->size(), QSizeF(100, 100));
        QCOMPARE(node("a")->pos(), QPointF(0, 0));   // top-left anchored
        undo.undo();
        QCOMPARE(node("a")->size(), QSizeF(64, 64));
    }

    void rotateHandleSnapsTo15()
    {
        select({"a"});
        const QRectF r0 = node("a")->bodySceneRect();
        const QPointF c = r0.center();
        mouse(QEvent::GraphicsSceneMousePress, QPointF(c.x(), r0.top() - 25));
        mouse(QEvent::GraphicsSceneMouseMove, c + QPointF(100, 3));  // ~ east = 90 deg
        mouse(QEvent::GraphicsSceneMouseRelease, c + QPointF(100, 3));
        QCOMPARE(node("a")->rotation(), 90.0);
    }

    void rotateSwapsVisualBox()
    {
        select({"b"});  // 80x40
        const QPointF c = node("b")->bodySceneRect().center();
        scene->rotateSelection(90);
        const QRectF r = node("b")->bodySceneRect();
        QVERIFY(qFuzzyCompare(r.width(), 40.0));
        QVERIFY(qFuzzyCompare(r.height(), 80.0));
        QCOMPARE(r.center(), c);
        scene->flipSelection(Qt::Horizontal);
        QCOMPARE(node("b")->rotation(), 270.0);
        QVERIFY(node("b")->data().flipH);
    }

    void sameSizeUsesPrimary()
    {
        select({"a", "b"});
        // No click happened: the reference is the first selected node.
        scene->matchSizeSelection(DiagramScene::MatchSize::Both);
        QCOMPARE(node("a")->size(), node("b")->size());
    }

    void lockedShapesDoNotMove()
    {
        select({"b"});
        scene->setSelectionLocked(true);
        QVERIFY(node("b")->isLocked());
        select({"a", "b", "c"});
        scene->alignSelection(Align::Left);
        QCOMPARE(node("b")->pos(), QPointF(100, 50));
        QCOMPARE(node("c")->pos().x(), 0.0);
        const Document d = scene->toDocument();
        QVERIFY(docNode(d, "b")->locked);
    }

    void copyPasteRemapsEverything()
    {
        Document d = scene->toDocument();
        d.links = {Link{"l1", "a", 0, "b", 1, "uplink", {}}};
        d.nodes[0].notes = {{"cfg", "x"}};
        scene->loadDocument(d);
        select({"a", "b"});
        scene->groupSelection();
        const QByteArray frag = scene->selectionFragment();
        QVERIFY(!frag.isEmpty());
        scene->pasteFragment(frag, QPointF(20, 20));
        const Document after = scene->toDocument();
        QCOMPARE(after.nodes.size(), 6);
        QCOMPARE(after.links.size(), 2);
        QCOMPARE(after.groups.size(), 2);
        // The pasted copies are selected, have fresh ids and keep their notes.
        const QList<NodeItem *> sel = scene->selectedNodes();
        QCOMPARE(sel.size(), 2);
        for (NodeItem *n : sel)
            QVERIFY(n->id() != "a" && n->id() != "b");
        undo.undo();
        QCOMPARE(scene->toDocument().nodes.size(), 4);
    }

    void guidesAddUndoAndSave()
    {
        scene->addGuide(Qt::Vertical, 203);
        QCOMPARE(scene->guides().size(), 1);
        QCOMPARE(scene->guides().first().pos, 200.0);  // snapped to grid
        const Document d = scene->toDocument();
        QCOMPARE(d.guides.size(), 1);
        undo.undo();
        QVERIFY(scene->guides().isEmpty());
        scene->loadDocument(d);
        QCOMPARE(scene->guides().size(), 1);
    }

    void dragSnapsToOtherShapes()
    {
        // Drag d so its left edge lands 3 px from b's left edge (100): it snaps.
        select({"d"});
        const QPointF grab = node("d")->bodySceneRect().center();
        const QPointF target = grab + QPointF(100 + 3 - 400, 200);
        mouse(QEvent::GraphicsSceneMousePress, grab);
        mouse(QEvent::GraphicsSceneMouseMove, target);
        mouse(QEvent::GraphicsSceneMouseRelease, target);
        QCOMPARE(node("d")->pos().x(), 100.0);
    }

    LinkItem *firstLink() const
    {
        for (QGraphicsItem *it : scene->items())
            if (it->type() == LinkItem::Type)
                return static_cast<LinkItem *>(it);
        return nullptr;
    }

    void linkRoutesAroundShape()
    {
        // a (0,0) -> d (400,10); put c right in between on the same row.
        Document doc = scene->toDocument();
        for (Node &n : doc.nodes)
            if (n.id == "c") n.pos = {180, 0};
            else if (n.id == "b") n.pos = {180, 300};
        doc.links = {Link{"l1", "a", 1, "d", 3, "", {}}};
        scene->loadDocument(doc);
        LinkItem *l = firstLink();
        const QRectF wall = node("c")->bodySceneRect();
        const QList<QPointF> pts = l->points();
        for (int i = 1; i < pts.size(); ++i)
            QVERIFY(!QRectF(pts[i - 1], pts[i]).normalized().adjusted(-0.1, -0.1, 0.1, 0.1).intersects(wall));
    }

    void slideSegmentAndReconnect()
    {
        Document doc = scene->toDocument();
        doc.links = {Link{"l1", "a", 2, "d", 2, "", {}}};  // bottom to bottom: U shape
        scene->loadDocument(doc);
        LinkItem *l = firstLink();
        scene->clearSelection();
        l->setSelected(true);
        const QList<QPointF> pts = l->points();
        QVERIFY(pts.size() >= 4);
        // Drag the middle run down by 60.
        const int seg = int(pts.size()) / 2 - 1;
        const QPointF mid = (pts[seg] + pts[seg + 1]) / 2;
        mouse(QEvent::GraphicsSceneMousePress, mid);
        mouse(QEvent::GraphicsSceneMouseMove, mid + QPointF(0, 60));
        mouse(QEvent::GraphicsSceneMouseRelease, mid + QPointF(0, 60));
        QVERIFY(!l->data().waypoints.isEmpty());
        undo.undo();
        QVERIFY(l->data().waypoints.isEmpty());

        // Drag the "to" end onto node c.
        const QPointF end = l->points().last();
        const QPointF onC = node("c")->bodySceneRect().center();
        mouse(QEvent::GraphicsSceneMousePress, end);
        mouse(QEvent::GraphicsSceneMouseMove, onC);
        mouse(QEvent::GraphicsSceneMouseRelease, onC);
        QCOMPARE(l->data().toNode, QString("c"));
        QCOMPARE(l->toNode(), node("c"));
        QVERIFY(node("c")->links().contains(l));
        QVERIFY(!node("d")->links().contains(l));
        undo.undo();
        QCOMPARE(l->toNode(), node("d"));
        QVERIFY(node("d")->links().contains(l));
    }

    // Bottom connection points sit below the device's name: dropping a link end
    // on the dot, just outside it, or on the bottom edge must glue to it.
    void linkEndsGlueToEveryPort_data()
    {
        QTest::addColumn<int>("port");
        QTest::addColumn<QPointF>("offset");
        QTest::addColumn<bool>("onBody");   // offset from the body's edge, not from the dot
        const char *names[] = {"top", "right", "bottom", "left"};
        const QPointF out[] = {{0, -1}, {1, 0}, {0, 1}, {-1, 0}};
        for (int i = 0; i < 4; ++i) {
            QTest::addRow("%s, on the dot", names[i]) << i << QPointF() << false;
            QTest::addRow("%s, just outside", names[i]) << i << out[i] * 3 << false;
            QTest::addRow("%s, further outside", names[i]) << i << out[i] * 9 << false;
            QTest::addRow("%s, just inside", names[i]) << i << out[i] * -3 << false;
            QTest::addRow("%s, edge of the body", names[i]) << i << out[i] * -1 << true;
        }
    }
    void linkEndsGlueToEveryPort()
    {
        QFETCH(int, port);
        QFETCH(QPointF, offset);
        QFETCH(bool, onBody);
        Document doc;
        Node a; a.id = "a"; a.stencilId = "generic/router"; a.label = "R1"; a.pos = {0, 0};
        Node b; b.id = "b"; b.stencilId = "generic/switch"; b.label = "Switch"; b.pos = {400, 0};
        Node c; c.id = "c"; c.stencilId = "generic/switch"; c.label = "Core"; c.pos = {400, 400};
        Link l; l.id = "l"; l.fromNode = "a"; l.toNode = "b"; l.toPort = (port + 1) % 4;
        doc.nodes << a << b << c;
        doc.links << l;
        scene->loadDocument(doc);
        auto send = [&](QEvent::Type type, const QPointF &p) {
            QGraphicsSceneMouseEvent e(type);
            e.setScenePos(p);
            e.setButton(type == QEvent::GraphicsSceneMouseMove ? Qt::NoButton : Qt::LeftButton);
            e.setButtons(type == QEvent::GraphicsSceneMouseRelease ? Qt::NoButton : Qt::LeftButton);
            QApplication::sendEvent(scene, &e);
        };
        auto target = [&](const QString &id) {
            const NodeItem *n = node(id);
            QPointF p = n->portScenePos(port);
            if (onBody) {
                const QRectF r = n->bodySceneRect();
                const QPointF edge[] = {{r.center().x(), r.top()}, {r.right(), r.center().y()},
                                        {r.center().x(), r.bottom()}, {r.left(), r.center().y()}};
                p = edge[port];
            }
            return p + offset;
        };
        auto drag = [&](const QPointF &from, const QPointF &to) {
            send(QEvent::GraphicsSceneMousePress, from);
            send(QEvent::GraphicsSceneMouseMove, to);
            send(QEvent::GraphicsSceneMouseRelease, to);
        };
        // Move the end to another port of the same device, then to another device.
        for (const QString &id : {QStringLiteral("b"), QStringLiteral("c")}) {
            LinkItem *link = scene->linkById("l");
            scene->clearSelection();
            link->setSelected(true);
            drag(link->points().last(), target(id));
            QCOMPARE(scene->linkById("l")->data().toNode, id);
            QCOMPARE(scene->linkById("l")->data().toPort, port);
        }
        // The Connect tool, starting and ending there.
        scene->setMode(DiagramScene::Mode::Connect);
        drag(target("b"), target("c"));
        scene->setMode(DiagramScene::Mode::Select);
        const Document out = scene->toDocument();
        QCOMPARE(out.links.size(), 2);
        const Link made = out.links[0].id == "l" ? out.links[1] : out.links[0];
        QCOMPARE(made.fromNode, QStringLiteral("b"));
        QCOMPARE(made.fromPort, port);
        QCOMPARE(made.toNode, QStringLiteral("c"));
        QCOMPARE(made.toPort, port);
    }

    void formatLinkIsUndoable()
    {
        Document doc = scene->toDocument();
        doc.links = {Link{"l1", "a", -1, "b", -1, "", {}}};
        scene->loadDocument(doc);
        LinkItem *l = firstLink();
        Link d = l->data();
        d.style.arrowEnd = "arrow";
        d.route = "curved";
        scene->setLinksData({{l, d}}, "fmt");
        QCOMPARE(scene->toDocument().links[0].route, QString("curved"));
        undo.undo();
        QCOMPARE(scene->toDocument().links[0].route, QString("orthogonal"));
    }

    void containerCarriesMembers()
    {
        select({"a", "b"});
        scene->addContainerAroundSelection();
        QCOMPARE(scene->selectedAnnotations().size(), 1);
        AnnotationItem *c = scene->selectedAnnotations().first();
        QVERIFY(c->isContainer());
        QVERIFY(c->boxSceneRect().contains(node("a")->bodySceneRect()));
        QVERIFY(c->zValue() < node("a")->zValue());

        // Drag the container by its title band: a and b move along, c does not.
        const QPointF grab = c->boxSceneRect().topLeft() + QPointF(30, 6);
        const QPointF a0 = node("a")->pos(), c0 = node("c")->pos(), k0 = c->pos();
        mouse(QEvent::GraphicsSceneMousePress, grab);
        mouse(QEvent::GraphicsSceneMouseMove, grab + QPointF(100, 0));
        mouse(QEvent::GraphicsSceneMouseRelease, grab + QPointF(100, 0));
        // Members move by exactly the container's (grid-snapped) offset.
        QCOMPARE(c->pos().x() - k0.x(), 100.0);
        QCOMPARE(node("a")->pos(), a0 + (c->pos() - k0));
        QCOMPARE(node("c")->pos(), c0);
        undo.undo();
        QCOMPARE(node("a")->pos(), a0);

        // Nudging the container also carries its members.
        scene->clearSelection();
        c->setSelected(true);
        scene->nudgeSelection({0, 10});
        QCOMPARE(node("a")->pos(), a0 + QPointF(0, 10));
    }

    void calloutFollowsNote()
    {
        undo.push(new EditNotesCommand(node("a"), nullptr, {{"cfg", "hostname A"}}, false));
        select({"a"});
        scene->addCalloutForNote(0);
        const Document d = scene->toDocument();
        QCOMPARE(d.annotations.size(), 1);
        QCOMPARE(d.annotations[0].kind, QString("callout"));
        QCOMPARE(d.annotations[0].target, QString("a"));
        QCOMPARE(d.annotations[0].noteIndex, 0);
        // Leader line reaches the device: bounding rect grows toward it.
        AnnotationItem *c = scene->selectedAnnotations().first();
        QVERIFY(c->sceneBoundingRect().intersects(node("a")->bodySceneRect().adjusted(-2, -2, 2, 2)));
        // Copy device + callout together: the copy points to the copied device.
        node("a")->setSelected(true);
        scene->pasteFragment(scene->selectionFragment(), {50, 50});
        const Document d2 = scene->toDocument();
        QCOMPARE(d2.annotations.size(), 2);
        QVERIFY(d2.annotations[0].target != d2.annotations[1].target);
    }

    void textStyleAndFormatPainter()
    {
        AnnotationItem *t = scene->addAnnotation("text", {500, 500}, "Hello");
        scene->editTextStyle([](ShapeStyle &s) { s.bold = true; s.fontSize = 14; }, "fmt");
        QVERIFY(t->data().style.bold);
        scene->copyFormat();
        select({"a", "b"});
        scene->pasteFormat();
        QVERIFY(node("a")->data().labelStyle.bold);
        QCOMPARE(node("b")->data().labelStyle.fontSize, 14.0);
        undo.undo();
        QVERIFY(!node("a")->data().labelStyle.bold);
    }

    void themeRecoloursEverything()
    {
        Document doc = scene->toDocument();
        doc.links = {Link{"l1", "a", -1, "b", -1, "", {}}};
        scene->loadDocument(doc);
        scene->applyTheme(DiagramScene::themes().at(1));
        QCOMPARE(firstLink()->data().style.color, DiagramScene::themes().at(1).link);
        undo.undo();
        QCOMPARE(firstLink()->data().style.color, LineStyle().color);
    }

    void annotationsSaveAndDelete()
    {
        scene->addAnnotation("text", {10, 10}, "x");
        Document d = scene->toDocument();
        QCOMPARE(d.annotations.size(), 1);
        scene->loadDocument(d);
        QCOMPARE(scene->toDocument().annotations[0].text, QString("x"));
        scene->clearSelection();
        for (QGraphicsItem *it : scene->items())
            if (it->type() == AnnotationItem::Type) it->setSelected(true);
        scene->deleteSelection();
        QVERIFY(scene->toDocument().annotations.isEmpty());
        undo.undo();
        QCOMPARE(scene->toDocument().annotations.size(), 1);
    }

    void layersHideLockAndUndo()
    {
        Document d = scene->toDocument();
        d.layers = {Layer{"L1", "Servers"}};
        d.links = {Link{"l1", "a", -1, "b", -1, {}}};
        scene->loadDocument(d);
        select({"a"});
        scene->assignSelectionToLayer("L1");
        QCOMPARE(node("a")->data().layer, QString("L1"));
        QCOMPARE(scene->toDocument().nodes[0].layer.isEmpty() ? QString() : QString("ok"), QString("ok"));

        QList<Layer> ls = scene->layers();
        ls[0].visible = false;
        scene->setLayers(ls);
        QVERIFY(!node("a")->isVisible());
        QVERIFY(node("b")->isVisible());
        LinkItem *link = nullptr;
        for (QGraphicsItem *it : scene->items())
            if (it->type() == LinkItem::Type) link = static_cast<LinkItem *>(it);
        QVERIFY(link && !link->isVisible());   // its device is hidden

        ls[0].visible = true;
        ls[0].locked = true;
        scene->setLayers(ls);
        QVERIFY(node("a")->isVisible());
        QVERIFY(!(node("a")->flags() & QGraphicsItem::ItemIsSelectable));

        undo.undo();   // back to hidden
        QVERIFY(!node("a")->isVisible());
        undo.undo();   // back to shown
        undo.undo();   // assignment undone
        QVERIFY(node("a")->data().layer.isEmpty());

        // Deleting a layer returns its shapes to "no layer", undoably.
        undo.redo();
        scene->setLayers({});
        QVERIFY(node("a")->data().layer.isEmpty());
        undo.undo();
        QCOMPARE(node("a")->data().layer, QString("L1"));
    }

    void nonPrintableLayerHiddenInPrint()
    {
        Document d = scene->toDocument();
        d.layers = {Layer{"L1", "Notes", true, false, false}};
        d.nodes[0].layer = "L1";
        scene->loadDocument(d);
        QVERIFY(node("a")->isVisible());
        scene->setPrintMode(true);
        QVERIFY(!node("a")->isVisible());
        scene->setPrintMode(false);
        QVERIFY(node("a")->isVisible());
    }

    void activeLayerAppliesToNewShapes()
    {
        Document d = scene->toDocument();
        d.layers = {Layer{"L1", "WAN"}};
        scene->loadDocument(d);
        scene->setActiveLayer("L1");
        AnnotationItem *t = scene->addAnnotation("text", QPointF(300, 300));
        QCOMPARE(t->data().layer, QString("L1"));
    }

    void pageReferenceAndRender()
    {
        scene->pageNameResolver = [](const QString &id) { return id == "p2" ? QString("Branch") : QString(); };
        AnnotationItem *ref = scene->addPageReference("p2", QPointF(200, 300));
        QCOMPARE(ref->data().kind, QString("pageref"));
        QCOMPARE(ref->data().target, QString("p2"));
        QSignalSpy spy(scene, &DiagramScene::pageLinkActivated);
        QGraphicsSceneMouseEvent dbl(QEvent::GraphicsSceneMouseDoubleClick);
        dbl.setScenePos(ref->sceneBoundingRect().center());
        dbl.setButton(Qt::LeftButton);
        dbl.setButtons(Qt::LeftButton);
        QApplication::sendEvent(scene, &dbl);
        QCOMPARE(spy.count(), 1);
        QCOMPARE(spy.at(0).at(0).toString(), QString("p2"));

        // "Fit" prints the content; a paper size prints the sheet.
        QRectF fit = scene->printRect();
        QVERIFY(fit.contains(node("d")->sceneBoundingRect()));
        Document info = scene->pageInfo();
        info.setup.paper = "A4";
        info.setup.landscape = true;
        scene->setPageInfo(info);
        QCOMPARE(scene->printRect().size(), info.setup.size());
        QVERIFY(scene->printRect().width() > scene->printRect().height());

        QImage img(400, 300, QImage::Format_ARGB32);
        img.fill(Qt::white);
        QPainter p(&img);
        scene->renderPage(&p, QRectF(img.rect()));
        p.end();
        bool drawn = false;
        for (int y = 0; y < img.height() && !drawn; ++y)
            for (int x = 0; x < img.width() && !drawn; ++x)
                drawn = img.pixel(x, y) != qRgb(255, 255, 255);
        QVERIFY(drawn);
    }

    void backgroundPageShowsThrough()
    {
        QUndoStack bgUndo;
        DiagramScene bg(&bgUndo);
        Document b;
        b.isBackground = true;
        b.nodes = {Node{"logo", "x/y", "Logo", {600, 600}, {64, 64}, {}}};
        bg.loadDocument(b);
        scene->setBackgroundScene(&bg);
        QVERIFY(scene->printRect().contains(QPointF(630, 630)));   // fit includes the background
        scene->setBackgroundScene(scene);                       // never itself
        QVERIFY(scene->backgroundScene() == nullptr);
    }

    void autoLayoutIsUndoable()
    {
        Document d = scene->toDocument();
        d.nodes[0].stencilId = "generic/cloud";
        d.nodes[1].stencilId = "generic/firewall";
        d.links = {Link{"l1", "a", -1, "b", -1, {}}, Link{"l2", "b", -1, "c", -1, {}}, Link{"l3", "b", -1, "d", -1, {}}};
        scene->loadDocument(d);
        const QPointF before = node("c")->pos();
        scene->autoLayout(false);
        QVERIFY(node("a")->pos().y() < node("b")->pos().y());
        QVERIFY(node("b")->pos().y() < node("c")->pos().y());
        QCOMPARE(node("c")->pos().y(), node("d")->pos().y());
        undo.undo();
        QCOMPARE(node("c")->pos(), before);
    }

    void arrangeLabelsSeparatesAndUndoes()
    {
        // Two links along the same route with long labels: both start in the middle.
        Document d = scene->toDocument();
        for (Node &n : d.nodes)
            if (n.id == "c" || n.id == "b") n.pos = {180, 400};
        Link l1{"l1", "a", 1, "d", 3, "ACCESS VLAN 60 (DMZ) - first", {}};
        Link l2{"l2", "a", 1, "d", 3, "TRUNK LACP 2x10G: 10,20,30,40,50", {}};
        l1.properties.insert("fromIf", "Gi1/0/43");
        l2.properties.insert("fromIf", "Gi1/0/48");
        d.links = {l1, l2};
        scene->loadDocument(d);
        undo.clear();
        LinkItem *a = scene->linkById("l1"), *b = scene->linkById("l2");
        QVERIFY(a->labelSceneRect().intersects(b->labelSceneRect()));
        QVERIFY(a->ifLabelSceneRect(true).intersects(b->ifLabelSceneRect(true)));
        // The label box fits the whole text (it used to be cut at 160 units).
        QVERIFY(b->labelSceneRect().width() > QFontMetricsF(LinkItem::labelFont()).horizontalAdvance(l2.label));

        QCOMPARE(scene->arrangeLabels(), 2);
        QVERIFY(!a->labelSceneRect().intersects(b->labelSceneRect()));
        QVERIFY(!a->ifLabelSceneRect(true).intersects(b->ifLabelSceneRect(true)));
        // (Distance from the devices depends on the font sizes, which differ
        // between platforms; test_labels checks obstacles with fixed sizes.)
        QCOMPARE(undo.count(), 1);
        QCOMPARE(scene->arrangeLabels(), 0);   // nothing left to improve
        QCOMPARE(undo.count(), 1);

        // Saved and loaded as they are.
        const Document saved = Document::fromJson(scene->toDocument().toJson());
        QUndoStack otherUndo;
        DiagramScene other(&otherUndo);
        other.loadDocument(saved);
        QCOMPARE(other.linkById("l2")->labelSceneRect(), b->labelSceneRect());
        QCOMPARE(other.linkById("l1")->ifLabelSceneRect(true), a->ifLabelSceneRect(true));

        undo.undo();
        QVERIFY(a->labelSceneRect().intersects(b->labelSceneRect()));

        // Only the given links move.
        const QRectF fixed = a->labelSceneRect(), was = b->labelSceneRect();
        QCOMPARE(scene->arrangeLabels({"l2"}), 1);
        QCOMPARE(a->labelSceneRect(), fixed);
        QVERIFY(b->labelSceneRect() != was);
    }

    // Two devices closer than their interface names: the names leave the line
    // instead of ending under the icons.
    void arrangeLabelsBetweenCloseDevices_data()
    {
        // Fonts differ between platforms: the texts can be much wider.
        QTest::addColumn<qreal>("points");
        for (qreal points : {6.0, 8.0, 9.0, 10.0, 12.0, 15.0})
            QTest::addRow("%g pt", points) << points;
    }

    void arrangeLabelsBetweenCloseDevices()
    {
        QFETCH(qreal, points);
        const QFont before = QApplication::font();
        const auto restore = qScopeGuard([before] { QApplication::setFont(before); });
        QFont font = before;
        font.setPointSizeF(points);
        QApplication::setFont(font);
        for (qreal gap : {15.0, 40.0}) {
            for (bool vertical : {false, true}) {
                Document doc;
                Node a; a.id = "a"; a.stencilId = "generic/switch"; a.label = "A";
                Node b = a; b.id = "b"; b.label = "B";
                b.pos = vertical ? QPointF(0, a.size.height() + 20 + gap) : QPointF(a.size.width() + gap, 0);
                Link l{"l", "a", -1, "b", -1, "TRUNK", {}};
                l.properties.insert("fromIf", "GigabitEthernet1/0/1");
                l.properties.insert("toIf", "GigabitEthernet1/0/24");
                doc.nodes << a << b;
                doc.links << l;
                scene->loadDocument(doc);
                scene->arrangeLabels();   // small texts may already fit
                LinkItem *it = scene->linkById("l");
                const QList<QRectF> texts{it->labelSceneRect(), it->ifLabelSceneRect(true), it->ifLabelSceneRect(false)};
                for (int i = 0; i < texts.size(); ++i) {
                    for (const char *id : {"a", "b"}) {
                        QVERIFY(!texts[i].intersects(node(id)->bodySceneRect()));
                        QVERIFY(!texts[i].intersects(node(id)->labelSceneRect()));
                    }
                    for (int j = i + 1; j < texts.size(); ++j)
                        QVERIFY(!texts[i].intersects(texts[j]));
                }
                // Each interface name is nearer to its own device.
                auto distance = [&](const QRectF &text, const char *id) {
                    const QRectF r = node(id)->bodySceneRect().united(node(id)->labelSceneRect());
                    const QPointF p = text.center();
                    return QLineF(p, {qBound(r.left(), p.x(), r.right()), qBound(r.top(), p.y(), r.bottom())}).length();
                };
                QVERIFY(distance(texts[1], "a") <= distance(texts[1], "b"));
                QVERIFY(distance(texts[2], "b") <= distance(texts[2], "a"));
                // The new positions survive the file.
                QUndoStack otherUndo;
                DiagramScene other(&otherUndo);
                other.loadDocument(Document::fromJson(scene->toDocument().toJson()));
                QCOMPARE(other.linkById("l")->labelSceneRect(), texts[0]);
                QCOMPARE(other.linkById("l")->ifLabelSceneRect(true), texts[1]);
                QCOMPARE(other.linkById("l")->ifLabelSceneRect(false), texts[2]);
            }
        }
    }

    void distributeVertically()
    {
        select({"a", "b", "c"});
        scene->distributeSelection(Distribute::Vertical);
        const QRectF ra = node("a")->bodySceneRect(), rb = node("b")->bodySceneRect(),
                     rc = node("c")->bodySceneRect();
        QVERIFY(qFuzzyCompare(rb.top() - ra.bottom(), rc.top() - rb.bottom()));
    }

    // R-003: undoing a node while dragging a Connect rubber-band from it must
    // cancel the interaction instead of dereferencing freed memory on release.
    void undoDuringConnectDragSafe()
    {
        NodeItem *added = scene->addNodeFromStencil("x/y", QPointF(600, 100));
        QVERIFY(added);
        const QPointF fromPos = added->sceneBoundingRect().center();
        const QPointF toPos = node("a")->sceneBoundingRect().center();

        scene->setMode(DiagramScene::Mode::Connect);
        auto sendMouse = [&](QEvent::Type type, const QPointF &p) {
            QGraphicsSceneMouseEvent e(type);
            e.setScenePos(p);
            e.setButton(Qt::LeftButton);
            e.setButtons(type == QEvent::GraphicsSceneMouseRelease ? Qt::NoButton : Qt::LeftButton);
            QApplication::sendEvent(scene, &e);
        };
        sendMouse(QEvent::GraphicsSceneMousePress, fromPos);
        sendMouse(QEvent::GraphicsSceneMouseMove, (fromPos + toPos) / 2);
        undo.undo();   // removes `added`; redo stack owns it until next push
        sendMouse(QEvent::GraphicsSceneMouseMove, toPos);
        sendMouse(QEvent::GraphicsSceneMouseRelease, toPos);
        QCOMPARE(scene->toDocument().links.size(), 0);
    }

    // R-020: an assistant changes the page while the user drags.
    void dragSurvivesAiChangeElsewhere()
    {
        const QPointF p = node("a")->bodySceneRect().center();
        mouse(QEvent::GraphicsSceneMousePress, p);
        node("a")->setSelected(true);
        mouse(QEvent::GraphicsSceneMouseMove, p + QPointF(50, 50));
        Document t = scene->toDocument();
        for (Node &n : t.nodes)
            if (n.id == "d") n.label = "renamed";
        scene->applyDocument(t, "AI");
        mouse(QEvent::GraphicsSceneMouseMove, p + QPointF(100, 100));
        mouse(QEvent::GraphicsSceneMouseRelease, p + QPointF(100, 100));
        QVERIFY(node("a")->pos() != QPointF(0, 0));
        QCOMPARE(undo.count(), 2);   // the AI change, then the move
        undo.undo();
        QCOMPARE(node("a")->pos(), QPointF(0, 0));
        QCOMPARE(node("d")->data().label, QString("renamed"));
    }

    void dragEndsWhenAiMovesTheSameItem()
    {
        const QPointF p = node("a")->bodySceneRect().center();
        mouse(QEvent::GraphicsSceneMousePress, p);
        mouse(QEvent::GraphicsSceneMouseMove, p + QPointF(50, 50));
        const QPointF half = node("a")->pos();
        QVERIFY(half != QPointF(0, 0));
        Document t = scene->toDocument();
        for (Node &n : t.nodes)
            if (n.id == "a") n.pos = {700, 700};
        scene->applyDocument(t, "AI");
        mouse(QEvent::GraphicsSceneMouseMove, p + QPointF(100, 100));
        mouse(QEvent::GraphicsSceneMouseRelease, p + QPointF(100, 100));
        QCOMPARE(node("a")->pos(), QPointF(700, 700));
        undo.undo();
        QCOMPARE(node("a")->pos(), half);
        undo.undo();
        QCOMPARE(node("a")->pos(), QPointF(0, 0));
        QVERIFY(!undo.canUndo());
    }

    void dragOfItemRemovedByAi()
    {
        const QPointF p = node("a")->bodySceneRect().center();
        mouse(QEvent::GraphicsSceneMousePress, p);
        mouse(QEvent::GraphicsSceneMouseMove, p + QPointF(50, 50));
        Document t = scene->toDocument();
        t.nodes.removeIf([](const Node &n) { return n.id == "a"; });
        scene->applyDocument(t, "AI");
        mouse(QEvent::GraphicsSceneMouseMove, p + QPointF(100, 100));
        mouse(QEvent::GraphicsSceneMouseRelease, p + QPointF(100, 100));
        QVERIFY(!node("a"));
        while (undo.canUndo()) undo.undo();
        QCOMPARE(node("a")->pos(), QPointF(0, 0));
    }

    void resizeSurvivesAiChangeElsewhere()
    {
        select({"a"});
        const QPointF h = node("a")->bodySceneRect().bottomRight() + QPointF(3, 3);
        mouse(QEvent::GraphicsSceneMousePress, h);
        mouse(QEvent::GraphicsSceneMouseMove, h + QPointF(16, 16));
        Document t = scene->toDocument();
        for (Node &n : t.nodes)
            if (n.id == "d") n.label = "renamed";
        scene->applyDocument(t, "AI");
        mouse(QEvent::GraphicsSceneMouseMove, h + QPointF(36, 36));
        mouse(QEvent::GraphicsSceneMouseRelease, h + QPointF(36, 36));
        QCOMPARE(node("a")->size(), QSizeF(100, 100));
        undo.undo();
        QCOMPARE(node("a")->size(), QSizeF(64, 64));
    }

    // Changing tool in the middle of a drag keeps the move, undoable.
    void modeChangeDuringDragIsUndoable()
    {
        const QPointF p = node("a")->bodySceneRect().center();
        mouse(QEvent::GraphicsSceneMousePress, p);
        mouse(QEvent::GraphicsSceneMouseMove, p + QPointF(50, 50));
        const QPointF half = node("a")->pos();
        scene->setMode(DiagramScene::Mode::Connect);
        mouse(QEvent::GraphicsSceneMouseMove, p + QPointF(100, 100));
        mouse(QEvent::GraphicsSceneMouseRelease, p + QPointF(100, 100));
        QCOMPARE(node("a")->pos(), half);
        undo.undo();
        QCOMPARE(node("a")->pos(), QPointF(0, 0));
    }

    // Ctrl+Z that removes one of the dragged items puts the others back.
    void undoDuringMoveLeavesNothingBehind()
    {
        NodeItem *added = scene->addNodeFromStencil("x/y", QPointF(600, 100));
        added->setSelected(true);
        node("a")->setSelected(true);
        const QPointF p = node("a")->bodySceneRect().center();
        mouse(QEvent::GraphicsSceneMousePress, p);
        mouse(QEvent::GraphicsSceneMouseMove, p + QPointF(50, 50));
        QVERIFY(node("a")->pos() != QPointF(0, 0));
        undo.undo();
        mouse(QEvent::GraphicsSceneMouseMove, p + QPointF(100, 100));
        mouse(QEvent::GraphicsSceneMouseRelease, p + QPointF(100, 100));
        QCOMPARE(node("a")->pos(), QPointF(0, 0));
        QVERIFY(undo.canRedo());
    }

    // R-012: LinkItem note tooltips must HTML-escape untrusted titles.
    void linkTooltipEscapesHtml()
    {
        Document d = scene->toDocument();
        Link l{"l1", "a", -1, "b", -1, {}};
        l.notes << Note{QStringLiteral("<img src=\"\\\\evil\\share\\x.png\">"), QStringLiteral("body")};
        d.links << l;
        scene->loadDocument(d);
        LinkItem *item = scene->linkById("l1");
        QVERIFY(item);
        QVERIFY(!item->toolTip().contains("<img"));
        QVERIFY(item->toolTip().contains("&lt;img"));
        item->setNotes({Note{"R&D uplink", "x"}});
        QVERIFY(Qt::mightBeRichText(item->toolTip()));   // or the user reads "R&amp;D"
    }

    // R-016: drawing the grid far from the origin must end.
    void gridFarAway()
    {
        QImage img(200, 200, QImage::Format_ARGB32);
        for (const qreal at : {1e6, 1e12, 1e18}) {
            QPainter p(&img);
            scene->render(&p, QRectF(img.rect()), QRectF(at, at, 400, 400));
        }
    }

    // Guides are endless lines: they are not part of what is on the page.
    void contentWithoutGuides()
    {
        Document d = scene->toDocument();
        d.guides = {Guide{"g", Qt::Vertical, 50}};
        scene->loadDocument(d);
        const QRectF r = scene->contentRect();
        QVERIFY(r.contains(node("a")->bodySceneRect()) && r.contains(node("d")->bodySceneRect()));
        QVERIFY(r.height() < 2000);
    }

    void viewComesBackFromTheZoomLimits()
    {
        DiagramView view(scene);
        view.resize(400, 300);
        view.scale(0.05, 0.05);   // further out than the buttons go
        view.zoomBy(1.25);
        QVERIFY(view.transform().m11() > 0.06);
        view.zoomBy(0.5);
        QVERIFY(view.transform().m11() > 0.06);   // but not further out
    }

    // What an assistant changes of a drawn shape arrives whole.
    void applyDocumentKeepsEveryField()
    {
        Document d = scene->toDocument();
        Annotation a;
        a.id = "s1";
        a.kind = "shape";
        a.shape = "rect";
        d.annotations = {a};
        scene->loadDocument(d);
        d = scene->toDocument();
        d.annotations[0].shape = "ellipse";
        d.annotations[0].rotation = 90;
        d.annotations[0].locked = true;
        scene->applyDocument(d, "AI");
        const Annotation now = scene->toDocument().annotations.value(0);
        QCOMPARE(now.shape, QString("ellipse"));
        QCOMPARE(now.rotation, 90);
        QVERIFY(now.locked);
        undo.undo();
        QCOMPARE(scene->toDocument().annotations.value(0).shape, QString("rect"));
    }

    void pasteForgetsForeignLayersAndUndoesGroups()
    {
        Document d = scene->toDocument();
        d.layers = {Layer{"phys", "Physical"}};
        d.nodes[0].layer = d.nodes[1].layer = "phys";
        d.links = {Link{"l1", "a", 0, "b", 1, "uplink", {}}};
        d.links[0].layer = "phys";
        Annotation a;
        a.id = "t";
        a.text = "note";
        a.layer = "phys";
        d.annotations = {a};
        scene->loadDocument(d);
        select({"a", "b"});
        scene->groupSelection();
        for (QGraphicsItem *it : scene->items())
            if (it->type() == AnnotationItem::Type) it->setSelected(true);
        const QByteArray frag = scene->selectionFragment();

        QUndoStack otherUndo;
        DiagramScene other(&otherUndo);
        other.loadDocument(Document());
        other.pasteFragment(frag, QPointF());
        const Document got = other.toDocument();
        QCOMPARE(got.nodes.size(), 2);
        QCOMPARE(got.annotations.size(), 1);
        QCOMPARE(got.groups.size(), 1);
        for (const Node &n : got.nodes) QVERIFY(n.layer.isEmpty());
        for (const Link &l : got.links) QVERIFY(l.layer.isEmpty());
        QVERIFY(got.annotations[0].layer.isEmpty());
        QCOMPARE(otherUndo.count(), 1);
        otherUndo.undo();
        QVERIFY(other.toDocument().groups.isEmpty());
        otherUndo.redo();
        QCOMPARE(other.toDocument().groups.size(), 1);
    }

    void deviceLabelOnTwoLines()
    {
        const QString name = "SuperCiucciaVM", ip = "50.209";
        auto load = [&](const QString &label, qreal rotation = 0) {
            Document doc;
            Node a; a.id = "a"; a.stencilId = "generic/router"; a.label = label; a.rotation = rotation;
            doc.nodes << a;
            scene->loadDocument(doc);
            return node("a");
        };
        const QRectF single = load(name)->labelSceneRect();
        const QRectF joined = load(name + ip)->labelSceneRect();
        NodeItem *n = load(name + '\n' + ip);
        const QRectF two = n->labelSceneRect();
        const qreal spacing = QFontMetricsF(n->labelFont()).lineSpacing();
        // As wide as the longest line, one line taller.
        QCOMPARE(two.width(), single.width());
        QVERIFY(two.width() < joined.width());
        QCOMPARE(two.top(), single.top());
        QVERIFY(qAbs(two.height() - single.height() - spacing) < 0.01);
        QVERIFY(n->sceneBoundingRect().contains(two));
        // The bottom connection point stays below the whole label.
        QVERIFY(n->portScenePos(2).y() >= two.bottom());

        // Both lines are drawn, and in full: the ink reaches the second line and
        // stays inside the box.
        auto inkRows = [&](const QRectF &area) {
            QImage img(area.size().toSize() * 4, QImage::Format_RGB32);
            img.fill(Qt::white);
            QPainter p(&img);
            scene->render(&p, img.rect(), area);
            p.end();
            int rows = 0;
            for (int y = 0; y < img.height(); ++y)
                for (int x = 0; x < img.width(); ++x)
                    if (qGray(img.pixel(x, y)) < 100) { ++rows; break; }
            return rows;
        };
        scene->setPrintMode(true);   // no grid
        const QRectF second(two.left(), two.top() + spacing, two.width(), two.height() - spacing);
        QVERIFY(inkRows(second) > 0);
        QCOMPARE(inkRows(QRectF(two.left(), two.bottom() + 1, two.width(), 20)), 0);
        scene->setPrintMode(false);

        // Turned devices keep the label upright and under the icon.
        for (qreal angle : {90.0, 180.0, 45.0}) {
            NodeItem *t = load(name + '\n' + ip, angle);
            const QRectF r = t->labelSceneRect();
            QCOMPARE(r.height(), two.height());
            QVERIFY(r.top() >= t->bodySceneRect().bottom());
            QVERIFY(qAbs(r.center().x() - t->bodySceneRect().center().x()) < 0.01);
        }
    }

    // The automatic layout keeps link labels off the second line too.
    void arrangeLabelsAvoidsSecondLine()
    {
        Document doc;
        Node a; a.id = "a"; a.stencilId = "generic/switch"; a.label = "A"; a.pos = {0, 150};
        Node b; b.id = "b"; b.stencilId = "generic/switch"; b.label = "B"; b.pos = {700, 150};
        Node c; c.id = "c"; c.stencilId = "generic/router"; c.label = "Server in the middle\n10.0.0.2"; c.pos = {350, 0};
        Link l{"l", "a", 1, "b", 3, "TRUNK 10,20", {}};
        l.route = "straight";
        doc.nodes << a << b << c;
        doc.links << l;
        scene->loadDocument(doc);
        // Slide the device so that only its second line covers the link's label.
        Document d = scene->toDocument();
        const QRectF label = scene->linkById("l")->labelSceneRect();
        const QRectF name = node("c")->labelSceneRect();
        d.nodes[2].pos += QPointF(label.center().x() - name.center().x(), label.top() + 4 - name.bottom());
        scene->loadDocument(d);
        QVERIFY(scene->linkById("l")->labelSceneRect().intersects(node("c")->labelSceneRect()));
        QCOMPARE(scene->arrangeLabels(), 1);
        QVERIFY(!scene->linkById("l")->labelSceneRect().intersects(node("c")->labelSceneRect()));
    }
};

QTEST_MAIN(TestScene)
#include "test_scene.moc"
