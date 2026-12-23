// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/Exchange.h"
#include "core/NetworkData.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTest>
#include <QUrl>
#include <QXmlStreamReader>

#include "miniz.h"

using namespace netd;

class TestExchange : public QObject {
    Q_OBJECT

    static ShapeInfo shape(const QString &id)
    {
        ShapeInfo s;
        s.name = id.section('/', 1);
        s.svg = "<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 10 10'><rect width='10' height='10'/></svg>";
        s.png = QByteArray("\x89PNG\r\n\x1a\n", 8);
        s.ports = {{0.5, 0}, {1, 0.5}, {0.5, 1}, {0, 0.5}};
        return s;
    }

    static Drawing sample()
    {
        Drawing d;
        d.title = "Office";
        Document p;
        p.pageId = "p1";
        p.pageName = "Rete";
        p.layers << Layer{"l1", "Fisico", true, false, true} << Layer{"l2", "Gestione", false, false, true};
        Node fw;
        fw.id = "fw";
        fw.stencilId = "generic/firewall";
        fw.label = "FW1";
        fw.pos = {100, 50};
        fw.properties = {{"vendor", "Fortinet"}, {"model", "FortiGate 60F"}, {"mgmtIp", "10.0.0.1"}, {"rack", "A1"}};
        setInterfaces(fw.properties, {{"port1", "203.0.113.2/30", "", "WAN"}, {"port2", "192.168.1.1/24", "10", "LAN"}});
        setAttachments(fw.properties, {{"fw.conf", {}, "config system\n", "backup"}, {"Docs", "https://example.com", {}, {}}});
        fw.notes << Note{"Runbook", "# Riavvio\n1. salva"};
        fw.layer = "l1";
        Node sw;
        sw.id = "sw";
        sw.stencilId = "generic/switch";
        sw.label = "SW-Core";
        sw.pos = {100, 250};
        sw.size = {80, 46};
        sw.properties = {{"vendor", "Arista"}};
        setRelations(sw.properties, {{"protected by", "fw", ""}});
        Node pc;
        pc.id = "pc";
        pc.stencilId = "generic/pc";
        pc.label = "PC-01";
        pc.pos = {300, 400};
        Node inet;
        inet.id = "inet";
        inet.stencilId = "generic/cloud";
        inet.label = "Internet";
        inet.pos = {100, -150};
        p.nodes << fw << sw << pc << inet;
        Link l1;
        l1.id = "l1";
        l1.fromNode = "fw";
        l1.fromPort = 2;
        l1.toNode = "sw";
        l1.toPort = 0;
        l1.label = "trunk";
        l1.properties = {{"fromIf", "port2"}, {"toIf", "Et1"}, {"speed", "10G"}};
        l1.notes << Note{"Cavo", "patch 12"};
        Link l2;
        l2.id = "l2";
        l2.fromNode = "sw";
        l2.toNode = "pc";
        l2.waypoints << QPointF(140, 430);
        l2.style.dash = "dash";
        Link l3;
        l3.id = "l3";
        l3.fromNode = "inet";
        l3.toNode = "fw";
        p.links << l1 << l2 << l3;
        Annotation box = makeAnnotation("container");
        box.rect = {60, 200, 400, 300};
        box.text = "VLAN 10";
        Annotation txt = makeAnnotation("text");
        txt.rect = {400, 40, 160, 40};
        txt.text = "Sede di Milano";
        p.annotations << box << txt;
        d.pages << p;
        Document p2;
        p2.pageId = "p2";
        p2.pageName = "Piano 2";
        Node ap;
        ap.id = "ap";
        ap.stencilId = "generic/access-point";
        ap.label = "AP-2";
        p2.nodes << ap;
        d.pages << p2;
        return d;
    }

private slots:
    void notes()
    {
        const Drawing d = sample();
        const QString md = notesMarkdown(d);
        QVERIFY(md.startsWith("# Office"));
        QVERIFY(md.contains("## FW1\n\n### Runbook\n\n# Riavvio"));
        QVERIFY(md.contains("### Cavo\n\npatch 12"));
        const auto files = notesFiles(d);
        QCOMPARE(files.size(), 2);
        QVERIFY(files.contains("Rete/FW1 - Runbook.txt"));
        QCOMPARE(safeFileName("a/b:c?"), QString("a_b_c_"));
    }

