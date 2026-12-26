// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/McpEngine.h"
#include "core/NetworkData.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QTest>
#include <cmath>

using namespace netd;

class TestMcp : public QObject {
    Q_OBJECT

    McpHost host()
    {
        McpHost h;
        h.shapes = [] {
            return QList<ShapeEntry>{{"generic/router", "Router", "Network", "Generic", {"gateway"}, {64, 64}, {}},
                                     {"generic/switch", "Switch", "Network", "Generic", {}, {80, 46}, {}},
                                     {"lib/c9300", "Catalyst 9300-48P", "Switches", "Cisco", {}, {200, 30}, {"Gi1/0/1", "Gi1/0/2"}}};
        };
        h.resolveShape = [](const QString &t) {
            if (t.contains("switch", Qt::CaseInsensitive)) return QString("generic/switch");
            if (t.contains("router", Qt::CaseInsensitive)) return QString("generic/router");
            return t.startsWith("lib/") ? t : QString();
        };
        h.currentPage = [] { return 0; };
        return h;
    }
    QJsonObject call(McpEngine &e, Drawing &d, const QString &name, const QJsonObject &args, McpEngine::Change *ch = nullptr)
    {
        const QJsonObject r = e.handle(QJsonObject{{"jsonrpc", "2.0"}, {"id", ++m_id}, {"method", "tools/call"},
                                                   {"params", QJsonObject{{"name", name}, {"arguments", args}}}},
                                       d, ch);
        return r.value("result").toObject();
    }
    static QString text(const QJsonObject &result)
    {
        return result.value("content").toArray().first().toObject().value("text").toString();
    }
    int m_id = 0;

private slots:
    void drawsShapesAndLines()
    {
        McpEngine e(host());
        Drawing d;
        d.pages << Document();
        call(e, d, "add_shape", {{"shape", "cloud"}, {"x", 100}, {"y", 50}, {"text", "Internet"},
                                 {"fill", "#e0f2fe"}, {"opacity", 0.5}, {"behind", true}});
        QCOMPARE(d.pages[0].annotations.size(), 1);
        const Annotation &s = d.pages[0].annotations[0];
        QCOMPARE(s.kind, QString("shape"));
        QCOMPARE(s.shape, QString("cloud"));
        QCOMPARE(s.rect, QRectF(100, 50, 120, 80));
        QCOMPARE(s.style.fill, QString("#e0f2fe"));
        QCOMPARE(s.style.fillOpacity, 0.5);
        QVERIFY(s.z < 0);
        QVERIFY(call(e, d, "add_shape", {{"shape", "nope"}}).value("isError").toBool());
        QVERIFY(call(e, d, "add_shape", {{"shape", "rect"}, {"fill", "red;}"}}).value("isError").toBool());
        call(e, d, "add_line", {{"points", QJsonArray{QJsonArray{0, 0}, QJsonArray{100, 0}, QJsonArray{100, 80}}},
                                {"arrow_end", "arrow"}, {"color", "#ff0000"}});
        const Annotation &l = d.pages[0].annotations.last();
        QCOMPARE(l.kind, QString("path"));
        QCOMPARE(l.points.size(), 3);
        QCOMPARE(l.style.arrowEnd, QString("arrow"));
        QVERIFY(call(e, d, "add_line", {{"points", QJsonArray{QJsonArray{0, 0}}}}).value("isError").toBool());
        QVERIFY(text(call(e, d, "list_items", {})).contains("cloud"));
    }

