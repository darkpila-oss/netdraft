// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/Document.h"

#include <cmath>
#include <QJsonArray>
#include <QTemporaryDir>
#include <QTest>

using namespace netd;

class TestDocument : public QObject {
    Q_OBJECT
private slots:
    void copyFileOverReplaces()
    {
        QTemporaryDir tmp;
        const QString a = tmp.filePath("a"), b = tmp.filePath("b");
        QVERIFY(copyFileOver(a, b));   // nothing to copy
        QVERIFY(!QFile::exists(b));
        auto put = [](const QString &p, const QByteArray &t) { QFile f(p); return f.open(QIODevice::WriteOnly) && f.write(t) == t.size(); };
        QVERIFY(put(a, "new"));
        QVERIFY(put(b, "older text"));
        QVERIFY(copyFileOver(a, b));
        QFile f(b);
        QVERIFY(f.open(QIODevice::ReadOnly));
        QCOMPARE(f.readAll(), QByteArray("new"));
        QString err;
        QVERIFY(!copyFileOver(a, tmp.filePath("none/b"), &err));
        QVERIFY(!err.isEmpty());
    }

    void roundTrip()
    {
        Document d;
        d.title = "Lab";
        Node r{"n1", "generic/router", "R1", {10, 20}, {64, 64}, {{"vendor", "MikroTik"}}};
        Node s{"n2", "generic/switch", "SW1", {200, 20}, {80, 40}, {}};
        d.nodes = {r, s};
        d.links = {Link{"l1", "n1", 2, "n2", 0, "ge-0/0/1", {{"vlan", 10}}}};

        QTemporaryDir tmp;
        const QString path = tmp.filePath("lab.netd");
        QString err;
        QVERIFY2(d.save(path, &err), qPrintable(err));

        const Document back = Document::load(path, &err);
        QVERIFY2(err.isEmpty(), qPrintable(err));
        QCOMPARE(back.title, QString("Lab"));
        QCOMPARE(back.nodes.size(), 2);
        QCOMPARE(back.nodes[0].label, QString("R1"));
        QCOMPARE(back.nodes[0].pos, QPointF(10, 20));
        QCOMPARE(back.nodes[0].properties.value("vendor").toString(), QString("MikroTik"));
        QCOMPARE(back.nodes[1].size, QSizeF(80, 40));
        QCOMPARE(back.links.size(), 1);
        QCOMPARE(back.links[0].fromPort, 2);
        QCOMPARE(back.links[0].properties.value("vlan").toInt(), 10);
    }

    void notesGroupsAndZ()
    {
        Document d;
        Node r{"n1", "generic/router", "R1", {0, 0}, {64, 64}, {}};
        r.notes = {{"running-config", "hostname R1\ninterface ge-0/0/0\n"}, {"Inventory", "SN 123"}};
        r.z = 3;
        r.group = "g1";
        r.rotation = 90;
        r.flipH = true;
        r.locked = true;
        d.nodes = {r};
        d.groups = {{"g1", "g0", "Rack A"}, {"g0", "", ""}};
        Link l{"l1", "n1", 0, "n1", 1, "", {}};
        l.notes = {{"Circuit", "ID 42"}};
        l.route = "curved";
        l.waypoints = {{10, 20}, {30, 40}};
        l.style.color = "#ff0000";
        l.style.arrowEnd = "arrow";
        l.labelT = 0.25;
        l.labelSide = -1;
        l.toIfAt = {30, -1};
        d.settings.lineJumps = false;
        d.links = {l};
        d.guides = {{"gd", Qt::Horizontal, 120}};
        Annotation a = makeAnnotation("container");
        a.text = "VLAN 10";
        a.rect = {5, 6, 300, 200};
        Annotation c = makeAnnotation("callout");
        c.target = "n1";
        c.noteIndex = 1;
        d.annotations = {a, c};
        d.nodes[0].labelStyle.bold = true;

        QString err;
        const Document back = Document::fromJson(d.toJson(), &err);
        QVERIFY2(err.isEmpty(), qPrintable(err));
        QCOMPARE(back.nodes[0].notes, r.notes);
        QCOMPARE(back.nodes[0].z, 3.0);
        QCOMPARE(back.nodes[0].group, QString("g1"));
        QCOMPARE(back.links[0].notes.size(), 1);
        QCOMPARE(back.groups.size(), 2);
        QCOMPARE(back.groups[0].parent, QString("g0"));
        QCOMPARE(back.groups[0].name, QString("Rack A"));
        QCOMPARE(back.nodes[0].rotation, 90.0);
        QVERIFY(back.nodes[0].flipH && back.nodes[0].locked && !back.nodes[0].flipV);
        QCOMPARE(back.links[0].route, QString("curved"));
        QCOMPARE(back.links[0].waypoints, l.waypoints);
        QVERIFY(back.links[0].style == l.style);
        QCOMPARE(back.links[0].labelT, 0.25);
        QCOMPARE(back.links[0].labelSide, -1);
        QCOMPARE(back.links[0].fromIfAt, QPointF(4, 1));
        QCOMPARE(back.links[0].toIfAt, QPointF(30, -1));
        QVERIFY(!back.settings.lineJumps);
        QVERIFY(back.settings.interfaceLabels);
        QCOMPARE(back.annotations.size(), 2);
        QCOMPARE(back.annotations[0].kind, QString("container"));
        QCOMPARE(back.annotations[0].rect, QRectF(5, 6, 300, 200));
        QVERIFY(back.annotations[0].style == a.style);
        QCOMPARE(back.annotations[1].noteIndex, 1);
        QCOMPARE(back.annotations[1].target, QString("n1"));
        QVERIFY(back.nodes[0].labelStyle.bold);
        QCOMPARE(back.guides.size(), 1);
        QCOMPARE(back.guides[0].orientation, Qt::Horizontal);
        QCOMPARE(back.guides[0].pos, 120.0);
    }

