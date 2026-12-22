// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/Csv.h"
#include "core/Layout.h"
#include "core/NetworkData.h"

#include <QTest>

using namespace netd;

class TestNetwork : public QObject {
    Q_OBJECT

    static Node node(const QString &id, const QString &label, const QString &stencil = "generic/router")
    {
        Node n;
        n.id = id;
        n.label = label;
        n.stencilId = stencil;
        return n;
    }

private slots:
    void attachmentsAndRelations()
    {
        Node fw = node("fw", "FW1", "generic/firewall");
        Node nas = node("nas", "NAS", "generic/server");
        const QByteArray cfg("hostname FW1\ninterface port1\n ip 203.0.113.2/30\n");
        QByteArray png("\x89PNG\r\n\x1a\n\0\0\0", 11);
        setAttachments(fw.properties, {{"fw1.conf", {}, cfg, "backup"},
                                       {"photo.png", {}, png, {}},
                                       {"Datasheet", "https://example.com/fg60f", {}, "vendor"}});
        setRelations(nas.properties, {{"depends on", "fw", "uplink"}, {"x", "", ""}});
        QCOMPARE(relationsOf(nas.properties).size(), 1);   // empty target dropped
        QVERIFY(isStructuredKey("attachments") && isStructuredKey("relations") && !isStructuredKey("rack"));

        Drawing d;
        Document page;
        page.nodes << fw << nas;
        d.pages << page;
        // Survives a save/load round trip (embedded data as base64).
        const Drawing back = Drawing::fromJson(d.toJson());
        const QList<Attachment> att = attachmentsOf(back.pages[0].nodes[0].properties);
        QCOMPARE(att.size(), 3);
        QCOMPARE(att[0].data, cfg);
        QCOMPARE(att[1].data, png);
        QVERIFY(att[0].isText());
        QVERIFY(!att[1].isText());
        QVERIFY(!att[2].isFile());
        QCOMPARE(relationsOf(back.pages[0].nodes[1].properties).first().target, QString("fw"));

        // Search finds text inside embedded configs, link addresses and relations.
        auto where = [&](const QString &q) {
            QStringList w;
            for (const SearchHit &h : searchDrawing(back, q))
                w << h.title + "|" + h.where;
            return w;
        };
        QCOMPARE(where("203.0.113.2"), QStringList({"FW1|File \"fw1.conf\""}));
        QCOMPARE(where("example.com"), QStringList({"FW1|Link \"Datasheet\""}));
        QCOMPARE(where("FW1 uplink").size(), 0);
        QCOMPARE(where("depends on"), QStringList({"NAS|Relation"}));
        QCOMPARE(where("PNG").size(), 1);   // the file name only, not the binary content

        // Not exported as custom columns.
        const QList<QStringList> inv = deviceInventory(back, [](const QString &s) { return s; });
        QVERIFY(!inv.first().contains("attachments"));
        QVERIFY(!inv.first().contains("relations"));
    }

    void csvRoundTrip()
    {
        const QList<QStringList> rows{{"name", "note"}, {"R1", "a;b"}, {"S\"1", "line1\nline2"}, {"", ""}};
        const QString text = writeCsv(rows, ';');
        const CsvTable t = parseCsv(QChar(0xfeff) + text);
        QCOMPARE(t.header, QStringList({"name", "note"}));
        QCOMPARE(t.rows.size(), 3);
        QCOMPARE(t.rows[0], QStringList({"R1", "a;b"}));
        QCOMPARE(t.rows[1], QStringList({"S\"1", "line1\nline2"}));
        QCOMPARE(t.column({"NOTE"}), 1);
        QCOMPARE(guessSeparator("a,b,c"), QChar(','));
        QCOMPARE(guessSeparator("a;b;c,d"), QChar(';'));
        QCOMPARE(guessSeparator("a\tb"), QChar('\t'));
    }