    void resizesTexts()
    {
        McpHost h = host();
        // 10 px per letter, 20 per line.
        h.textSize = [](const Annotation &a, qreal width) {
            const qreal natural = a.text.size() * 10;
            return width > 0 ? QSizeF(width, std::ceil(natural / width) * 20) : QSizeF(natural, 20);
        };
        McpEngine e(h);
        Drawing d;
        d.pages << Document();
        call(e, d, "add_device", {{"label", "R1"}, {"shape", "router"}});
        call(e, d, "add_text", {{"text", QString(50, 'a')}, {"x", 10}, {"y", 20}, {"color", "#FF0000"}});
        auto ann = [&](int i) -> const Annotation & { return d.pages[0].annotations[i]; };
        QCOMPARE(ann(0).rect, QRectF(10, 20, 500, 20));   // on one line
        QCOMPARE(ann(0).style.textColor, QString("#ff0000"));
        QVERIFY(ann(0).style.line.isEmpty());             // no frame
        call(e, d, "add_text", {{"text", QString(50, 'b')}, {"width", 250}});
        QCOMPARE(ann(1).rect.size(), QSizeF(250, 40));    // wrapped
        call(e, d, "add_text", {{"text", "c"}, {"width", 300}, {"height", 90}});
        QCOMPARE(ann(2).rect.size(), QSizeF(300, 90));

        const QString id = ann(0).id;
        McpEngine::Change ch;
        call(e, d, "update_text", {{"id", id}, {"width", 100}, {"x", 40}}, &ch);
        QVERIFY(ch.pages.contains(0));
        QCOMPARE(ann(0).rect, QRectF(40, 20, 100, 100));  // the height follows
        call(e, d, "update_text", {{"id", id}, {"text", "short text"}, {"fit", true}});
        QCOMPARE(ann(0).rect, QRectF(40, 20, 100, 20));
        call(e, d, "update_text", {{"id", id}, {"width", 200}, {"height", 77}});
        QCOMPARE(ann(0).rect.size(), QSizeF(200, 77));
        call(e, d, "update_text", {{"id", id}, {"y", 5}});
        QCOMPARE(ann(0).rect, QRectF(40, 5, 200, 77));    // moving keeps the size

        // An error changes nothing.
        QVERIFY(call(e, d, "update_text", {{"id", id}, {"text", "no"}, {"color", "red"}}).value("isError").toBool());
        QCOMPARE(ann(0).text, QString("short text"));
        QVERIFY(text(call(e, d, "update_text", {{"id", "R1"}, {"x", 1}})).contains("update_device"));
        QVERIFY(text(call(e, d, "update_device", {{"id", id}, {"width", 1}})).contains("update_text"));

        call(e, d, "add_container", {{"title", "Site"}, {"color", "#112233"}});
        call(e, d, "update_text", {{"id", "Site"}, {"text", "HQ"}, {"width", 600}, {"color", "#445566"}});
        QCOMPARE(ann(3).text, QString("HQ"));
        QCOMPARE(ann(3).rect.size(), QSizeF(600, 220));
        QCOMPARE(ann(3).style.line, QString("#445566"));
        QVERIFY(call(e, d, "update_text", {{"id", "HQ"}, {"fit", true}}).value("isError").toBool());

        call(e, d, "add_line", {{"points", QJsonArray{QJsonArray{0, 0}, QJsonArray{100, 50}}}});
        call(e, d, "update_text", {{"id", ann(4).id}, {"width", 200}});
        QCOMPARE(ann(4).points.last(), QPointF(200, 50));
        QVERIFY(call(e, d, "update_text", {{"id", ann(4).id}, {"text", "x"}}).value("isError").toBool());

        for (const QJsonValue &t : e.tools(true))         // not for read-only clients
            QVERIFY(t.toObject().value("name").toString() != "update_text");
    }

