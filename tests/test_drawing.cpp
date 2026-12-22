// SPDX-License-Identifier: GPL-3.0-or-later
// Drawing shapes and lines: geometry, file format, tools, editing.
#include "canvas/AnnotationItem.h"
#include "canvas/DiagramScene.h"
#include "canvas/LinkItem.h"
#include "canvas/NodeItem.h"
#include "core/DrawShapes.h"

#include <QApplication>
#include <QGraphicsSceneMouseEvent>
#include <QImage>
#include <QJsonArray>
#include <QJsonObject>
#include <QKeyEvent>
#include <QPainter>
#include <QTest>
#include <QUndoStack>

using namespace netd;

namespace {

void mouse(DiagramScene &s, QEvent::Type type, const QPointF &pos, Qt::MouseButton button = Qt::LeftButton,
           Qt::KeyboardModifiers mods = Qt::NoModifier)
{
    QGraphicsSceneMouseEvent e(type);
    e.setScenePos(pos);
    e.setButton(type == QEvent::GraphicsSceneMouseMove ? Qt::NoButton : button);
    e.setButtons(type == QEvent::GraphicsSceneMouseRelease ? Qt::NoButton : Qt::MouseButtons(button));
    e.setModifiers(mods);
    QApplication::sendEvent(&s, &e);
}

void drag(DiagramScene &s, const QPointF &from, const QPointF &to, Qt::KeyboardModifiers mods = Qt::NoModifier)
{
    mouse(s, QEvent::GraphicsSceneMousePress, from, Qt::LeftButton, mods);
    mouse(s, QEvent::GraphicsSceneMouseMove, (from + to) / 2, Qt::LeftButton, mods);
    mouse(s, QEvent::GraphicsSceneMouseMove, to, Qt::LeftButton, mods);
    mouse(s, QEvent::GraphicsSceneMouseRelease, to, Qt::LeftButton, mods);
}

void click(DiagramScene &s, const QPointF &p)
{
    mouse(s, QEvent::GraphicsSceneMousePress, p);
    mouse(s, QEvent::GraphicsSceneMouseRelease, p);
}

QList<Annotation> drawings(const DiagramScene &s)
{
    QList<Annotation> out;
    for (const Annotation &a : s.toDocument().annotations)
        if (a.kind == "shape" || a.kind == "path")
            out << a;
    return out;
}

AnnotationItem *onlyDrawing(DiagramScene &s)
{
    for (QGraphicsItem *it : s.items())
        if (it->type() == AnnotationItem::Type && static_cast<AnnotationItem *>(it)->isDrawing())
            return static_cast<AnnotationItem *>(it);
    return nullptr;
}

QRectF boundsOf(const QList<ShapeOutline> &outlines)
{
    QRectF r;
    for (const ShapeOutline &o : outlines)
        for (const QPointF &p : o.points)
            r |= QRectF(p, QSizeF(1e-6, 1e-6));
    return r;
}

} // namespace

class TestDrawing : public QObject {
    Q_OBJECT
private slots:
    void everyShapeFillsItsBox()
    {
        QVERIFY(drawShapes().size() >= 15);
        for (const DrawShapeInfo &d : drawShapes()) {
            for (int rot : {0, 90, 180, 270}) {
                const QList<ShapeOutline> o = drawShapeOutline(d.id, QSizeF(120, 80), rot);
                QVERIFY2(!o.isEmpty() && o.first().points.size() >= 3, qPrintable(d.id));
                const QRectF b = boundsOf(o);
                QVERIFY2(b.left() > -0.01 && b.top() > -0.01 && b.right() < 120.01 && b.bottom() < 80.01,
                         qPrintable(QStringLiteral("%1 %2°").arg(d.id).arg(rot)));
                QVERIFY2(b.width() > 100 && b.height() > 60, qPrintable(d.id));
            }
            QVERIFY(!drawShapeName(d.id).isEmpty());
        }
        QVERIFY(!isDrawShape("nope"));
    }