    void interfacesStoredInProperties()
    {
        QVariantMap p;
        setInterfaces(p, {{"Gi0/1", "10.0.0.1/24", "10", "uplink"}, {}});
        QCOMPARE(interfacesOf(p).size(), 1);
        QCOMPARE(interfacesOf(p)[0].ip, QString("10.0.0.1/24"));
        setInterfaces(p, {});
        QVERIFY(!p.contains("interfaces"));
    }

    void searchFindsFieldsAndNotes()
    {
        Drawing d;
        Document p;
        p.pageName = "Core";
        Node r = node("r", "R1");
        r.properties.insert("serial", "FTX1234");
        setInterfaces(r.properties, {{"Gi0/0", "192.168.1.1/24", "", ""}});
        r.notes = {{"running-config", "hostname R1\ninterface Gi0/0\n ip address 192.168.1.1"}};
        p.nodes = {r, node("s", "SW-1", "generic/switch")};
        Link l;
        l.id = "l";
        l.fromNode = "r";
        l.toNode = "s";
        l.properties.insert("vlan", "42");
        p.links = {l};
        d.pages = {p};
        QCOMPARE(searchDrawing(d, "ftx").size(), 1);
        QCOMPARE(searchDrawing(d, "ftx")[0].where, QString("serial"));
        const QList<SearchHit> ip = searchDrawing(d, "192.168.1.1");
        QCOMPARE(ip.size(), 2);   // interface table and note body
        const QList<SearchHit> vlan = searchDrawing(d, "42");
        QCOMPARE(vlan.size(), 1);
        QCOMPARE(vlan[0].kind, QString("link"));
        QCOMPARE(vlan[0].title, QString("R1 – SW-1"));
        QVERIFY(searchDrawing(d, "  ").isEmpty());
    }

    void inventoryHasCustomColumns()
    {
        Drawing d;
        Document p;
        p.pageName = "Core";
        Node r = node("r", "R1");
        r.properties.insert("mgmtIp", "10.0.0.1");
        r.properties.insert("rack", "A3");
        p.nodes = {r, node("s", "SW-1", "generic/switch")};
        Link l;
        l.id = "l";
        l.fromNode = "r";
        l.toNode = "s";
        l.properties.insert("fromIf", "Gi0/1");
        p.links = {l};
        Document bg;
        bg.isBackground = true;
        bg.nodes = {node("x", "Logo")};
        d.pages = {p, bg};
        const auto devs = deviceInventory(d, [](const QString &id) { return id.section('/', 1); });
        QCOMPARE(devs.size(), 3);   // header + 2, background page left out
        QCOMPARE(devs[0].last(), QString("rack"));
        QCOMPARE(devs[1][2], QString("router"));
        QCOMPARE(devs[1][6], QString("10.0.0.1"));
        QCOMPARE(devs[1][8], QString("1"));
        QCOMPARE(devs[1].last(), QString("A3"));
        const auto links = linkInventory(d);
        QCOMPARE(links.size(), 2);
        QCOMPARE(links[1][1], QString("R1"));
        QCOMPARE(links[1][2], QString("Gi0/1"));
    }

    void ipCheck()
    {
        Drawing d;
        Document p1, p2;
        Node a = node("a", "A");
        a.properties.insert("mgmtIp", "10.0.0.1");
        setInterfaces(a.properties, {{"vlan1", "10.0.0.1/24", "", ""}});   // same device: not a duplicate
        Node b = node("b", "B");
        setInterfaces(b.properties, {{"eth0", "10.0.0.1/24", "", ""}, {"eth1", "300.1.1.1", "", ""}});
        p1.nodes = {a};
        p2.nodes = {b};
        d.pages = {p1, p2};
        const QList<IpIssue> issues = checkIpAddresses(d);
        QCOMPARE(issues.size(), 2);
        QVERIFY(issues[0].duplicate);
        QCOMPARE(issues[0].ip, QString("10.0.0.1"));
        QCOMPARE(issues[0].uses.size(), 2);
        QCOMPARE(issues[0].uses[1].page, 1);
        QVERIFY(!issues[1].duplicate);
        QCOMPARE(issues[1].ip, QString("300.1.1.1"));
    }