    void arrangeLabelsUsesTheHost()
    {
        Drawing d;
        d.pages << Document();
        {
            McpEngine e(host());   // no text measurements: no tool
            bool listed = false;
            for (const QJsonValue &t : e.tools())
                listed |= t.toObject().value("name").toString() == "arrange_labels";
            QVERIFY(!listed);
        }
        McpHost h = host();
        QStringList asked;
        int calls = 0;
        h.arrangeLabels = [&](Document &page, const QStringList &ids) {
            ++calls;
            asked = ids;
            for (Link &l : page.links)
                l.labelSide = 1;
            return int(page.links.size());
        };
        McpEngine e(h);
        call(e, d, "add_device", {{"label", "R1"}, {"shape", "router"}});
        call(e, d, "add_device", {{"label", "S1"}, {"shape", "switch"}});
        call(e, d, "add_device", {{"label", "S2"}, {"shape", "switch"}});
        call(e, d, "connect", {{"from", "R1"}, {"to", "S1"}, {"label", "uplink"}});
        call(e, d, "connect", {{"from", "S1"}, {"to", "S2"}, {"label", "trunk"}});
        McpEngine::Change ch;
        QCOMPARE(text(call(e, d, "arrange_labels", {{"ids", QJsonArray{"S2"}}}, &ch)),
                 QString("Moved the labels of 2 links."));
        QCOMPARE(asked, QStringList{d.pages[0].links[1].id});
        QVERIFY(ch.pages.contains(0));
        QCOMPARE(d.pages[0].links[0].labelSide, 1);
        QVERIFY(call(e, d, "arrange_labels", {{"ids", QJsonArray{"nothing"}}}).value("isError").toBool());
        calls = 0;
        call(e, d, "auto_layout", {});
        QCOMPARE(calls, 1);
        QVERIFY(asked.isEmpty());
    }

    void readOnly()
    {
        McpEngine e(host());
        Drawing d;
        McpEngine::Change ch;
        const QJsonObject r = e.handle(QJsonObject{{"jsonrpc", "2.0"}, {"id", 1}, {"method", "tools/call"},
                                                   {"params", QJsonObject{{"name", "add_device"},
                                                                          {"arguments", QJsonObject{{"type", "router"}}}}}},
                                       d, &ch, true);
        QVERIFY(r.value("result").toObject().value("isError").toBool());
        QVERIFY(ch.pages.isEmpty());
        QCOMPARE(d.pages.value(0).nodes.size(), 0);
        for (const QJsonValue &t : e.tools(true))
            QVERIFY(McpEngine::allowedReadOnly(t.toObject()));
        QVERIFY(e.tools(true).size() < e.tools().size());
    }

    void protocol()
    {
        McpEngine e(host());
        Drawing d;
        const QJsonObject init = e.handle(QJsonObject{{"jsonrpc", "2.0"}, {"id", 1}, {"method", "initialize"},
                                                      {"params", QJsonObject{{"protocolVersion", "2025-06-18"}}}},
                                          d, nullptr);
        QCOMPARE(init.value("result").toObject().value("protocolVersion").toString(), QString("2025-06-18"));
        QVERIFY(init.value("result").toObject().value("capabilities").toObject().contains("tools"));
        QCOMPARE(McpEngine::protocolVersion("1999-01-01"), QString("2025-11-25"));
        QVERIFY(e.handle(QJsonObject{{"jsonrpc", "2.0"}, {"method", "notifications/initialized"}}, d, nullptr).isEmpty());
        const QJsonObject list = e.handle(QJsonObject{{"jsonrpc", "2.0"}, {"id", 2}, {"method", "tools/list"}}, d, nullptr);
        QStringList names;
        for (const QJsonValue &t : list.value("result").toObject().value("tools").toArray()) {
            names << t.toObject().value("name").toString();
            QCOMPARE(t.toObject().value("inputSchema").toObject().value("type").toString(), QString("object"));
        }
        QVERIFY(names.contains("add_device") && names.contains("connect") && names.contains("auto_layout"));
        QVERIFY(!names.contains("open_file"));    // app mode: no file tools
        QVERIFY(!names.contains("render_page"));  // no renderer given
        const QJsonObject bad = e.handle(QJsonObject{{"jsonrpc", "2.0"}, {"id", 3}, {"method", "nope"}}, d, nullptr);
        QCOMPARE(bad.value("error").toObject().value("code").toInt(), -32601);
    }