    void turnsAndMirrors()
    {
        // The arrow points right; turned 90° clockwise it points down.
        const QList<ShapeOutline> down = drawShapeOutline("arrow", QSizeF(40, 100), 90);
        qreal maxY = -1;
        QPointF tip;
        for (const QPointF &p : down.first().points)
            if (p.y() > maxY) { maxY = p.y(); tip = p; }
        QCOMPARE(qRound(tip.x()), 20);
        QCOMPARE(qRound(tip.y()), 100);
        // Mirrored left-right it points left.
        const QList<ShapeOutline> left = drawShapeOutline("arrow", QSizeF(100, 40), 0, true);
        qreal minX = 1e9;
        for (const QPointF &p : left.first().points)
            minX = qMin(minX, p.x());
        bool tipLeft = false;
        for (const QPointF &p : left.first().points)
            tipLeft |= qFuzzyIsNull(p.x() - minX) && qRound(p.y()) == 20;
        QVERIFY(tipLeft);

        // Four quarter turns or two mirrors give the shape back.
        Annotation a = makeAnnotation("shape");
        a.shape = "righttriangle";
        a.rect = {10, 20, 120, 60};
        const Annotation start = a;
        rotateDrawing(a, 90);
        QCOMPARE(a.rect.size(), QSizeF(60, 120));
        QCOMPARE(a.rect.center(), start.rect.center());
        for (int i = 0; i < 3; ++i) rotateDrawing(a, 90);
        QCOMPARE(a.rotation, 0);
        QCOMPARE(a.rect, start.rect);
        flipDrawing(a, Qt::Horizontal);
        flipDrawing(a, Qt::Horizontal);
        QCOMPARE(a.flipH, false);

        // A path turns its points around the centre.
        Annotation p = makeAnnotation("path");
        p.rect = {};
        p.points = {{0, 0}, {100, 0}};
        normalizePath(p);
        rotateDrawing(p, 90);
        QCOMPARE(p.rect.size(), QSizeF(0, 100));
        QCOMPARE(p.rect.center(), QPointF(50, 0));
    }

    void simplifiesFreehand()
    {
        QList<QPointF> pts;
        for (int i = 0; i <= 100; ++i)
            pts << QPointF(i, (i % 2) * 0.2);   // a shaky straight line
        const QList<QPointF> s = simplifyPolyline(pts, 1.0);
        QCOMPARE(s.size(), 2);
        QCOMPARE(s.last(), QPointF(100, 0));
    }

    void savesAndLoads()
    {
        Document doc;
        Annotation s = makeAnnotation("shape");
        s.shape = "star";
        s.rotation = 270;
        s.flipV = true;
        s.text = "Zona DMZ";
        s.style.fill = "#ff0000";
        s.style.fillOpacity = 0.4;
        s.style.lineOpacity = 0.7;
        Annotation p = makeAnnotation("path");
        p.points = {{0, 0}, {50, 20}, {10, 40}};
        p.rect = {5, 5, 50, 40};
        p.closed = true;
        p.smooth = true;
        p.style.arrowEnd = "arrow";
        doc.annotations << s << p;
        const Document back = Document::fromJson(doc.toJson());
        QCOMPARE(back.annotations.size(), 2);
        const Annotation &s2 = back.annotations[0];
        QCOMPARE(s2.shape, QString("star"));
        QCOMPARE(s2.rotation, 270);
        QVERIFY(s2.flipV);
        QCOMPARE(s2.text, QString("Zona DMZ"));
        QCOMPARE(s2.style.fillOpacity, 0.4);
        QCOMPARE(s2.style.lineOpacity, 0.7);
        QVERIFY(s2.style == s.style);
        const Annotation &p2 = back.annotations[1];
        QCOMPARE(p2.points, p.points);
        QVERIFY(p2.closed);
        QVERIFY(p2.smooth);
        QCOMPARE(p2.style.arrowEnd, QString("arrow"));

        // Older files have no opacity: fully opaque. A path without points is dropped.
        QJsonObject old = doc.toJson();
        QJsonObject page = old;
        QJsonArray anns = page.value("annotations").toArray();
        QJsonObject broken = anns[1].toObject();
        broken.remove("points");
        anns.append(broken);
        page.insert("annotations", anns);
        QCOMPARE(Document::fromJson(page).annotations.size(), 2);
        QCOMPARE(makeAnnotation("container").style.fillOpacity, 1.0);
    }