    void importFromCsv()
    {
        const CsvTable dev = parseCsv("nome;tipo;ip;rack\nFW;firewall;10.0.0.254;R1\nSW1;switch;;R1\n;;;\nPC;pc;;\n");
        const CsvTable lnk = parseCsv("from,to,fromIf,toIf,vlan\nfw,SW1,port1,Gi0/1,\nSW1,PC,Gi0/2,,20\nSW1,NOPE,,,\n");
        QStringList warnings;
        const Document doc = importCsv(dev, lnk, [](const QString &t) { return "generic/" + t.toLower(); }, &warnings);
        QCOMPARE(doc.nodes.size(), 3);
        QCOMPARE(doc.nodes[0].stencilId, QString("generic/firewall"));
        QCOMPARE(doc.nodes[0].properties.value("mgmtIp").toString(), QString("10.0.0.254"));
        QCOMPARE(doc.nodes[0].properties.value("rack").toString(), QString("R1"));
        QCOMPARE(doc.links.size(), 2);
        QCOMPARE(doc.links[0].properties.value("fromIf").toString(), QString("port1"));
        QCOMPARE(doc.links[1].properties.value("vlan").toString(), QString("20"));
        QCOMPARE(warnings.size(), 2);   // nameless row, unknown device
    }

    void layoutPutsTiersInOrder()
    {
        QCOMPARE(typeRank("generic/cloud"), 0);
        QCOMPARE(typeRank("Firewall"), 1);
        QCOMPARE(typeRank("generic/router"), 2);
        QCOMPARE(typeRank("generic/switch"), 3);
        QCOMPARE(typeRank("generic/pc"), 4);
        const QList<LayoutNode> nodes{{"pc1", {64, 64}, 4}, {"sw", {80, 46}, 3}, {"inet", {64, 64}, 0},
                                      {"fw", {64, 64}, 1}, {"pc2", {64, 64}, 4}, {"lone", {64, 64}, 4}};
        const QList<QPair<QString, QString>> edges{{"inet", "fw"}, {"fw", "sw"}, {"sw", "pc1"}, {"sw", "pc2"}};
        const QHash<QString, QPointF> p = layeredLayout(nodes, edges, QPointF(100, 50));
        QCOMPARE(p.size(), 6);
        QCOMPARE(p["inet"].y(), 50.0);
        QVERIFY(p["fw"].y() > p["inet"].y());
        QVERIFY(p["sw"].y() > p["fw"].y());
        QVERIFY(p["pc1"].y() > p["sw"].y());
        QCOMPARE(p["pc1"].y(), p["pc2"].y());
        QVERIFY(qAbs(p["pc1"].x() - p["pc2"].x()) >= 64);
        // Centred: the firewall sits above the middle of the two PCs.
        QVERIFY(qAbs((p["fw"].x() + 32) - ((p["pc1"].x() + p["pc2"].x()) / 2 + 32)) < 1);
        QVERIFY(p["lone"].x() > p["pc2"].x());   // unconnected devices go to the side
    }

    // Cells that a spreadsheet would run as formulas stay text.
    void csvFormulas()
    {
        const QString text = writeCsv({{"=cmd|' /C calc'!A0", "+1", "@SUM(A1)", "-1", "-5.5", "-x", "-", "ok"}}, ',');
        QCOMPARE(text, QString("'=cmd|' /C calc'!A0,'+1,'@SUM(A1),-1,-5.5,'-x,-,ok\r\n"));
    }

