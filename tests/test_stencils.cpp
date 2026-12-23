// SPDX-License-Identifier: GPL-3.0-or-later
#include "stencils/StencilLibrary.h"
#include "stencils/VisioImport.h"
#include "core/Exchange.h"
#include "canvas/DiagramScene.h"
#include "canvas/NodeItem.h"
#include "canvas/LinkItem.h"
#include <QElapsedTimer>
#include <cmath>
#include <QApplication>
#include <QGraphicsSceneMouseEvent>
#include <QSignalSpy>
#include <QUndoStack>
#include <QJsonDocument>
#include <QJsonArray>

#include "miniz.h"

#include <QDir>
#include <QGuiApplication>
#include <QImage>
#include <QPainter>
#include <QStandardPaths>
#include <QSvgRenderer>
#include <QTemporaryDir>
#include <QTest>

using namespace netd;

namespace {
QByteArray zip(const QList<std::pair<const char *, QByteArray>> &files)
{
    mz_zip_archive z;
    mz_zip_zero_struct(&z);
    mz_zip_writer_init_heap(&z, 0, 0);
    for (const auto &[name, data] : files)
        mz_zip_writer_add_mem(&z, name, data.constData(), size_t(data.size()), MZ_DEFAULT_COMPRESSION);
    void *buf = nullptr;
    size_t size = 0;
    mz_zip_writer_finalize_heap_archive(&z, &buf, &size);
    QByteArray out(static_cast<const char *>(buf), qsizetype(size));
    mz_zip_writer_end(&z);
    mz_free(buf);
    return out;
}

QByteArray masterXml(const QString &shapes)
{
    return ("<?xml version='1.0' encoding='utf-8'?><MasterContents xmlns='http://schemas.microsoft.com/office/visio/2012/main' "
            "xmlns:r='http://schemas.openxmlformats.org/officeDocument/2006/relationships'><Shapes>"
            + shapes + "</Shapes></MasterContents>").toUtf8();
}

QString cell(const char *n, double v) { return QStringLiteral("<Cell N='%1' V='%2'/>").arg(n).arg(v); }
QString row(const char *t, int ix, double x, double y, const QString &extra = {})
{
    return QStringLiteral("<Row T='%1' IX='%2'>%3%4%5</Row>").arg(t).arg(ix).arg(cell("X", x), cell("Y", y), extra);
}

QImage render(const QByteArray &svg, QSize size)
{
    QSvgRenderer r(svg);
    QImage img(size, QImage::Format_ARGB32);
    img.fill(Qt::white);
    QPainter p(&img);
    r.render(&p);
    return img;
}
} // namespace