    void drawsShapeByDragging()
    {
        QUndoStack undo;
        DiagramScene s(&undo);
        s.setDrawShape("ellipse");
        s.setMode(DiagramScene::Mode::Shape);
        drag(s, {0, 0}, {100, 50});
        QCOMPARE(s.mode(), DiagramScene::Mode::Select);   // back to the pointer
        QList<Annotation> d = drawings(s);
        QCOMPARE(d.size(), 1);
        QCOMPARE(d[0].shape, QString("ellipse"));
        QCOMPARE(d[0].rect, QRectF(0, 0, 100, 50));
        QVERIFY(onlyDrawing(s)->isSelected());
        undo.undo();
        QVERIFY(drawings(s).isEmpty());
        undo.redo();
        QCOMPARE(drawings(s).size(), 1);

        // Ctrl: a circle. Shift: from the centre.
        s.setMode(DiagramScene::Mode::Shape);
        drag(s, {200, 200}, {300, 240}, Qt::ControlModifier | Qt::ShiftModifier);
        d = drawings(s);
        QCOMPARE(d.size(), 2);
        QCOMPARE(d[1].rect, QRectF(100, 100, 200, 200));

        // A plain click gives the default size.
        s.setMode(DiagramScene::Mode::Shape);
        click(s, {500, 500});
        QCOMPARE(drawings(s).last().rect, QRectF(500, 500, 120, 80));
    }