    void ipPrefixChecked()
    {
        Drawing d;
        Document p;
        Node n;
        n.id = "n1";
        n.label = "R1";
        setInterfaces(n.properties, {Interface{"a", "10.0.0.1/24", {}, {}}, Interface{"b", "10.0.0.2/999", {}, {}},
                                     Interface{"c", "10.0.0.3/foo", {}, {}}, Interface{"d", "fd00::1/64", {}, {}},
                                     Interface{"e", "fd00::2/129", {}, {}}});
        p.nodes << n;
        d.pages << p;
        QStringList bad;
        for (const IpIssue &i : checkIpAddresses(d))
            if (!i.duplicate) bad << i.ip;
        bad.sort();
        QCOMPARE(bad, QStringList({"10.0.0.2/999", "10.0.0.3/foo", "fd00::2/129"}));
    }

    // R-019, R-022: what a double-click on an attached file may open, and as what.
    void attachmentNamesToOpen()
    {
        auto opened = [](const QString &name, const QByteArray &data = "hello", bool *program = nullptr) {
            return attachmentOpenName(Attachment{name, {}, data, {}}, program);
        };
        const QByteArray binary("\x00\x01\x02", 3);
        for (const char *ok : {"note.txt", "datasheet.PDF", "report.docx", "net.vsdx", "dir.v2.json"})
            QCOMPARE(opened(ok, binary), QString(ok));
        // Never a program, whatever the length: the name written is the one checked.
        for (int n = 80; n < 130; ++n) {
            QVERIFY(opened(QString(n, 'A') + ".bat.txt").endsWith(".txt"));
            QVERIFY(opened(QString(n, 'A') + ".bat").isEmpty());
            QVERIFY(opened(QString(n, 'A') + ".exe." + QString(20, 'b'), binary).isEmpty());
        }
        bool program = false;
        for (const QString &bad : {QString("run.BAT"), QString("macro.docm"), QString("old.doc"), QString("page.html"),
                                   QString("run.bat "), QString("run.exe."), QString("run.exe::$DATA"),
                                   QString("x/run.ps1")}) {
            QVERIFY2(opened(bad, "echo hi", &program).isEmpty(), qPrintable(bad));
            QVERIFY2(program, qPrintable(bad));
        }
        QVERIFY(opened(QString("run.bat") + QChar('\0') + ".txt", "echo hi").endsWith(".txt"));
        // Text without a known extension opens as a text copy; unknown binaries do not.
        QCOMPARE(opened("running-config"), QString("running-config.txt"));
        QCOMPARE(opened("router.rsc"), QString("router.rsc.txt"));
        QCOMPARE(opened("backup 10:30.txt"), QString("backup 10_30.txt"));
        QVERIFY(opened("firmware.xyz", binary, &program).isEmpty());
        QVERIFY(!program);
    }

    void csvFormulasStayText()
    {
        for (const char *bad : {"=1+1", "  =1+1", "\n@SUM(A1)", "+39 02", "-cmd", " -1+1", "\uFF1D1+1"}) {
            const CsvTable t = parseCsv(writeCsv({{"h"}, {QString::fromUtf8(bad)}}, ','));
            QVERIFY2(t.rows.value(0).value(0).startsWith('\''), bad);
        }
        for (const char *good : {"-5", "a=b", "10.0.0.1", "-"}) {
            const CsvTable t = parseCsv(writeCsv({{"h"}, {QString::fromUtf8(good)}}, ','));
            QCOMPARE(t.rows.value(0).value(0), QString::fromUtf8(good));
        }
    }

    void shortAddressesAreMistakes()
    {
        Drawing d;
        Document p;
        for (const char *ip : {"10.1", "167772161", "10.0.0.7", "fe80::1"}) {
            Node n = node(ip, ip);
            n.properties.insert("mgmtIp", ip);
            p.nodes << n;
        }
        d.pages = {p};
        const QList<IpIssue> issues = checkIpAddresses(d);
        QCOMPARE(issues.size(), 2);
        QVERIFY(!issues[0].duplicate && !issues[1].duplicate);
    }
};

QTEST_GUILESS_MAIN(TestNetwork)
#include "test_network.moc"