class TestStencils : public QObject {
    Q_OBJECT

private slots:
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true);
        QDir(StencilLibrary::userLibrariesDir()).removeRecursively();
    }
    void cleanupTestCase() { QDir(StencilLibrary::userLibrariesDir()).removeRecursively(); }

    void importPictureIntoUserLibrary()
    {
        StencilLibrary &lib = StencilLibrary::instance();
        QImage img(40, 20, QImage::Format_ARGB32);
        img.fill(Qt::red);
        const QByteArray svg = StencilLibrary::imageToSvg(img);
        QVERIFY(QSvgRenderer(svg).isValid());
        QString err;
        const QString id = lib.addToUserLibrary("my-shapes", "My shapes", "Rack 42U", svg, {}, {}, {}, &err);
        QVERIFY2(!id.isEmpty(), qPrintable(err));
        QCOMPARE(id, QString("my-shapes/rack-42u"));
        const Stencil *s = lib.find(id);
        QVERIFY(s);
        QCOMPARE(s->defaultSize, QSizeF(40, 20));   // within limits: natural size
        QCOMPARE(s->ports.size(), 4);
        QVERIFY(lib.isUserStencil(id));
        QVERIFY(!lib.isBuiltin(id));
        // Same name again gets its own id.
        QCOMPARE(lib.addToUserLibrary("my-shapes", "My shapes", "Rack 42U", svg), QString("my-shapes/rack-42u-2"));
        QVERIFY(QFile::exists(StencilLibrary::userLibrariesDir() + "/my-shapes/library.json"));

        QVERIFY(lib.renameUserStencil(id, "Rack"));
        QCOMPARE(lib.find(id)->name, QString("Rack"));
        QVERIFY(lib.removeUserStencil("my-shapes/rack-42u-2"));
        QVERIFY(!lib.find("my-shapes/rack-42u-2"));
        QCOMPARE(s->name, QString("Rack"));   // pointers stay valid
        QVERIFY(lib.addToUserLibrary("my-shapes", "x", "bad", "not svg").isEmpty());
    }

    void personalGroups()
    {
        StencilLibrary &lib = StencilLibrary::instance();
        QFile::remove(StencilLibrary::personalGroupsPath());
        lib.loadPersonalGroups();
        QVERIFY(lib.personalGroups().isEmpty());
        QImage img(10, 10, QImage::Format_ARGB32);
        img.fill(Qt::blue);
        const QString a = lib.addToUserLibrary("pg-lib", "PG", "Alpha", StencilLibrary::imageToSvg(img));
        const QString b = lib.addToUserLibrary("pg-lib", "PG", "Beta", StencilLibrary::imageToSvg(img));
        QVERIFY(!a.isEmpty() && !b.isEmpty());

        // A new group is made on the first add; repeats are dropped.
        QVERIFY(lib.addToPersonalGroup("Core", {a, b, a}));
        QCOMPARE(lib.personalGroups().size(), 1);
        QCOMPARE(lib.personalGroups().first().shapes, (QStringList{a, b}));
        QVERIFY(lib.find(a));   // still in its library

        // Moving b to another group, with an unknown shape kept in Core.
        QVERIFY(lib.setPersonalGroups({{"Core", {a, "closed-drawing/x"}}, {"Edge", {b}}, {"  ", {a}}}));
        QCOMPARE(lib.personalGroups().size(), 2);
        QVERIFY(lib.setPersonalGroups({{"Edge", {b}}, {"Core", {a}}}));   // reordered; tree could not show x
        QCOMPARE(lib.personalGroups().at(0).name, QString("Edge"));
        QCOMPARE(lib.personalGroups().at(1).shapes, (QStringList{a, "closed-drawing/x"}));

        // Saved and loaded again.
        lib.loadPersonalGroups();
        QCOMPARE(lib.personalGroups().size(), 2);
        QCOMPARE(lib.personalGroups().at(0).shapes, QStringList{b});

        // A removed shape leaves its groups.
        QVERIFY(lib.removeUserStencil(b));
        lib.loadPersonalGroups();
        QVERIFY(lib.personalGroups().at(0).shapes.isEmpty());
        QFile::remove(StencilLibrary::personalGroupsPath());
        lib.loadPersonalGroups();
    }

    void embedAndRegister()
    {
        StencilLibrary &lib = StencilLibrary::instance();
        QJsonObject o = lib.embedJson("my-shapes/rack-42u");
        QVERIFY(o.value("svg").toString().contains("<svg"));
        o.insert("id", "other-pc/rack");
        lib.registerEmbedded(o);
        const Stencil *s = lib.find("other-pc/rack");
        QVERIFY(s);
        QCOMPARE(s->defaultSize, QSizeF(40, 20));
        QVERIFY(lib.libraryInfo("other-pc")->embedded);
        QVERIFY(!lib.isUserStencil("other-pc/rack"));
    }

    // Security audit: a drawing cannot add "your" shapes or reach outside the library folder.
    void embeddedCannotPose()
    {
        StencilLibrary &lib = StencilLibrary::instance();
        QJsonObject o = lib.embedJson("my-shapes/rack-42u");
        o.insert("id", "my-shapes/../../../evil");
        lib.registerEmbedded(o);
        QVERIFY(!lib.find("my-shapes/../../../evil"));
        o.insert("id", "my-shapes/from-someone");
        lib.registerEmbedded(o);
        QVERIFY(lib.find("my-shapes/from-someone"));   // still drawn
        QVERIFY(!lib.isUserStencil("my-shapes/from-someone"));
        QVERIFY(!lib.removeUserStencil("my-shapes/from-someone"));
        QVERIFY(lib.addToUserLibrary("../escape", "x", "y", lib.find("my-shapes/rack-42u")->svg).isEmpty());
    }

    void groupsMetadataAndSearch()
    {
        StencilLibrary &lib = StencilLibrary::instance();
        // A user library keeps groups, order and metadata in its library.json.
        StencilMeta m{"Rack", "Datacenter", {"cabinet"}, "42U cabinet", {{"Manufacturer", "APC"}, {"Height", "42U"}}};
        QVERIFY(lib.updateStencil("my-shapes/rack-42u", m));
        QStringList groups = lib.groupsOf("my-shapes");
        QVERIFY(groups.contains("Datacenter"));
        QImage img(10, 10, QImage::Format_ARGB32);
        img.fill(Qt::blue);
        const QString second = lib.addToUserLibrary("my-shapes", "My shapes", "Patch panel", StencilLibrary::imageToSvg(img));
        QVERIFY(lib.arrangeLibrary("my-shapes", {"Cabling", "Datacenter"},
                                   {{second, "Cabling"}, {"my-shapes/rack-42u", "Datacenter"}}));
        QCOMPARE(lib.stencilsOf("my-shapes").first()->fullId, second);
        QCOMPARE(lib.find(second)->category, QString("Cabling"));
        QFile f(StencilLibrary::userLibrariesDir() + "/my-shapes/library.json");
        QVERIFY(f.open(QIODevice::ReadOnly));
        const QJsonObject json = QJsonDocument::fromJson(f.readAll()).object();
        QCOMPARE(json.value("groups").toArray().size(), 2);
        QCOMPARE(json.value("stencils").toArray().first().toObject().value("category").toString(), QString("Cabling"));
        QCOMPARE(json.value("stencils").toArray().last().toObject().value("metadata").toObject().value("Height").toString(),
                 QString("42U"));

        // Search: words anywhere, field:value in metadata, group:.
        const Stencil &rack = *lib.find("my-shapes/rack-42u");
        QVERIFY(StencilLibrary::matches(rack, "apc"));
        QVERIFY(StencilLibrary::matches(rack, "manufacturer:apc"));
        QVERIFY(StencilLibrary::matches(rack, "manuf:AP 42u"));
        QVERIFY(!StencilLibrary::matches(rack, "height:apc"));
        QVERIFY(StencilLibrary::matches(rack, "group:data cabinet"));
        QVERIFY(!StencilLibrary::matches(rack, "router"));

        // Libraries that are not yours: the overrides file remembers.
        QVERIFY(lib.updateStencil("other-pc/rack", StencilMeta{"Rack B", "Racks", {}, {}, {{"vendor", "Rittal"}}}));
        QVERIFY(QFile::exists(StencilLibrary::overridesPath()));
        lib.loadOverrides();
        QCOMPARE(lib.find("other-pc/rack")->name, QString("Rack B"));

        // Dropping a shape copies its metadata into the device's fields.
        QUndoStack undo;
        DiagramScene scene(&undo);
        NodeItem *n = scene.addNodeFromStencil("my-shapes/rack-42u", QPointF(100, 100));
        QCOMPARE(n->data().properties.value("vendor").toString(), QString("APC"));
        QCOMPARE(n->data().properties.value("Height").toString(), QString("42U"));
    }

    void connectionPointsByHand()
    {
        StencilLibrary &lib = StencilLibrary::instance();
        QImage img(200, 40, QImage::Format_ARGB32);
        img.fill(Qt::gray);
        const QString sw = lib.addToUserLibrary("my-shapes", "My shapes", "Switch 4p", StencilLibrary::imageToSvg(img));
        QSignalSpy spy(&lib, &StencilLibrary::portsChanged);
        const QList<QPointF> ports{{0.2, 0.4}, {0.4, 0.4}, {0.6, 0.4}, {0.8, 0.4}};
        QVERIFY(lib.setPorts(sw, ports, {"Gi1", "Gi2", "Gi3", "Gi4"}));
        QCOMPARE(spy.count(), 1);
        QCOMPARE(lib.find(sw)->ports, ports);
        {
            // Closed again before the next save: Windows can't replace an open file.
            QFile f(StencilLibrary::userLibrariesDir() + "/my-shapes/library.json");
            QVERIFY(f.open(QIODevice::ReadOnly));
            QVERIFY(f.readAll().contains("\"Gi3\""));
        }
        QCOMPARE(lib.embedJson(sw).value("portNames").toArray().size(), 4);

        QUndoStack undo;
        DiagramScene scene(&undo);
        NodeItem *a = scene.addNodeFromStencil(sw, QPointF(100, 100));
        NodeItem *b = scene.addNodeFromStencil("my-shapes/rack-42u", QPointF(100, 400));
        QVERIFY(a && b);
        QCOMPARE(a->portCount(), 4);
        QCOMPARE(a->portName(2), QString("Gi3"));
        QCOMPARE(b->portName(0), QString());
        // Front-panel ports leave through the nearest side: up, for y = 0.4.
        QCOMPARE(a->portDirection(1), QPointF(0, -1));

        // Connecting from a named port fills in the interface.
        scene.setMode(DiagramScene::Mode::Connect);
        auto mouse = [&scene](QEvent::Type t, QPointF p) {
            QGraphicsSceneMouseEvent e(t);
            e.setScenePos(p);
            e.setButton(Qt::LeftButton);
            e.setButtons(t == QEvent::GraphicsSceneMouseRelease ? Qt::NoButton : Qt::LeftButton);
            QApplication::sendEvent(&scene, &e);
        };
        const QPointF from = a->portScenePos(2), to = b->sceneBoundingRect().center();
        mouse(QEvent::GraphicsSceneMousePress, from);
        mouse(QEvent::GraphicsSceneMouseMove, (from + to) / 2);
        mouse(QEvent::GraphicsSceneMouseMove, to);
        mouse(QEvent::GraphicsSceneMouseRelease, to);
        LinkItem *link = nullptr;
        for (QGraphicsItem *it : scene.items())
            if (it->type() == LinkItem::Type) link = static_cast<LinkItem *>(it);
        QVERIFY(link);
        QCOMPARE(link->data().fromPort, 2);
        QCOMPARE(link->data().properties.value("fromIf").toString(), QString("Gi3"));
        QVERIFY(!link->data().properties.contains("toIf"));

        QVERIFY(lib.setPorts(sw, {}, {}));   // back to the four sides
        QCOMPARE(lib.find(sw)->ports.size(), 4);
        QVERIFY(lib.find(sw)->portNames.isEmpty());
    }

    void fitSize()
    {
        QCOMPARE(StencilLibrary::fitSize({400, 200}), QSizeF(96, 48));
        QCOMPARE(StencilLibrary::fitSize({10, 10}), QSizeF(32, 32));
        QCOMPARE(StencilLibrary::slug("Router 2 (Cisco)"), QString("router-2-cisco"));
    }

    void visioDrawingRoundTrip()
    {
        // A NetDraft drawing saved as .vsdx comes back with its shapes, links,
        // ports, data and notes.
        StencilLibrary &lib = StencilLibrary::instance();
        lib.registerEmbedded(QJsonObject{
            {"id", "vt/box"}, {"name", "Box"}, {"library", "vt"},
            {"size", QJsonArray{80, 40}},
            {"ports", QJsonArray{QJsonArray{0.5, 0}, QJsonArray{1, 0.5}, QJsonArray{0.5, 1}, QJsonArray{0, 0.5}}},
            {"svg", "<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 80 40'><rect width='80' height='40' fill='#336699'/></svg>"}});
        QVERIFY(lib.find("vt/box"));

        Drawing d;
        Document p;
        p.pageId = "p1";
        p.pageName = "Rete";
        Node a;
        a.id = "a";
        a.stencilId = "vt/box";
        a.label = "R1\n10.0.0.1";
        a.pos = {100, 100};
        a.size = {80, 40};
        a.properties = {{"vendor", "Acme"}, {"mgmtIp", "10.0.0.1"}};
        a.notes << Note{"Config", "hostname R1"};
        Node b = a;
        b.id = "b";
        b.label = "R2";
        b.pos = {400, 100};
        b.properties = {{"vendor", "Acme"}};
        b.notes.clear();
        p.nodes << a << b;
        Link l;
        l.id = "l";
        l.fromNode = "a";
        l.fromPort = 1;
        l.toNode = "b";
        l.toPort = 3;
        l.label = "uplink";
        p.links << l;
        Annotation t;
        t.id = "t";
        t.kind = "text";
        t.text = "Sede di Roma";
        t.rect = QRectF(100, 300, 200, 40);
        p.annotations << t;
        Annotation star = makeAnnotation("shape");
        star.id = "s";
        star.shape = "star";
        star.rotation = 90;
        star.rect = QRectF(400, 300, 80, 120);
        star.text = "Hub";
        star.style.fillOpacity = 0.5;
        p.annotations << star;
        Annotation line = makeAnnotation("path");
        line.id = "p";
        line.rect = QRectF(0, 500, 200, 0);
        line.points = {{0, 0}, {200, 0}};
        line.style.arrowEnd = "arrow";
        p.annotations << line;
        d.pages << p;

        const ShapeLookup lookup = [&lib](const QString &id) {
            ShapeInfo s;
            if (const Stencil *st = lib.find(id)) {
                s.name = st->name;
                s.svg = st->svg;
                s.ports = st->ports;
            }
            return s;
        };
        QString err;
        const QByteArray vsdx = exportVsdx(d, lookup, &err);
        QVERIFY2(!vsdx.isEmpty(), qPrintable(err));

        const VisioDrawingResult r = importVisioDrawing(vsdx, "test.vsdx");
        QVERIFY2(r.error.isEmpty(), qPrintable(r.error));
        QCOMPARE(r.drawing.pages.size(), 1);
        const Document &q = r.drawing.pages[0];
        QCOMPARE(q.pageName, QString("Rete"));
        QCOMPARE(q.nodes.size(), 2);
        QCOMPARE(q.nodes[0].stencilId, QString("vt/box"));
        QCOMPARE(q.nodes[0].label, QString("R1\n10.0.0.1"));
        QCOMPARE(q.nodes[0].properties.value("mgmtIp").toString(), QString("10.0.0.1"));
        QCOMPARE(q.nodes[0].notes.size(), 1);
        QVERIFY(q.nodes[0].notes[0].body.contains("hostname R1"));
        QVERIFY(qAbs(q.nodes[1].pos.x() - q.nodes[0].pos.x() - 300) < 1);
        QCOMPARE(q.links.size(), 1);
        QCOMPARE(q.links[0].fromNode, q.nodes[0].id);
        QCOMPARE(q.links[0].toNode, q.nodes[1].id);
        QCOMPARE(q.links[0].fromPort, 1);
        QCOMPARE(q.links[0].toPort, 3);
        QCOMPARE(q.links[0].label, QString("uplink"));
        bool text = false;
        for (const Annotation &x : q.annotations)
            text |= x.kind == "text" && x.text == "Sede di Roma";
        QVERIFY(text);
        // Drawing shapes and lines come back as they were.
        bool starBack = false, lineBack = false;
        QPointF origin;   // the import may move the page: measure from the text box
        for (const Annotation &x : q.annotations)
            if (x.kind == "text") origin = x.rect.topLeft() - QPointF(100, 300);
        for (const Annotation &x : q.annotations) {
            if (x.kind == "shape") {
                starBack = x.shape == "star" && x.rotation == 90 && x.text == "Hub" && x.style.fillOpacity == 0.5
                    && QLineF(x.rect.center() - origin, QPointF(440, 360)).length() < 1;
            }
            if (x.kind == "path")
                lineBack = x.points.size() == 2 && x.style.arrowEnd == "arrow" && qAbs(x.rect.width() - 200) < 0.01;
        }
        QVERIFY(starBack);
        QVERIFY(lineBack);

        QVERIFY(!importVisioDrawing(QByteArray("not a zip"), "x.vsdx").error.isEmpty());
    }

    void visioBinaryDrawing()
    {
        const QString file = QStringLiteral(NETD_TEST_VSD);
        if (!QFile::exists(file))
            QSKIP("no test drawing: run scripts/fetch-test-files.sh");
        const VisioDrawingResult r = importVisioDrawingFile(file);
        if (!visioBinarySupported()) {
            QVERIFY(!r.error.isEmpty());
            QSKIP("built without libvisio");
        }
        QVERIFY2(r.error.isEmpty(), qPrintable(r.error));
        QCOMPARE(r.drawing.pages.size(), 1);
        QCOMPARE(r.drawing.pages[0].nodes.size(), 11);
        QCOMPARE(r.drawing.pages[0].links.size(), 5);
        for (const QJsonObject &st : r.drawing.stencils)
            QVERIFY(st.value("svg").toString().startsWith("<svg"));
    }

    void visioStencil()
    {
        // A red square with a connection point, a half disc (ArcTo), a circle
        // inside a group, and a text-only master.
        const QString square = "<Shape ID='1' Type='Shape'>" + cell("PinX", 1) + cell("PinY", 1) + cell("Width", 1)
            + cell("Height", 1) + "<Cell N='FillForegnd' V='#FF0000'/><Cell N='LineColor' V='#0000FF'/>"
            + cell("LineWeight", 0.02) + "<Section N='Geometry' IX='0'>" + row("MoveTo", 1, 0, 0) + row("LineTo", 2, 1, 0)
            + row("LineTo", 3, 1, 1) + row("LineTo", 4, 0, 1) + row("LineTo", 5, 0, 0) + "</Section>"
            + "<Section N='Connection'><Row IX='0'>" + cell("X", 1) + cell("Y", 0.5) + "</Row></Section>"
            + "<Section N='Property'><Row N='Manufacturer'><Cell N='Label' V='Manufacturer'/><Cell N='Value' V='Acme'/></Row>"
            + "<Row N='Row_2'><Cell N='Label' V='Asset Number'/><Cell N='Value' V='0'/></Row></Section></Shape>";
        const QString half = "<Shape ID='1'>" + cell("PinX", 0.5) + cell("PinY", 0.5) + cell("Width", 1) + cell("Height", 1)
            + "<Cell N='FillForegnd' V='2'/><Cell N='LinePattern' V='0'/><Section N='Geometry' IX='0'>"
            + row("MoveTo", 1, 0, 0) + row("LineTo", 2, 1, 0) + row("ArcTo", 3, 0, 0, cell("A", 0.5)) + "</Section></Shape>";
        const QString group = "<Shape ID='1' Type='Group'>" + cell("PinX", 2) + cell("PinY", 2) + cell("Width", 2)
            + cell("Height", 2) + "<Shapes><Shape ID='2'>" + cell("PinX", 1) + cell("PinY", 1) + cell("Width", 1)
            + cell("Height", 1) + "<Cell N='FillForegnd' V='#00FF00'/><Section N='Geometry' IX='0'><Row T='Ellipse' IX='1'>"
            + cell("X", 0.5) + cell("Y", 0.5) + cell("A", 1) + cell("B", 0.5) + cell("C", 0.5) + cell("D", 1)
            + "</Row></Section></Shape></Shapes></Shape>";
        const QString textOnly = "<Shape ID='1'>" + cell("Width", 1) + cell("Height", 1) + "<Text>Hi</Text></Shape>";
        const QByteArray masters =
            "<?xml version='1.0'?><Masters xmlns:r='http://schemas.openxmlformats.org/officeDocument/2006/relationships'>"
            "<Master ID='1' NameU='Square' Name='Quadrato' Prompt='A red square'><Rel r:id='rId1'/></Master>"
            "<Master ID='2' NameU='Half'><Rel r:id='rId2'/></Master>"
            "<Master ID='3' NameU='Group'><Rel r:id='rId3'/></Master>"
            "<Master ID='4' NameU='Label'><Rel r:id='rId4'/></Master>"
            "<Master ID='5' NameU='Hidden' Hidden='1'><Rel r:id='rId1'/></Master></Masters>";
        const QByteArray rels =
            "<?xml version='1.0'?><Relationships xmlns='http://schemas.openxmlformats.org/package/2006/relationships'>"
            "<Relationship Id='rId1' Target='master1.xml'/><Relationship Id='rId2' Target='master2.xml'/>"
            "<Relationship Id='rId3' Target='master3.xml'/><Relationship Id='rId4' Target='master4.xml'/></Relationships>";
        const QByteArray file = zip({{"visio/masters/masters.xml", masters},
                                     {"visio/masters/_rels/masters.xml.rels", rels},
                                     {"visio/masters/master1.xml", masterXml(square)},
                                     {"visio/masters/master2.xml", masterXml(half)},
                                     {"visio/masters/master3.xml", masterXml(group)},
                                     {"visio/masters/master4.xml", masterXml(textOnly)}});
        const VisioImportResult r = importVisioStencilData(file);
        QVERIFY2(r.error.isEmpty(), qPrintable(r.error));
        QCOMPARE(r.shapes.size(), 3);
        QCOMPARE(r.skipped.size(), 1);
        QVERIFY(r.skipped[0].startsWith("Label"));

        const VisioShape &sq = r.shapes[0];
        QCOMPARE(sq.name, QString("Quadrato"));
        QVERIFY(sq.svg.contains("fill=\"#ff0000\""));
        QVERIFY(sq.svg.contains("stroke=\"#0000ff\""));
        QCOMPARE(sq.ports.size(), 1);
        QCOMPARE(sq.ports[0], QPointF(1, 0.5));
        QCOMPARE(sq.size, QSizeF(96, 96));
        QCOMPARE(sq.description, QString("A red square"));
        QCOMPARE(sq.metadata.size(), 1);   // the empty "0" placeholder is left out
        QCOMPARE(sq.metadata.value("Manufacturer").toString(), QString("Acme"));
        QVERIFY(QSvgRenderer(sq.svg).isValid());

        // Positive bow: counter-clockwise from (1,0) to (0,0), so the half disc is above the chord.
        const VisioShape &hf = r.shapes[1];
        QVERIFY2(!hf.svg.contains("stroke=\"#"), "LinePattern 0 draws no line");
        const QImage img = render(hf.svg, QSize(96, 48));
        QCOMPARE(QColor(img.pixel(48, 10)), QColor(Qt::red));   // palette index 2
        QCOMPARE(QColor(img.pixel(2, 2)), QColor(Qt::white));   // outside the disc

        const VisioShape &gr = r.shapes[2];
        QVERIFY(gr.svg.contains("fill=\"#00ff00\""));
        const QImage g = render(gr.svg, QSize(96, 96));
        QCOMPARE(QColor(g.pixel(48, 48)), QColor(Qt::green));

        QVERIFY(!importVisioStencilData("not a zip").error.isEmpty());
    }

    void builtinLibraryLoads()
    {
        // The shapes that come with NetDraft: every one draws, sits in a declared group, and
        // the shape names used by older drawings and by the AI tools are still there.
        StencilLibrary &lib = StencilLibrary::instance();
        QString err;
        QVERIFY2(lib.loadFolder(NETD_STENCILS, &err), qPrintable(err));
        const QList<const Stencil *> shapes = lib.stencilsOf("generic");
        QVERIFY2(shapes.size() >= 100, qPrintable(QString::number(shapes.size())));
        QFile f(QStringLiteral(NETD_STENCILS) + "/library.json");
        QVERIFY(f.open(QIODevice::ReadOnly));
        const QJsonObject json = QJsonDocument::fromJson(f.readAll()).object();
        QCOMPARE(shapes.size(), json.value("stencils").toArray().size());   // none skipped
        const QStringList groups = lib.libraryInfo("generic")->groups;
        for (const Stencil *s : shapes) {
            QVERIFY2(s->renderer && s->renderer->isValid(), qPrintable(s->fullId));
            QVERIFY2(groups.contains(s->category), qPrintable(s->fullId + ": " + s->category));
            QVERIFY(s->defaultSize.width() > 0 && s->defaultSize.height() > 0);
        }
        for (const char *id : {"router", "switch", "firewall", "access-point", "server", "pc", "laptop", "cloud"})
            QVERIFY2(lib.find(QStringLiteral("generic/") + id), id);
        QCOMPARE(lib.stencilForType("printer"), QString("generic/printer"));
        QCOMPARE(lib.stencilForType("nas"), QString("generic/storage"));
        QCOMPARE(lib.stencilForType("Load balancer"), QString("generic/load-balancer"));
    }

    // R-006: a .vsdx page with BackPage whose pageN.xml is missing/invalid
    // must not write out of bounds into res.drawing.pages.
    void visioMissingBackPageDoesNotOverflow()
    {
        const QByteArray pagesXml =
            "<?xml version='1.0' encoding='utf-8'?>"
            "<Pages xmlns='http://schemas.microsoft.com/office/visio/2012/main' "
            "xmlns:r='http://schemas.openxmlformats.org/officeDocument/2006/relationships'>"
            "<Page ID='0' Name='BG' Background='1'><Rel r:id='rId1'/></Page>"
            "<Page ID='1' Name='Broken' BackPage='0'><Rel r:id='rId2'/></Page>"
            "</Pages>";
        const QByteArray pagesRels =
            "<?xml version='1.0' encoding='utf-8'?>"
            "<Relationships xmlns='http://schemas.openxmlformats.org/package/2006/relationships'>"
            "<Relationship Id='rId1' Type='http://schemas.microsoft.com/visio/2010/relationships/page' Target='page1.xml'/>"
            "<Relationship Id='rId2' Type='http://schemas.microsoft.com/visio/2010/relationships/page' Target='missing.xml'/>"
            "</Relationships>";
        const QByteArray page1Xml =
            "<?xml version='1.0' encoding='utf-8'?>"
            "<PageContents xmlns='http://schemas.microsoft.com/office/visio/2012/main'><Shapes/></PageContents>";
        const QByteArray data = zip({{"visio/pages/pages.xml", pagesXml},
                                     {"visio/pages/_rels/pages.xml.rels", pagesRels},
                                     {"visio/pages/page1.xml", page1Xml}});
        const VisioDrawingResult r = importVisioDrawing(data, "broken.vsdx");
        QVERIFY2(r.error.isEmpty(), qPrintable(r.error));
        QCOMPARE(r.drawing.pages.size(), 1);
        QVERIFY(!r.warnings.isEmpty());
    }

    // R-005: a ZIP/OPC file disguised with a .vsd extension (including leading
    // ".." segments like CVE-2026-106535) must be rejected by binary import.
    void visioBinaryRejectsDisguisedZip()
    {
        const QByteArray rels =
            "<?xml version='1.0' encoding='utf-8'?>"
            "<Relationships xmlns='http://schemas.openxmlformats.org/package/2006/relationships'>"
            "<Relationship Id='rId1' Type='http://schemas.microsoft.com/visio/2010/relationships/document' Target='../../visio/document.xml'/>"
            "</Relationships>";
        const QByteArray disguised = zip({{"_rels/.rels", rels}, {"visio/document.xml", "<VisioDocument/>"}});
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const QString path = tmp.filePath("crafted.vsd");
        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(disguised);
        f.close();
        const VisioDrawingResult r = importVisioDrawingFile(path);
        QVERIFY(!r.error.isEmpty());
    }

    void fileNamesOfOtherLibrariesSurvive()
    {
        StencilLibrary &lib = StencilLibrary::instance();
        const QString dir = StencilLibrary::userLibrariesDir() + "/handmade";
        QVERIFY(QDir().mkpath(dir));
        const QByteArray svg = "<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 10 10'><rect width='10' height='10'/></svg>";
        auto write = [&](const QString &name, const QByteArray &data) {
            QFile f(dir + '/' + name);
            return f.open(QIODevice::WriteOnly) && f.write(data) == data.size();
        };
        QVERIFY(write("drawing one.svg", svg));
        QVERIFY(write("library.json", R"({"id":"handmade","name":"H","stencils":[{"id":"one","name":"One","file":"drawing one.svg"},)"
                                      R"({"id":"twin","name":"Twin","file":"drawing one.svg"}]})"));
        QVERIFY(lib.loadFolder(dir, nullptr, true));
        QVERIFY(lib.renameUserStencil("handmade/one", "Uno"));   // writes library.json again
        QVERIFY(lib.loadFolder(dir, nullptr, true));
        QVERIFY(lib.find("handmade/one"));
        QCOMPARE(lib.find("handmade/one")->name, QString("Uno"));
        QVERIFY(lib.removeUserStencil("handmade/one"));
        QVERIFY(QFile::exists(dir + "/drawing one.svg"));   // the other shape still needs it
        QVERIFY(lib.removeUserStencil("handmade/twin"));
        QVERIFY(!QFile::exists(dir + "/drawing one.svg"));
        // A name Windows keeps for a device is no file name.
        QCOMPARE(lib.addToUserLibrary("handmade", "H", "CON", svg), QString("handmade/shape-con"));
    }

    // R-015: numbers that are not numbers, and masters copied without end.
    void visioHostileDrawing()
    {
        const QByteArray ns = "xmlns='http://schemas.microsoft.com/office/visio/2012/main' "
                              "xmlns:r='http://schemas.openxmlformats.org/officeDocument/2006/relationships'";
        const QByteArray rels = "<Relationships xmlns='http://schemas.openxmlformats.org/package/2006/relationships'>"
                                "<Relationship Id='rId1' Type='x' Target='%1'/></Relationships>";
        QByteArray inner;
        for (int i = 0; i < 20000; ++i)
            inner += "<Shape ID='" + QByteArray::number(i + 10) + "'/>";
        const QByteArray master = "<MasterContents " + ns + "><Shapes><Shape ID='5' Type='Group'><Shapes>" + inner
                                  + "</Shapes></Shape></Shapes></MasterContents>";
        QByteArray shapes = "<Shape ID='1'><Cell N='PinX' V='nan'/><Cell N='PinY' V='inf'/><Cell N='Width' V='1e300'/>"
                            "<Cell N='Height' V='1'/><Section N='Geometry' IX='0'><Row T='MoveTo' IX='1'><Cell N='X' V='0'/>"
                            "<Cell N='Y' V='0'/></Row><Row T='NURBSTo' IX='2'><Cell N='X' V='1'/><Cell N='Y' V='1'/>"
                            "<Cell N='E' V='NURBS(nan, 1e99, 0, 0, inf, 1, 1, 1)'/></Row></Section></Shape>";
        for (int i = 0; i < 2000; ++i)
            shapes += "<Shape ID='" + QByteArray::number(i + 100) + "' Master='2'/>";
        const QByteArray data = zip({{"visio/pages/pages.xml", "<Pages " + ns + "><Page ID='0' Name='P'><Rel r:id='rId1'/></Page></Pages>"},
                                     {"visio/pages/_rels/pages.xml.rels", QByteArray(rels).replace("%1", "page1.xml")},
                                     {"visio/pages/page1.xml", "<PageContents " + ns + "><Shapes>" + shapes + "</Shapes></PageContents>"},
                                     {"visio/masters/masters.xml", "<Masters " + ns + "><Master ID='2' Name='M'><Rel r:id='rId1'/></Master></Masters>"},
                                     {"visio/masters/_rels/masters.xml.rels", QByteArray(rels).replace("%1", "master1.xml")},
                                     {"visio/masters/master1.xml", master}});
        QElapsedTimer t;
        t.start();
        const VisioDrawingResult r = importVisioDrawing(data, "hostile.vsdx");
        QVERIFY2(t.elapsed() < 180000, qPrintable(QString::number(t.elapsed())));
        QVERIFY2(r.error.isEmpty(), qPrintable(r.error));
        QVERIFY(!r.warnings.isEmpty());
        for (const Document &p : r.drawing.pages)
            for (const Node &n : p.nodes)
                QVERIFY(std::abs(n.pos.x()) <= 1e6 && std::abs(n.pos.y()) <= 1e6 && n.size.width() > 0 && n.size.width() <= 1e6);
    }
};

QTEST_MAIN(TestStencils)
#include "test_stencils.moc"