    void buildANetwork()
    {
        McpEngine e(host());
        Drawing d;
        McpEngine::Change ch;
        const QJsonObject r1 = call(e, d, "add_device", {{"label", "R1"}, {"shape", "router"},
                                                         {"fields", QJsonObject{{"vendor", "Cisco"}, {"mgmtIp", "10.0.0.1"}}}}, &ch);
        QVERIFY(!r1.value("isError").toBool());
        QCOMPARE(d.pages.size(), 1);   // a first page appears
        QVERIFY(ch.pages.contains(0));
        QVERIFY(ch.summary.contains("R1"));
        call(e, d, "add_device", {{"label", "SW1"}, {"shape", "lib/c9300"}, {"near", "R1"},
                                  {"interfaces", QJsonArray{QJsonObject{{"name", "Vlan10"}, {"ip", "10.0.10.1/24"}}}}});
        QCOMPARE(d.pages[0].nodes.size(), 2);
        const Node &sw = d.pages[0].nodes[1];
        QCOMPARE(sw.size, QSizeF(200, 30));
        QVERIFY(!QRectF(sw.pos, sw.size).intersects(QRectF(d.pages[0].nodes[0].pos, d.pages[0].nodes[0].size)));
        QCOMPARE(interfacesOf(sw.properties).first().ip, QString("10.0.10.1/24"));

        const QJsonObject link = call(e, d, "connect", {{"from", "r1"}, {"to", "SW1"}, {"from_interface", "Gi0/0"},
                                                        {"to_interface", "Gi1/0/48"}, {"speed", "1G"}});
        QVERIFY(!link.value("isError").toBool());
        QCOMPARE(d.pages[0].links.first().properties.value("toIf").toString(), QString("Gi1/0/48"));
        QVERIFY(call(e, d, "connect", {{"from", "R1"}, {"to", "nobody"}}).value("isError").toBool());

        call(e, d, "set_note", {{"id", "R1"}, {"title", "config"}, {"text", "hostname R1"}});
        call(e, d, "set_note", {{"id", "R1"}, {"title", "Config"}, {"text", "interface Gi0/0"}, {"append", true}});
        QCOMPARE(d.pages[0].nodes[0].notes.first().body, QString("hostname R1\ninterface Gi0/0"));

        call(e, d, "add_page", {{"name", "DC"}});
        QCOMPARE(d.pages.size(), 2);
        call(e, d, "add_device", {{"label", "SRV"}, {"shape", "router"}, {"page", "DC"}});
        QCOMPARE(d.pages[1].nodes.size(), 1);
        QVERIFY(call(e, d, "connect", {{"from", "SRV"}, {"to", "R1"}}).value("isError").toBool());   // other page
        call(e, d, "add_relation", {{"from", "SRV"}, {"to", "R1"}, {"type", "depends on"}});
        QCOMPARE(relationsOf(d.pages[1].nodes[0].properties).first().target, d.pages[0].nodes[0].id);

        const QString found = text(call(e, d, "search", {{"query", "Gi0/0"}}));
        QVERIFY(found.contains("R1"));
        const QString inv = text(call(e, d, "inventory", {{"kind", "devices"}}));
        QVERIFY(inv.contains("10.0.0.1"));

        call(e, d, "add_container", {{"title", "Core"}, {"around", QJsonArray{"R1", "SW1"}}});
        const Annotation &box = d.pages[0].annotations.first();
        QVERIFY(box.rect.contains(QRectF(d.pages[0].nodes[1].pos, d.pages[0].nodes[1].size)));

        QCOMPARE(text(call(e, d, "auto_layout", {})), QString("Arranged 2 devices."));
        call(e, d, "delete", {{"ids", QJsonArray{"SW1"}}});
        QCOMPARE(d.pages[0].nodes.size(), 1);
        QCOMPARE(d.pages[0].links.size(), 0);   // its link went too
        const QString shapes = text(call(e, d, "list_shapes", {{"query", "catalyst"}}));
        QVERIFY(shapes.contains("lib/c9300") && !shapes.contains("generic/router"));
    }