    void drawioRoundTrip()
    {
        const Drawing d = sample();
        const QByteArray xml = exportDrawio(d, shape);
        QXmlStreamReader check(xml);
        while (!check.atEnd()) check.readNext();
        QVERIFY2(!check.hasError(), qPrintable(check.errorString()));
        QVERIFY(xml.contains("image=data:image/svg+xml,"));
        QVERIFY(xml.contains("exitX=0.5;exitY=1;"));
        QVERIFY(xml.contains("vendor=\"Fortinet\""));

        const Drawing back = importDrawio(xml, [](const QString &) { return QString(); });
        QCOMPARE(back.pages.size(), 2);
        const Document &p = back.pages[0];
        QCOMPARE(p.pageName, QString("Rete"));
        QCOMPARE(p.layers.size(), 2);
        QCOMPARE(p.nodes.size(), 4);
        QCOMPARE(p.links.size(), 3);
        QCOMPARE(p.annotations.size(), 2);
        const Node &fw = p.nodes[0];
        QCOMPARE(fw.id, QString("fw"));
        QCOMPARE(fw.stencilId, QString("generic/firewall"));
        QCOMPARE(fw.pos, QPointF(100, 50));
        QCOMPARE(fw.layer, QString("l1"));
        QCOMPARE(fw.notes.first().body, QString("# Riavvio\n1. salva"));
        QCOMPARE(interfacesOf(fw.properties).size(), 2);
        QCOMPARE(attachmentsOf(fw.properties).first().data, QByteArray("config system\n"));
        QCOMPARE(relationsOf(p.nodes[1].properties).first().target, QString("fw"));
        const Link &l1 = p.links[0];
        QCOMPARE(l1.fromNode, QString("fw"));
        QCOMPARE(l1.fromPort, 2);
        QCOMPARE(l1.label, QString("trunk"));
        QCOMPARE(l1.properties.value("speed").toString(), QString("10G"));
        QCOMPARE(p.links[1].waypoints, QList<QPointF>{QPointF(140, 430)});
        QCOMPARE(p.links[1].style.dash, QString("dash"));
        QCOMPARE(back.pages[1].nodes.first().label, QString("AP-2"));
    }

    void drawioDrawings()
    {
        Drawing d;
        Document p;
        Annotation star = makeAnnotation("shape");
        star.shape = "star";
        star.rotation = 90;
        star.rect = {10, 10, 80, 80};
        star.style.fillOpacity = 0.25;
        Annotation line = makeAnnotation("path");
        line.rect = {0, 200, 100, 50};
        line.points = {{0, 0}, {100, 0}, {100, 50}};
        line.style.arrowEnd = "open";
        line.z = -3;   // behind: written before the rest
        p.annotations << star << line;
        d.pages << p;
        const QByteArray xml = exportDrawio(d, shape);
        QXmlStreamReader check(xml);
        while (!check.atEnd()) check.readNext();
        QVERIFY2(!check.hasError(), qPrintable(check.errorString()));
        QVERIFY(xml.contains("shape=mxgraph.basic.star;rotation=90;"));
        QVERIFY(xml.contains("fillOpacity=25;"));
        QVERIFY(xml.contains("endArrow=open;"));
        QVERIFY(xml.contains("as=\"sourcePoint\""));
        QVERIFY(xml.indexOf("a-" + line.id.toUtf8()) < xml.indexOf("a-" + star.id.toUtf8()));
        const Drawing back = importDrawio(xml, [](const QString &) { return QString(); });
        const QList<Annotation> &a = back.pages[0].annotations;
        QCOMPARE(a.size(), 2);
        bool starOk = false, lineOk = false;
        for (const Annotation &x : a) {
            starOk |= x.kind == "shape" && x.shape == "star" && x.rotation == 90 && x.style.fillOpacity == 0.25;
            lineOk |= x.kind == "path" && x.points == line.points && x.style.arrowEnd == "open";
        }
        QVERIFY(starOk);
        QVERIFY(lineOk);
    }