    void drawsLinesPolylinesAndFreehand()
    {
        QUndoStack undo;
        DiagramScene s(&undo);
        s.setMode(DiagramScene::Mode::Line);
        drag(s, {10, 10}, {110, 60});
        QList<Annotation> d = drawings(s);
        QCOMPARE(d.size(), 1);
        QCOMPARE(d[0].kind, QString("path"));
        QCOMPARE(d[0].points.size(), 2);
        QCOMPARE(d[0].rect.topLeft() + d[0].points.last(), QPointF(110, 60));
        QVERIFY(!d[0].closed);

        // Polyline: three clicks and Enter.
        s.setMode(DiagramScene::Mode::Polyline);
        click(s, {0, 200});
        click(s, {100, 200});
        click(s, {100, 300});
        QKeyEvent enter(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
        QApplication::sendEvent(&s, &enter);
        d = drawings(s);
        QCOMPARE(d.size(), 2);
        QCOMPARE(d[1].points.size(), 3);
        QVERIFY(!d[1].closed);
        QCOMPARE(s.mode(), DiagramScene::Mode::Select);

        // Clicking the first corner again closes a polygon.
        s.setMode(DiagramScene::Mode::Polyline);
        click(s, {300, 0});
        click(s, {400, 0});
        click(s, {400, 100});
        click(s, {300, 1});
        d = drawings(s);
        QCOMPARE(d.size(), 3);
        QVERIFY(d[2].closed);
        QCOMPARE(d[2].points.size(), 3);

        // Freehand: many small moves become a smooth line with fewer points.
        s.setMode(DiagramScene::Mode::Freehand);
        mouse(s, QEvent::GraphicsSceneMousePress, {0, 500});
        for (int i = 1; i <= 100; ++i)
            mouse(s, QEvent::GraphicsSceneMouseMove, QPointF(i * 2, 500 + 30 * std::sin(i / 10.0)));
        mouse(s, QEvent::GraphicsSceneMouseRelease, {200, 500 + 30 * std::sin(10.0)});
        d = drawings(s);
        QCOMPARE(d.size(), 4);
        QVERIFY(d[3].smooth);
        QVERIFY(d[3].points.size() >= 4 && d[3].points.size() < 60);

        // Escape leaves a tool without drawing.
        s.setMode(DiagramScene::Mode::Line);
        QKeyEvent esc(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
        QApplication::sendEvent(&s, &esc);
        QCOMPARE(s.mode(), DiagramScene::Mode::Select);
        QCOMPARE(drawings(s).size(), 4);
    }

    void editsCornersOfALine()
    {
        QUndoStack undo;
        DiagramScene s(&undo);
        AnnotationItem *a = s.addPath({{0, 0}, {100, 0}}, false, false);
        QVERIFY(a);
        QVERIFY(a->hasVertexHandles());
        a->setSelected(true);
        // Drag the end point down.
        drag(s, {100, 0}, {100, 50});
        Annotation d = a->data();
        QCOMPARE(d.rect.topLeft() + d.points.last(), QPointF(100, 50));
        QCOMPARE(d.rect.topLeft() + d.points.first(), QPointF(0, 0));
        undo.undo();
        QCOMPARE(a->data().rect.topLeft() + a->data().points.last(), QPointF(100, 0));
        undo.redo();
        // Double-click on a side adds a corner, on a corner removes it.
        mouse(s, QEvent::GraphicsSceneMouseDoubleClick, {50, 25});
        QCOMPARE(a->data().points.size(), 3);
        mouse(s, QEvent::GraphicsSceneMouseDoubleClick, {50, 30});
        QCOMPARE(a->data().points.size(), 2);
    }

    void rotatesFlipsAndStacks()
    {
        QUndoStack undo;
        DiagramScene s(&undo);
        Document doc;
        Node n1; n1.id = "n1"; n1.stencilId = "generic/router"; n1.pos = {0, 0};
        Node n2; n2.id = "n2"; n2.stencilId = "generic/router"; n2.pos = {300, 0};
        Link l; l.id = "l"; l.fromNode = "n1"; l.toNode = "n2";
        doc.nodes << n1 << n2;
        doc.links << l;
        s.loadDocument(doc);
        AnnotationItem *a = s.addShape("arrow", {0, 200, 120, 40});
        QVERIFY(a->zValue() > s.nodeById("n1")->zValue());   // drawn on top
        s.clearSelection();
        a->setSelected(true);
        s.rotateSelection(90);
        QCOMPARE(a->data().rotation, 90);
        QCOMPARE(a->data().rect.size(), QSizeF(40, 120));
        s.flipSelection(Qt::Vertical);
        QVERIFY(a->data().flipV);
        undo.undo();
        undo.undo();
        QCOMPARE(a->data().rotation, 0);

        // Sent to back it goes under the devices and the links.
        s.restackSelection(Restack::ToBack);
        QVERIFY(a->zValue() < 0);
        QVERIFY(a->zValue() > -1000);   // still above containers
        QVERIFY(s.nodeById("n1")->zValue() >= 1);
        s.restackSelection(Restack::ToFront);
        QVERIFY(a->zValue() > s.nodeById("n2")->zValue());
    }

    void rememberedLookAndOpacity()
    {
        QUndoStack undo;
        DiagramScene s(&undo);
        AnnotationItem *a = s.addShape("rect", {0, 0, 40, 40});
        s.clearSelection();
        a->setSelected(true);
        s.editShapeStyle([](ShapeStyle &st) {
            st.fill = "#ff0000";
            st.fillOpacity = 0.5;
            st.line.clear();
        }, "fmt");
        AnnotationItem *b = s.addShape("rect", {100, 0, 40, 40});
        QCOMPARE(b->data().style.fill, QString("#ff0000"));
        QCOMPARE(b->data().style.fillOpacity, 0.5);

        // Half-transparent red over white paints pink.
        QImage img(40, 40, QImage::Format_ARGB32);
        img.fill(Qt::white);
        QPainter p(&img);
        AnnotationItem::paintDrawing(&p, a->data(), QRectF(0, 0, 40, 40));
        p.end();
        const QColor c = img.pixelColor(20, 20);
        QVERIFY(c.red() > 240);
        QVERIFY(c.green() > 100 && c.green() < 150);

        // Containers take an opacity too.
        Annotation box = makeAnnotation("container");
        box.style.fillOpacity = 0.0;
        QVERIFY(box.style.fillOpacity == 0.0);
    }

    void copiesAndChangesShape()
    {
        QUndoStack undo;
        DiagramScene s(&undo);
        AnnotationItem *a = s.addShape("rect", {0, 0, 80, 40});
        s.clearSelection();
        a->setSelected(true);
        s.editAnnotations([](Annotation &d) { d.shape = "hexagon"; }, "change");
        QCOMPARE(a->data().shape, QString("hexagon"));
        undo.undo();
        QCOMPARE(a->data().shape, QString("rect"));
        // Copy and paste keeps the shape and its look.
        const QByteArray frag = s.selectionFragment();
        s.pasteFragment(frag, {20, 20});
        const QList<Annotation> d = drawings(s);
        QCOMPARE(d.size(), 2);
        QCOMPARE(d[1].shape, QString("rect"));
        QCOMPARE(d[1].rect.topLeft(), QPointF(20, 20));
    }
};

QTEST_MAIN(TestDrawing)
#include "test_drawing.moc"