    // A tool that fails half way changes nothing; a link that went with its
    // device is not an error.
    void deleteIsAllOrNothing()
    {
        McpEngine e(host());
        Drawing d;
        call(e, d, "add_device", {{"label", "R1"}, {"shape", "router"}});
        call(e, d, "add_device", {{"label", "R2"}, {"shape", "router"}});
        const QString link = call(e, d, "connect", {{"from", "R1"}, {"to", "R2"}}).value("structuredContent").toObject().value("id").toString();
        McpEngine::Change ch;
        QVERIFY(call(e, d, "delete", {{"ids", QJsonArray{"R1", "nobody"}}}, &ch).value("isError").toBool());
        QCOMPARE(d.pages[0].nodes.size(), 2);
        QCOMPARE(d.pages[0].links.size(), 1);
        QVERIFY(ch.pages.isEmpty());
        QVERIFY(!call(e, d, "delete", {{"ids", QJsonArray{"R1", link}}}).value("isError").toBool());
        QCOMPARE(d.pages[0].nodes.size(), 1);
        QCOMPARE(d.pages[0].links.size(), 0);
    }

    // The answer names what went away, also items without a text.
    void deleteSaysWhat()
    {
        McpEngine e(host());
        Drawing d;
        call(e, d, "add_device", {{"label", "R1"}, {"shape", "router"}});
        const QJsonArray points{QJsonArray{0, 0}, QJsonArray{50, 0}};
        call(e, d, "add_line", {{"points", points}});
        const QString line = d.pages[0].annotations.last().id, dev = d.pages[0].nodes[0].id;
        McpEngine::Change ch;
        QCOMPARE(text(call(e, d, "delete", {{"ids", QJsonArray{line, "R1"}}}, &ch)),
                 QStringLiteral("Deleted 2 item(s): line (%1), device \"R1\" (%2)").arg(line, dev));
        QCOMPARE(ch.summary, QString("delete line, delete R1"));
        QVERIFY(call(e, d, "delete", {{"ids", QJsonArray{}}}).value("isError").toBool());
    }

    // In the app save_file only reaches the open file, through the app.
    void saveOpenFile()
    {
        McpHost h = host();
        int saves = 0;
        QString refuse;
        h.saveOpenFile = [&](QString *done) {
            if (!refuse.isEmpty()) return refuse;
            ++saves;
            *done = "Saved net.netd.";
            return QString();
        };
        McpEngine e(h);
        Drawing d;
        QCOMPARE(text(call(e, d, "save_file", {})), QString("Saved net.netd."));
        QCOMPARE(saves, 1);
        QVERIFY(call(e, d, "save_file", {{"path", "/tmp/other.netd"}}).value("isError").toBool());
        QCOMPARE(saves, 1);
        refuse = "Saving is turned off";
        const QJsonObject r = call(e, d, "save_file", {});
        QVERIFY(r.value("isError").toBool());
        QCOMPARE(text(r), refuse);
        // A read-only connection neither sees it nor can call it.
        refuse.clear();
        for (const QJsonValue &t : e.tools(true))
            QVERIFY(t.toObject().value("name").toString() != "save_file");
        const QJsonObject msg{{"jsonrpc", "2.0"}, {"id", 1}, {"method", "tools/call"},
                              {"params", QJsonObject{{"name", "save_file"}, {"arguments", QJsonObject{}}}}};
        QVERIFY(e.handle(msg, d, nullptr, true).value("result").toObject().value("isError").toBool());
        QCOMPARE(saves, 1);
    }

    // Huge coordinates are clamped; placing next to them still ends.
    void farAwayCoordinates()
    {
        McpEngine e(host());
        Drawing d;
        call(e, d, "add_device", {{"label", "Far"}, {"shape", "router"}, {"x", 1e300}, {"y", -1e300}});
        QVERIFY(qAbs(d.pages[0].nodes[0].pos.x()) <= 1e6);
        QVERIFY(!call(e, d, "add_device", {{"label", "Next"}, {"shape", "router"}}).value("isError").toBool());
        QCOMPARE(d.pages[0].nodes.size(), 2);
    }