    void drawioForeign()
    {
        // A diagram as draw.io saves it: compressed, html labels, a group with
        // a child, an edge label as child vertex, a Cisco router.
        const QByteArray model =
            "<mxGraphModel><root><mxCell id=\"0\"/><mxCell id=\"1\" parent=\"0\"/>"
            "<mxCell id=\"r1\" value=\"&lt;b&gt;R1&lt;/b&gt;&lt;br&gt;edge\" style=\"shape=mxgraph.cisco.routers.router;html=1;\" vertex=\"1\" parent=\"1\">"
            "<mxGeometry x=\"10\" y=\"20\" width=\"60\" height=\"40\" as=\"geometry\"/></mxCell>"
            "<mxCell id=\"g\" value=\"Sede\" style=\"swimlane;\" vertex=\"1\" parent=\"1\">"
            "<mxGeometry x=\"200\" y=\"100\" width=\"300\" height=\"200\" as=\"geometry\"/></mxCell>"
            "<object id=\"s1\" label=\"SW1\" serial=\"ABC\"><mxCell style=\"rounded=1;\" vertex=\"1\" parent=\"g\">"
            "<mxGeometry x=\"20\" y=\"40\" width=\"80\" height=\"40\" as=\"geometry\"/></mxCell></object>"
            "<mxCell id=\"t\" value=\"just text\" style=\"text;html=1;\" vertex=\"1\" parent=\"1\">"
            "<mxGeometry x=\"0\" y=\"300\" width=\"100\" height=\"30\" as=\"geometry\"/></mxCell>"
            "<mxCell id=\"e\" style=\"edgeStyle=orthogonalEdgeStyle;\" edge=\"1\" parent=\"1\" source=\"r1\" target=\"s1\">"
            "<mxGeometry relative=\"1\" as=\"geometry\"><Array as=\"points\"><mxPoint x=\"100\" y=\"40\"/></Array></mxGeometry></mxCell>"
            "<mxCell id=\"el\" value=\"Gi0/1\" style=\"edgeLabel;\" vertex=\"1\" connectable=\"0\" parent=\"e\">"
            "<mxGeometry relative=\"1\" as=\"geometry\"/></mxCell>"
            "</root></mxGraphModel>";
        const QByteArray encoded = QUrl::toPercentEncoding(QString::fromUtf8(model));
        size_t len = 0;
        void *z = tdefl_compress_mem_to_heap(encoded.constData(), size_t(encoded.size()), &len, 128);
        QVERIFY(z);
        const QByteArray compressed = QByteArray(static_cast<const char *>(z), qsizetype(len)).toBase64();
        mz_free(z);
        const QByteArray file = "<mxfile><diagram id=\"x\" name=\"Pagina-1\">" + compressed + "</diagram></mxfile>";

        QStringList asked;
        const Drawing d = importDrawio(file, [&asked](const QString &s) {
            asked << s;
            if (s.contains("router")) return QString("generic/router");
            if (s.contains("SW1")) return QString("generic/switch");
            return QString();
        });
        QCOMPARE(d.pages.size(), 1);
        const Document &p = d.pages[0];
        QCOMPARE(p.pageName, QString("Pagina-1"));
        QCOMPARE(p.nodes.size(), 2);
        QCOMPARE(p.nodes[0].label, QString("R1\nedge"));
        QCOMPARE(p.nodes[0].stencilId, QString("generic/router"));
        QCOMPARE(p.nodes[1].pos, QPointF(220, 140));   // inside the group: offset by its position
        QCOMPARE(p.nodes[1].properties.value("serial").toString(), QString("ABC"));
        QCOMPARE(p.links.size(), 1);
        QCOMPARE(p.links[0].label, QString("Gi0/1"));
        QCOMPARE(p.links[0].waypoints.size(), 1);
        QCOMPARE(p.annotations.size(), 2);   // the group as a container, the text
        bool container = false, text = false;
        for (const Annotation &a : p.annotations) {
            container |= a.kind == "container" && a.text == "Sede";
            text |= a.kind == "text" && a.text == "just text";
        }
        QVERIFY(container && text);
    }