    void migratesLegacyNotesProperty()
    {
        const QJsonObject v1{
            {"format", "netdraft"}, {"version", 1},
            {"nodes", QJsonArray{QJsonObject{{"id", "n1"}, {"properties", QJsonObject{{"notes", "old text"}, {"vendor", "X"}}}}}},
        };
        QString err;
        const Document d = Document::fromJson(v1, &err);
        QCOMPARE(d.nodes[0].notes.size(), 1);
        QCOMPARE(d.nodes[0].notes[0].body, QString("old text"));
        QVERIFY(!d.nodes[0].properties.contains("notes"));
        QCOMPARE(d.nodes[0].properties.value("vendor").toString(), QString("X"));
    }

    void drawingRoundTripsPages()
    {
        Drawing d;
        d.title = "Campus";
        Document bg;
        bg.pageId = "bg1";
        bg.pageName = "Frame";
        bg.isBackground = true;
        bg.nodes = {Node{"t", "x/y", "Title", {0, 0}, {64, 64}, {}}};
        Document p1;
        p1.pageId = "p1";
        p1.pageName = "Core";
        p1.backgroundPage = "bg1";
        p1.setup.paper = "A4";
        p1.setup.landscape = false;
        p1.layers = {Layer{"L1", "Cabling", false, true, false}};
        Node n{"n", "x/y", "SW", {10, 10}, {64, 64}, {}};
        n.layer = "L1";
        p1.nodes = {n};
        Annotation ref = makeAnnotation("pageref");
        ref.id = "r1";
        ref.target = "bg1";
        p1.annotations = {ref};
        d.pages = {bg, p1};

        QString err;
        const Drawing back = Drawing::fromJson(d.toJson(), &err);
        QVERIFY2(err.isEmpty(), qPrintable(err));
        QCOMPARE(back.title, QString("Campus"));
        QCOMPARE(back.pages.size(), 2);
        QVERIFY(back.pages[0].isBackground);
        QCOMPARE(back.pages[0].pageName, QString("Frame"));
        const Document &c = back.pages[1];
        QCOMPARE(c.pageId, QString("p1"));
        QCOMPARE(c.backgroundPage, QString("bg1"));
        QCOMPARE(c.setup.paper, QString("A4"));
        QVERIFY(!c.setup.landscape);
        QVERIFY(c.setup.size().height() > c.setup.size().width());
        QCOMPARE(c.layers.size(), 1);
        QCOMPARE(c.layers[0].name, QString("Cabling"));
        QVERIFY(!c.layers[0].visible);
        QVERIFY(c.layers[0].locked);
        QVERIFY(!c.layers[0].printable);
        QCOMPARE(c.nodes[0].layer, QString("L1"));
        QCOMPARE(c.annotations[0].kind, QString("pageref"));
        QCOMPARE(c.annotations[0].target, QString("bg1"));
    }