    // Exports stay inside the folder the host allows.
    void exportConfined()
    {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const QString root = tmp.filePath("exports");
        QString written;
        McpHost h = host();
        h.fileRoot = root;
        h.exportTo = [&written](const QString &, const QString &path, const Drawing &) {
            written = path;
            return QString();
        };
        McpEngine e(h);
        Drawing d;
        QVERIFY(!call(e, d, "export", {{"format", "notes"}, {"path", "notes.md"}}).value("isError").toBool());
        QCOMPARE(written, QDir(root).canonicalPath() + "/notes.md");
        written.clear();
        QVERIFY(call(e, d, "export", {{"format", "notes"}, {"path", "../outside.md"}}).value("isError").toBool());
        QVERIFY(call(e, d, "export", {{"format", "notes"}, {"path", tmp.filePath("outside.md")}}).value("isError").toBool());
        QVERIFY(call(e, d, "export", {{"format", "netbox"}, {"path", root + "/../../x"}}).value("isError").toBool());
        QVERIFY(written.isEmpty());
#ifndef Q_OS_WIN
        // A link inside the folder that points out of it does not help.
        QVERIFY(QFile::link(tmp.path(), root + "/escape"));
        QVERIFY(call(e, d, "export", {{"format", "notes"}, {"path", "escape/x.md"}}).value("isError").toBool());
        QVERIFY(written.isEmpty());
#endif
    }

    // R-004: open_file must update the engine's working drawing so save_file
    // does not overwrite the opened file with the previous empty drawing.
    void openFilePreservesDrawingOnSave()
    {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const QString file = tmp.filePath("saved.netd");
        Drawing initial;
        Document pg;
        pg.pageId = "p1";
        pg.pageName = "Core";
        pg.nodes << Node{"n1", "generic/router", "R1", {10, 20}, {64, 64}, {}};
        initial.pages << pg;
        QString err;
        QVERIFY2(initial.save(file, &err), qPrintable(err));

        QString currentPath;
        McpHost h = host();
        h.filePath = [&] { return currentPath; };
        h.open = [&](const QString &p, Drawing &loaded) -> QString {
            QString e;
            Drawing d = Drawing::load(p, &e);
            if (!e.isEmpty()) return e;
            currentPath = p;
            loaded = std::move(d);
            return {};
        };
        h.save = [&](const QString &p, const Drawing &current) -> QString {
            const QString target = p.isEmpty() ? currentPath : p;
            QString e;
            return current.save(target, &e) ? QString() : e;
        };

        McpEngine e(h);
        Drawing live;
        QVERIFY(!call(e, live, "open_file", {{"path", file}}).value("isError").toBool());
        QCOMPARE(live.pages.size(), 1);
        QCOMPARE(live.pages[0].nodes.size(), 1);
        QCOMPARE(live.pages[0].nodes[0].label, QString("R1"));
        QVERIFY(!call(e, live, "save_file", {}).value("isError").toBool());

        const Drawing reloaded = Drawing::load(file, &err);
        QVERIFY2(err.isEmpty(), qPrintable(err));
        QCOMPARE(reloaded.pages.size(), 1);
        QCOMPARE(reloaded.pages[0].nodes.size(), 1);
        QCOMPARE(reloaded.pages[0].nodes[0].label, QString("R1"));
    }