    void vsdx()
    {
        QString err;
        const QByteArray data = exportVsdx(sample(), shape, &err);
        QVERIFY2(!data.isEmpty(), qPrintable(err));
        mz_zip_archive zip{};
        QVERIFY(mz_zip_reader_init_mem(&zip, data.constData(), size_t(data.size()), 0));
        QStringList names;
        for (mz_uint i = 0; i < mz_zip_reader_get_num_files(&zip); ++i) {
            char name[256];
            mz_zip_reader_get_filename(&zip, i, name, sizeof name);
            names << QString::fromUtf8(name);
        }
        for (const char *part : {"[Content_Types].xml", "_rels/.rels", "visio/document.xml", "visio/pages/pages.xml",
                                 "visio/pages/page1.xml", "visio/pages/page2.xml", "visio/pages/_rels/page1.xml.rels",
                                 "visio/media/image1.png"})
            QVERIFY2(names.contains(part), part);
        size_t len = 0;
        void *p = mz_zip_reader_extract_file_to_heap(&zip, "visio/pages/page1.xml", &len, 0);
        const QByteArray page(static_cast<const char *>(p), qsizetype(len));
        mz_free(p);
        mz_zip_reader_end(&zip);
        QXmlStreamReader x(page);
        int shapes = 0, connects = 0;
        while (!x.atEnd()) {
            x.readNext();
            if (x.isStartElement() && x.name() == QLatin1String("Shape")) ++shapes;
            if (x.isStartElement() && x.name() == QLatin1String("Connect")) ++connects;
        }
        QVERIFY2(!x.hasError(), qPrintable(x.errorString()));
        QCOMPARE(shapes, 4 + 3 + 2);
        QCOMPARE(connects, 6);
        QVERIFY(page.contains("Connections.X3"));   // glued to the bottom point of FW1
        QVERIFY(page.contains("FortiGate 60F"));    // Shape Data
    }

    void labs()
    {
        const Drawing d = sample();
        const QString clab = exportContainerlab(d, shape, "Office Lab");
        QVERIFY(clab.contains("name: office-lab"));
        QVERIFY(clab.contains("    fw1:\n      kind: fortinet_fortigate"));
        QVERIFY(clab.contains("    sw1:\n      kind: arista_ceos") || clab.contains("    sw-core:\n      kind: arista_ceos"));
        QVERIFY(clab.contains("endpoints: [\"fw1:eth1\", \"sw-core:eth1\"]  # trunk port2 ↔ Et1"));

        const QJsonObject g = QJsonDocument::fromJson(exportGns3(d, shape, "Office")).object();
        QCOMPARE(g.value("type").toString(), QString("topology"));
        const QJsonArray nodes = g.value("topology").toObject().value("nodes").toArray();
        QCOMPARE(nodes.size(), 5);
        QStringList types;
        for (const QJsonValue &n : nodes) types << n.toObject().value("node_type").toString();
        QCOMPARE(types, QStringList({"qemu", "ethernet_switch", "vpcs", "nat", "qemu"}));
        QCOMPARE(g.value("topology").toObject().value("links").toArray().size(), 3);
    }

    void netbox()
    {
        const auto files = exportNetbox(sample(), shape, "Milano");
        QCOMPARE(files.size(), 8);
        auto rows = [&](const QString &name) {
            for (const auto &[n, r] : files)
                if (n.contains(name)) return r;
            return QList<QStringList>();
        };
        QCOMPARE(rows("sites")[1], QStringList({"Milano", "milano", "active"}));
        const auto devices = rows("devices");
        QCOMPARE(devices.size(), 1 + 4);   // the Internet is left out
        QCOMPARE(devices[1].mid(0, 6), QStringList({"FW1", "Firewall", "Fortinet", "FortiGate 60F", "Milano", "active"}));
        QVERIFY(devices[1][7].contains("Runbook"));
        const auto ips = rows("ip-addresses");
        QVERIFY(ips.contains(QStringList({"10.0.0.1/32", "active", "FW1", "mgmt", "true", "Management"})));
        QVERIFY(ips.contains(QStringList({"192.168.1.1/24", "active", "FW1", "port2", "false", "LAN"})));
        const auto cables = rows("cables");
        QCOMPARE(cables.size(), 1 + 2);   // not the one to the Internet
        QCOMPARE(cables[1], QStringList({"FW1", "dcim.interface", "port2", "SW-Core", "dcim.interface", "Et1", "connected", "trunk"}));
        QCOMPARE(cables[2][2], QString("port1"));   // a free name on the switch
        const auto ifaces = rows("interfaces");
        int swIfs = 0;
        for (const QStringList &r : ifaces) swIfs += r[0] == "SW-Core";
        QCOMPARE(swIfs, 2);
    }