    void drawingReadsSinglePageFiles()
    {
        Document one;
        one.nodes = {Node{"a", "x/y", "A", {0, 0}, {64, 64}, {}}};
        QString err;
        const Drawing d = Drawing::fromJson(one.toJson(), &err);
        QVERIFY2(err.isEmpty(), qPrintable(err));
        QCOMPARE(d.pages.size(), 1);
        QCOMPARE(d.pages[0].nodes.size(), 1);
        QVERIFY(!d.pages[0].pageId.isEmpty());
        QCOMPARE(d.pages[0].pageName, QString("Page 1"));
        QVERIFY(PageSetup().size().isEmpty());   // "fit" has no fixed paper
    }

    void rejectsForeignJson()
    {
        QString err;
        Document::fromJson(QJsonObject{{"format", "other"}}, &err);
        QVERIFY(!err.isEmpty());
    }

    // R-007: unknown link route values fall back to orthogonal on load.
    void normalizesUnknownLinkRoute()
    {
        QJsonObject json = Document().toJson();
        json["links"] = QJsonArray{QJsonObject{{"id", "l1"}, {"from", "a"}, {"to", "b"}, {"route", "weird"}}};
        QString err;
        const Document back = Document::fromJson(json, &err);
        QVERIFY2(err.isEmpty(), qPrintable(err));
        QCOMPARE(back.links.size(), 1);
        QCOMPARE(back.links[0].route, QString("orthogonal"));
    }

    // R-014: a damaged or hostile file must give a page of sane size.
    void hostileNumbersAreBounded()
    {
        QJsonObject json = Document().toJson();
        json["nodes"] = QJsonArray{QJsonObject{{"id", "n1"}, {"stencil", "x/y"}, {"x", 1e300}, {"y", -1e300},
                                               {"w", -5}, {"h", 1e300}, {"rotation", 1e18}}};
        json["annotations"] = QJsonArray{QJsonObject{{"id", "a1"}, {"kind", "path"}, {"x", 1e200}, {"y", 0}, {"w", 1e200},
                                                     {"h", 1e200}, {"points", QJsonArray{QJsonArray{1e200, 0}, QJsonArray{0, 1e200}}}}};
        QJsonArray points;
        for (int i = 0; i < 5000; ++i) points.append(QJsonArray{1e300, double(i)});
        json["links"] = QJsonArray{QJsonObject{{"id", "l1"}, {"from", "n1"}, {"to", "n1"}, {"waypoints", points}}};
        json["guides"] = QJsonArray{QJsonObject{{"id", "g"}, {"orientation", "v"}, {"pos", 1e300}}};
        QString err;
        const Document d = Document::fromJson(json, &err);
        QVERIFY2(err.isEmpty(), qPrintable(err));
        auto ok = [](qreal v) { return std::abs(v) <= 1e6; };
        QCOMPARE(d.nodes.size(), 1);
        const Node &n = d.nodes[0];
        QVERIFY(ok(n.pos.x()) && ok(n.pos.y()) && ok(n.size.width()) && ok(n.size.height()));
        QVERIFY(n.size.width() > 0 && n.size.height() > 0);
        QVERIFY(n.rotation >= 0 && n.rotation < 360);
        for (const Annotation &a : d.annotations) {
            QVERIFY(ok(a.rect.x()) && ok(a.rect.width()) && ok(a.rect.height()));
            for (const QPointF &p : a.points) QVERIFY(ok(p.x()) && ok(p.y()));
        }
        for (const Link &l : d.links) {
            QVERIFY(l.waypoints.size() <= 2000);
            for (const QPointF &p : l.waypoints) QVERIFY(ok(p.x()));
        }
        for (const Guide &g : d.guides) QVERIFY(ok(g.pos));
    }

    void newerVersionWrittenOddly()
    {
        for (const double v : {1e12, Document::kFormatVersion + 0.5}) {   // toInt() reads both as 0
            QJsonObject json = Document().toJson();
            json["version"] = v;
            QString err;
            Document::fromJson(json, &err);
            QVERIFY(!err.isEmpty());
        }
    }
};

QTEST_GUILESS_MAIN(TestDocument)
#include "test_document.moc"