    // R-009 & R-011 & R-013: read-only open_file requires fileRoot, attach rejects
    // NUL/control chars, and style colors reject draw.io injection payloads.
    void hardenedToolsAndConfinePath()
    {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const QString nonExistentRoot = tmp.filePath("does-not-exist-yet");
        QString err;
        // createRoot=false must not create the root directory on disk.
        QVERIFY(McpEngine::confinePath(nonExistentRoot, "a.netd", &err, false).isEmpty());
        QVERIFY(!QDir(nonExistentRoot).exists());
        // NUL byte in path rejected.
        QVERIFY(McpEngine::confinePath(tmp.path(), QStringLiteral("a") + QChar('\0') + QStringLiteral(".netd"), &err).isEmpty());
#ifndef Q_OS_WIN
        // Dangling symlink inside root pointing outside root must be rejected.
        const QString root = tmp.filePath("jail");
        QVERIFY(QDir().mkpath(root));
        QVERIFY(QFile::link(tmp.filePath("not-created-yet.svg"), root + "/dangling.svg"));
        QVERIFY(McpEngine::confinePath(root, "dangling.svg", &err).isEmpty());
#endif

        // Read-only open_file refused when fileRoot is empty.
        McpHost h = host();
        h.open = [](const QString &, Drawing &) { return QString(); };
        McpEngine e(h);
        Drawing d;
        const QJsonObject roOpen = e.handle(
            QJsonObject{{"jsonrpc", "2.0"}, {"id", 99}, {"method", "tools/call"},
                        {"params", QJsonObject{{"name", "open_file"}, {"arguments", QJsonObject{{"path", "x.netd"}}}}}},
            d, nullptr, true);
        QVERIFY(roOpen.value("result").toObject().value("isError").toBool());

        // attach rejects NUL bytes in attachment name; connect rejects invalid color.
        call(e, d, "add_device", {{"label", "R1"}, {"shape", "router"}});
        call(e, d, "add_device", {{"label", "R2"}, {"shape", "router"}});
        const QString nulName = QStringLiteral("p.bat") + QChar('\0') + QStringLiteral(".txt");
        QVERIFY(call(e, d, "attach", {{"id", "R1"}, {"name", nulName}, {"content", "echo hi"}}).value("isError").toBool());
        QVERIFY(call(e, d, "connect", {{"from", "R1"}, {"to", "R2"}, {"color", "#000000;html=1"}}).value("isError").toBool());
    }


    void labelsOnTwoLines()
    {
        McpEngine e(host());
        Drawing d;
        d.pages << Document();
        call(e, d, "add_device", {{"label", "NanoT4-1"}, {"shape", "router"}});
        call(e, d, "add_device", {{"label", "NanoT4-2\n50.209"}, {"shape", "router"}});
        McpEngine::Change ch;
        call(e, d, "update_device", {{"id", "NanoT4-1"}, {"label", "NanoT4-1\n50.208"}}, &ch);
        QCOMPARE(d.pages[0].nodes[0].label, QString("NanoT4-1\n50.208"));
        QCOMPARE(oneLine(d.pages[0].nodes[0].label), QString("NanoT4-1 50.208"));

        // Still found by its name, by the whole label and by the label on one line.
        for (const char *ref : {"NanoT4-1", "nanot4-1\n50.208", "NanoT4-1 50.208"})
            QVERIFY2(!call(e, d, "get_item", {{"id", ref}}).value("isError").toBool(), ref);
        QVERIFY(!call(e, d, "connect", {{"from", "NanoT4-1"}, {"to", "NanoT4-2"}}).value("isError").toBool());

        // A whole label wins over a first line; two equal first lines are not guessed.
        call(e, d, "add_device", {{"label", "NanoT4-1"}, {"shape", "switch"}});
        call(e, d, "update_device", {{"id", "NanoT4-1"}, {"x", 777}, {"y", 0}});
        QCOMPARE(d.pages[0].nodes[2].pos.x(), 777.0);
        call(e, d, "update_device", {{"id", "NanoT4-1"}, {"label", "NanoT4-1\nspare"}});
        QVERIFY(call(e, d, "get_item", {{"id", "NanoT4-1"}}).value("isError").toBool());
    }
};

QTEST_GUILESS_MAIN(TestMcp)
#include "test_mcp.moc"