    // Security audit: a file whose cells are their own parents must not hang or crash.
    void drawioCyclicParents()
    {
        const QByteArray xml = R"(<mxfile><diagram name="P"><mxGraphModel><root>
            <mxCell id="0"/><mxCell id="1" parent="0"/>
            <mxCell id="a" value="A" vertex="1" parent="b"><mxGeometry x="10" y="10" width="40" height="40" as="geometry"/></mxCell>
            <mxCell id="b" value="B" vertex="1" parent="a"><mxGeometry x="20" y="20" width="40" height="40" as="geometry"/></mxCell>
            <mxCell id="c" value="C" vertex="1" parent="c"><mxGeometry x="30" y="30" width="40" height="40" as="geometry"/></mxCell>
            </root></mxGraphModel></diagram></mxfile>)";
        const Drawing d = importDrawio(xml, [](const QString &) { return QString(); });
        QCOMPARE(d.pages.size(), 1);
    }

    // A compressed diagram that unpacks to far more than the ceiling is refused.
    void drawioDecompressionBomb()
    {
        const QByteArray huge(80 * 1024 * 1024, 'A');
        size_t len = 0;
        void *packed = tdefl_compress_mem_to_heap(huge.constData(), size_t(huge.size()), &len, 0);
        QVERIFY(packed);
        const QByteArray b64 = QByteArray(static_cast<const char *>(packed), qsizetype(len)).toBase64();
        mz_free(packed);
        const QByteArray xml = "<mxfile><diagram name=\"P\">" + b64 + "</diagram></mxfile>";
        QString err;
        const Drawing d = importDrawio(xml, [](const QString &) { return QString(); }, &err);
        QVERIFY(d.pages.isEmpty() || d.pages.first().nodes.isEmpty());
    }

    // Text from the drawing never starts a new line of YAML.
    void containerlabNoInjection()
    {
        Drawing d = sample();
        d.title = "Lab\nexec: rm -rf /";
        d.pages[0].nodes[0].label = "R1\"\n  binds: [\"/:/host\"]";
        d.pages[0].links[0].label = "uplink\n    cmd: evil";
        const QString clab = exportContainerlab(d, shape, "Office Lab");
        for (const QString &line : clab.split('\n')) {
            QVERIFY2(!line.trimmed().startsWith("exec:"), qPrintable(line));
            QVERIFY2(!line.trimmed().startsWith("binds:"), qPrintable(line));
            QVERIFY2(!line.trimmed().startsWith("cmd:"), qPrintable(line));
        }
        QVERIFY(clab.contains(R"(\"\n  binds)"));
    }

    void windowsDeviceNames()
    {
        QCOMPARE(safeFileName("CON"), QString("_CON"));
        QCOMPARE(safeFileName("nul.txt"), QString("_nul.txt"));
        QCOMPARE(safeFileName("com1"), QString("_com1"));
        QCOMPARE(safeFileName("console"), QString("console"));
    }

    // R-013: safeFileName must never yield ".." or trailing spaces/dots after truncation,
    // and exportDrawio must sanitize styles so html=0 cannot be overridden.
    void safeFileNameAndDrawioStyleInjection()
    {
        QCOMPARE(safeFileName(QStringLiteral("..") + QString(98, ' ') + QStringLiteral("x")), QStringLiteral("untitled"));
        QCOMPARE(safeFileName(QString(105, '.') + QStringLiteral("x")), QStringLiteral("untitled"));
        // The extension survives the cut: the name shown and the name written are the same kind of file.
        QCOMPARE(safeFileName(QString(96, 'A') + ".bat.txt"), QString(96, 'A') + ".txt");
        QCOMPARE(safeFileName(QString(300, 'A') + ".conf"), QString(95, 'A') + ".conf");
        QVERIFY(!safeFileName(QStringLiteral("foo") + QString(97, '.') + QStringLiteral("x")).endsWith('.'));
        QVERIFY(!safeFileName(QStringLiteral("foo") + QString(97, ' ') + QStringLiteral("x")).endsWith(' '));

        Drawing d = sample();
        d.pages[0].nodes[0].labelStyle.textColor = QStringLiteral("#000000;html=1;image=https://evil.example/x.png");
        d.pages[0].nodes[0].labelStyle.align = QStringLiteral("center;html=1");
        d.pages[0].nodes[0].stencilId = QStringLiteral("generic/router;html=1");
        d.pages[0].links[0].style.color = QStringLiteral("#112233;html=1");
        // Empty path annotation must not crash exportDrawio.
        Annotation badPath;
        badPath.id = "p0";
        badPath.kind = "path";
        d.pages[0].annotations << badPath;

        const QByteArray xml = exportDrawio(d, shape);
        QXmlStreamReader xr(xml);
        int cellCount = 0;
        while (!xr.atEnd()) {
            // readNext(): Qt 6.4's readNextStartElement() reads past the end of the document.
            if (xr.readNext() == QXmlStreamReader::StartElement && xr.name() == QLatin1String("mxCell")) {
                const QString style = xr.attributes().value("style").toString();
                if (!style.isEmpty()) {
                    ++cellCount;
                    QVERIFY2(!style.contains("html=1"), qPrintable(style));
                    QVERIFY2(!style.contains("https://evil.example"), qPrintable(style));
                }
            }
        }
        QVERIFY(!xr.hasError());
        QVERIFY(cellCount >= 2);
    }

    // Two field names that become the same XML name, two pages with the same id.
    void clashingNamesKeepTheXmlReadable()
    {
        Drawing d = sample();
        for (QVariantMap *props : {&d.pages[0].nodes[0].properties, &d.pages[0].links[0].properties}) {
            props->insert("Rack #1", "a");
            props->insert("Rack #2", "b");
            props->insert("Rack !1", "c");
        }
        auto readable = [](const QByteArray &xml) {
            QXmlStreamReader r(xml);
            while (!r.atEnd()) r.readNext();
            return !r.hasError();
        };
        const QByteArray xml = exportDrawio(d, shape);
        QVERIFY(readable(xml));
        const Drawing back = importDrawio(xml, [](const QString &s) { return s; }, nullptr);
        QCOMPARE(back.pages.value(0).nodes.size(), d.pages[0].nodes.size());

        Document bg;
        bg.pageId = "bg";
        bg.isBackground = true;
        d.pages << bg << bg;
        d.pages[0].backgroundPage = "bg";
        const QByteArray vsdx = exportVsdx(d, shape);
        mz_zip_archive z;
        mz_zip_zero_struct(&z);
        QVERIFY(mz_zip_reader_init_mem(&z, vsdx.constData(), size_t(vsdx.size()), 0));
        for (mz_uint i = 0; i < mz_zip_reader_get_num_files(&z); ++i) {
            mz_zip_archive_file_stat st;
            QVERIFY(mz_zip_reader_file_stat(&z, i, &st));
            const QByteArray name = st.m_filename;
            if (!name.endsWith(".xml") && !name.endsWith(".rels")) continue;
            size_t n = 0;
            void *p = mz_zip_reader_extract_to_heap(&z, i, &n, 0);
            QVERIFY(p);
            const bool ok = readable(QByteArray(static_cast<const char *>(p), qsizetype(n)));
            mz_free(p);
            QVERIFY2(ok, name.constData());
        }
        mz_zip_reader_end(&z);
    }

    void labelsOnTwoLines()
    {
        Drawing d = sample();
        Node &n = d.pages[0].nodes[0];
        n.label = "NanoT4-1\n50.208";
        n.properties.remove("hostname");
        n.notes = {Note{"Todo", "x"}};
        QCOMPARE(importDrawio(exportDrawio(d, shape), [](const QString &) { return QString(); }).pages[0].nodes[0].label,
                 n.label);
        // Titles and names are on one line.
        QVERIFY(notesMarkdown(d).contains("## NanoT4-1 50.208\n"));
        bool file = false;
        for (const QString &name : notesFiles(d).keys())
            file |= name.contains("NanoT4-1 50.208 - Todo");
        QVERIFY(file);
        QVERIFY(exportContainerlab(d, {}, "lab").contains("    nanot4-1-50-208:\n"));
        QVERIFY(exportGns3(d, {}, "lab").contains("\"NanoT4-1 50.208\""));
    }
};

QTEST_GUILESS_MAIN(TestExchange)
#include "test_exchange.moc"
