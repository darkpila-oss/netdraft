// SPDX-License-Identifier: GPL-3.0-or-later
#include <QCoreApplication>
#include "core/Exchange.h"
#include "core/NetworkData.h"
#include "core/DrawShapes.h"

#include <QHash>
#include <QHostAddress>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSet>
#include <QUrl>
#include <QUuid>
#include <QXmlStreamReader>
#include <QXmlStreamWriter>

#include "miniz.h"

namespace netd {

// --- Device classes ------------------------------------------------------------------

DeviceClass deviceClass(const Node &n, const ShapeInfo &shape)
{
    const QString t = (n.stencilId + ' ' + shape.name + ' ' + shape.group + ' ' + n.properties.value("model").toString())
                          .toLower();
    auto has = [&t](std::initializer_list<const char *> words) {
        for (const char *w : words)
            if (t.contains(QLatin1String(w)))
                return true;
        return false;
    };
    if (has({"cloud", "internet", "isp", "mpls"})) return DeviceClass::Cloud;
    if (has({"firewall", "fortigate", "palo", "asa", "utm", "ngfw", "sophos", "checkpoint"})) return DeviceClass::Firewall;
    if (has({"access-point", "access point", "wireless", "wifi", "wi-fi", "/ap", " ap "})) return DeviceClass::AccessPoint;
    if (has({"switch", "catalyst", "nexus", "procurve"})) return DeviceClass::Switch;
    if (has({"router", "gateway", "isr", "mx", "edge"})) return DeviceClass::Router;
    if (has({"server", "nas", "storage", "esx", "hyper"})) return DeviceClass::Server;
    if (has({"pc", "laptop", "desktop", "workstation", "phone", "printer", "camera", "host"})) return DeviceClass::Host;
    return DeviceClass::Other;
}

QString deviceClassName(DeviceClass c)
{
    switch (c) {
    case DeviceClass::Cloud: return QStringLiteral("Internet");
    case DeviceClass::Firewall: return QStringLiteral("Firewall");
    case DeviceClass::Router: return QStringLiteral("Router");
    case DeviceClass::Switch: return QStringLiteral("Switch");
    case DeviceClass::AccessPoint: return QStringLiteral("Access Point");
    case DeviceClass::Server: return QStringLiteral("Server");
    case DeviceClass::Host: return QStringLiteral("Host");
    case DeviceClass::Other: break;
    }
    return QStringLiteral("Device");
}

static QString nodeName(const Node &n)
{
    const QString h = n.properties.value("hostname").toString().trimmed();
    if (!h.isEmpty()) return h;
    return n.label.trimmed().isEmpty() ? n.id : oneLine(n.label).trimmed();
}

// --- Notes ------------------------------------------------------------------------------

QString safeFileName(QString s)
{
    static const QRegularExpression bad(QStringLiteral("[\\\\/:*?\"<>|\\x00-\\x1f]+"));
    s.replace(bad, QStringLiteral("_"));
    s = s.trimmed();
    if (s.size() > 100) {
        // Cut the middle, not the end: "long….bat.txt" must not become "long….bat".
        static const QRegularExpression ext(QStringLiteral("\\.[A-Za-z0-9]{1,16}$"));
        const QString suffix = ext.match(s).captured();
        s = s.left(100 - suffix.size());
        if (s.back().isHighSurrogate())
            s.chop(1);
        while (!s.isEmpty() && (s.back() == '.' || s.back().isSpace()))
            s.chop(1);
        if (!s.isEmpty())
            s += suffix;
    }
    // Strip trailing dots and spaces in a loop (truncation above may expose new ones).
    for (;;) {
        const QString prev = s;
        s = s.trimmed();
        while (s.endsWith('.')) s.chop(1);
        if (s == prev) break;
    }
    if (s.isEmpty() || s == QLatin1String(".") || s == QLatin1String(".."))
        return QStringLiteral("untitled");
    // Windows device names (also with an extension: "con.txt") are not files.
    static const QRegularExpression device(QStringLiteral("^(con|prn|aux|nul|com[0-9¹²³]|lpt[0-9¹²³])(\\..*)?$"),
                                           QRegularExpression::CaseInsensitiveOption);
    if (device.match(s).hasMatch()) s.prepend('_');
    return s;
}

static QString linkTitle(const Document &doc, const Link &l)
{
    if (!l.label.isEmpty()) return oneLine(l.label);
    QString a, b;
    for (const Node &n : doc.nodes) {
        if (n.id == l.fromNode) a = oneLine(n.label);
        if (n.id == l.toNode) b = oneLine(n.label);
    }
    return QStringLiteral("%1 – %2").arg(a, b);
}

QString notesMarkdown(const Drawing &d)
{
    QString out = QStringLiteral("# %1\n\n").arg(d.title.isEmpty() ? QStringLiteral("NetDraft") : d.title);
    for (const Document &doc : d.pages) {
        QString page;
        auto section = [&](const QString &title, const QList<Note> &notes) {
            if (notes.isEmpty()) return;
            page += QStringLiteral("## %1\n\n").arg(title);
            for (const Note &n : notes) {
                page += QStringLiteral("### %1\n\n").arg(n.title);
                page += n.body.trimmed() + QStringLiteral("\n\n");
            }
        };
        for (const Node &n : doc.nodes)
            section(n.label.isEmpty() ? n.id : oneLine(n.label), n.notes);
        for (const Link &l : doc.links)
            section(linkTitle(doc, l), l.notes);
        if (!page.isEmpty()) {
            if (d.pages.size() > 1)
                out += QStringLiteral("---\n\n# %1\n\n").arg(doc.pageName.isEmpty() ? doc.pageId : doc.pageName);
            out += page;
        }
    }
    return out;
}

QMap<QString, QByteArray> notesFiles(const Drawing &d)
{
    QMap<QString, QByteArray> out;
    for (int p = 0; p < d.pages.size(); ++p) {
        const Document &doc = d.pages[p];
        const QString dir = d.pages.size() > 1
            ? safeFileName(doc.pageName.isEmpty() ? QStringLiteral("Page %1").arg(p + 1) : doc.pageName) + '/'
            : QString();
        auto add = [&](const QString &owner, const QList<Note> &notes) {
            for (const Note &n : notes) {
                QString base = dir + safeFileName(owner + QStringLiteral(" - ") + n.title);
                QString name = base + QStringLiteral(".txt");
                for (int i = 2; out.contains(name); ++i)
                    name = base + QStringLiteral(" (%1).txt").arg(i);
                out.insert(name, n.body.toUtf8());
            }
        };
        for (const Node &n : doc.nodes)
            add(n.label.isEmpty() ? n.id : oneLine(n.label), n.notes);
        for (const Link &l : doc.links)
            add(linkTitle(doc, l), l.notes);
    }
    return out;
}

// --- draw.io export -------------------------------------------------------------------

namespace {

QString cssColor(const QString &c, const QString &fallback = QStringLiteral("none"))
{
    const QString t = c.trimmed();
    if (t.isEmpty())
        return fallback;
    if (t.compare(QLatin1String("none"), Qt::CaseInsensitive) == 0)
        return QStringLiteral("none");
    static const QRegularExpression hex(QStringLiteral("^#[0-9a-fA-F]{3}([0-9a-fA-F]{3}([0-9a-fA-F]{2})?)?$"));
    return hex.match(t).hasMatch() ? t : fallback;
}

QString safeAlign(const QString &a)
{
    if (a == QLatin1String("left") || a == QLatin1String("right"))
        return a;
    return QStringLiteral("center");
}

QString safeStyleToken(QString s)
{
    static const QRegularExpression bad(QStringLiteral("[;=\\s\\x00-\\x1f]+"));
    return s.remove(bad);
}

QString dashStyle(const QString &dash)
{
    if (dash == QLatin1String("dash")) return QStringLiteral("dashed=1;");
    if (dash == QLatin1String("dot")) return QStringLiteral("dashed=1;dashPattern=1 3;");
    if (dash == QLatin1String("dashdot")) return QStringLiteral("dashed=1;dashPattern=8 3 1 3;");
    return {};
}

QString arrowStyle(const QString &a)
{
    if (a == QLatin1String("arrow")) return QStringLiteral("block");
    if (a == QLatin1String("open")) return QStringLiteral("open");
    if (a == QLatin1String("dot")) return QStringLiteral("oval");
    return QStringLiteral("none");
}

// Containers, and drawings sent behind the devices, are written first.
bool isBehind(const Annotation &a)
{
    return a.kind == QLatin1String("container")
        || ((a.kind == QLatin1String("shape") || a.kind == QLatin1String("path")) && a.z < 0);
}

// draw.io's own shape for one of our drawing shapes (closest match).
QString drawioShapeStyle(const Annotation &a)
{
    static const QHash<QString, QString> map{
        {"roundrect", "rounded=1;arcSize=18;"}, {"ellipse", "ellipse;"}, {"triangle", "triangle;direction=north;"},
        {"diamond", "rhombus;"}, {"parallelogram", "shape=parallelogram;perimeter=parallelogramPerimeter;"},
        {"trapezoid", "shape=trapezoid;perimeter=trapezoidPerimeter;flipV=1;"},
        {"hexagon", "shape=hexagon;perimeter=hexagonPerimeter2;"}, {"octagon", "shape=mxgraph.basic.octagon2;"},
        {"pentagon", "shape=mxgraph.basic.pentagon;"}, {"star", "shape=mxgraph.basic.star;"},
        {"righttriangle", "shape=mxgraph.basic.orthogonal_triangle;"},
        {"arrow", "shape=singleArrow;arrowWidth=0.44;arrowSize=0.3;"},
        {"doublearrow", "shape=doubleArrow;arrowWidth=0.44;arrowSize=0.2;"}, {"chevron", "shape=step;perimeter=stepPerimeter;"},
        {"cross", "shape=cross;size=0.33;"}, {"cylinder", "shape=cylinder3;boundedLbl=1;"},
        {"document", "shape=document;boundedLbl=1;"}, {"cloud", "ellipse;shape=cloud;"}};
    QString st = map.value(a.shape);
    if (a.rotation) st += QStringLiteral("rotation=%1;").arg(a.rotation);
    if (a.flipH) st += QStringLiteral("flipH=1;");
    if (a.flipV && !st.contains(QLatin1String("flipV"))) st += QStringLiteral("flipV=1;");
    st += QStringLiteral("whiteSpace=wrap;html=0;");
    if (a.style.fillOpacity < 1) st += QStringLiteral("fillOpacity=%1;").arg(qRound(a.style.fillOpacity * 100));
    if (a.style.lineOpacity < 1) st += QStringLiteral("strokeOpacity=%1;").arg(qRound(a.style.lineOpacity * 100));
    return st;
}

QString textStyle(const ShapeStyle &s)
{
    QString st = QStringLiteral("fontColor=%1;fontSize=%2;align=%3;")
                     .arg(cssColor(s.textColor, QStringLiteral("#000000")))
                     .arg(qRound(s.fontSize * 96.0 / 72.0))
                     .arg(safeAlign(s.align));
    int fs = (s.bold ? 1 : 0) | (s.italic ? 2 : 0);
    if (fs) st += QStringLiteral("fontStyle=%1;").arg(fs);
    return st;
}

// XML attribute names for custom fields: letters, digits, _ - .
QString attrName(const QString &key)
{
    QString s;
    for (const QChar c : key)
        s += (c.isLetterOrNumber() || c == '_' || c == '-' || c == '.') && c.unicode() < 128 ? c : QChar('_');
    if (s.isEmpty() || !(s[0].isLetter() || s[0] == '_'))
        s.prepend('_');
    static const QSet<QString> reserved{"id", "label", "placeholders", "tooltip", "link", "netdraft"};
    if (reserved.contains(s))
        s.prepend(QStringLiteral("nd_"));
    return s;
}

// The custom fields of an object. Two keys can give the same attribute name
// ("Rack #1", "Rack #2"), and repeated attributes make the XML unreadable.
void writeFields(QXmlStreamWriter &w, const QVariantMap &properties)
{
    QSet<QString> used;
    for (auto it = properties.cbegin(); it != properties.cend(); ++it) {
        if (isStructuredKey(it.key()) || it.value().toString().isEmpty())
            continue;
        const QString base = attrName(it.key());
        QString name = base;
        for (int i = 2; used.contains(name); ++i)
            name = base + QStringLiteral("_%1").arg(i);
        used.insert(name);
        w.writeAttribute(name, it.value().toString());
    }
}

QString compactJson(const QJsonObject &o)
{
    return QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact));
}

} // namespace

QByteArray exportDrawio(const Drawing &d, const ShapeLookup &shapes)
{
    QByteArray out;
    QXmlStreamWriter w(&out);
    w.setAutoFormatting(true);
    w.writeStartDocument();
    w.writeStartElement("mxfile");
    w.writeAttribute("host", "NetDraft");
    w.writeAttribute("type", "device");
    QHash<QString, ShapeInfo> cache;
    auto shape = [&](const QString &id) -> const ShapeInfo & {
        auto it = cache.find(id);
        if (it == cache.end())
            it = cache.insert(id, shapes ? shapes(id) : ShapeInfo{});
        return *it;
    };

    for (int p = 0; p < d.pages.size(); ++p) {
        const Document &doc = d.pages[p];
        const QJsonObject pageJson = doc.pageToJson();
        w.writeStartElement("diagram");
        w.writeAttribute("id", doc.pageId.isEmpty() ? QStringLiteral("page%1").arg(p + 1) : doc.pageId);
        w.writeAttribute("name", doc.pageName.isEmpty() ? QStringLiteral("Page-%1").arg(p + 1) : doc.pageName);
        w.writeStartElement("mxGraphModel");
        for (auto [k, v] : std::initializer_list<std::pair<const char *, const char *>>{
                 {"grid", "1"}, {"gridSize", "10"}, {"guides", "1"}, {"tooltips", "1"}, {"connect", "1"},
                 {"arrows", "1"}, {"fold", "1"}, {"page", "0"}, {"pageScale", "1"}, {"math", "0"}, {"shadow", "0"}})
            w.writeAttribute(k, v);
        w.writeStartElement("root");

        // Page settings (layers, groups, guides…) ride on the root cell's data.
        QJsonObject pageMeta = pageJson;
        pageMeta.remove("nodes");
        pageMeta.remove("links");
        pageMeta.remove("annotations");
        w.writeStartElement("object");
        w.writeAttribute("label", "");
        w.writeAttribute("netdraftPage", compactJson(pageMeta));
        w.writeAttribute("id", "0");
        w.writeEmptyElement("mxCell");
        w.writeEndElement();

        // Layers: draw.io layers are the children of the root cell.
        QHash<QString, QString> layerCell;
        if (doc.layers.isEmpty()) {
            w.writeEmptyElement("mxCell");
            w.writeAttribute("id", "1");
            w.writeAttribute("parent", "0");
        } else {
            for (const Layer &l : doc.layers) {
                const QString id = QStringLiteral("layer-") + l.id;
                layerCell.insert(l.id, id);
                w.writeEmptyElement("mxCell");
                w.writeAttribute("id", id);
                w.writeAttribute("value", l.name);
                w.writeAttribute("parent", "0");
                if (!l.visible) w.writeAttribute("visible", "0");
                if (l.locked) w.writeAttribute("style", "locked=1;");
            }
        }
        const QString defaultLayer = doc.layers.isEmpty() ? QStringLiteral("1") : layerCell.value(doc.layers.first().id);
        auto parentOf = [&](const QString &layer) { return layerCell.value(layer, defaultLayer); };

        const QJsonArray jnodes = pageJson.value("nodes").toArray();
        const QJsonArray jlinks = pageJson.value("links").toArray();
        const QJsonArray janns = pageJson.value("annotations").toArray();

        auto geometry = [&](const QRectF &r) {
            w.writeEmptyElement("mxGeometry");
            w.writeAttribute("x", QString::number(r.x()));
            w.writeAttribute("y", QString::number(r.y()));
            w.writeAttribute("width", QString::number(r.width()));
            w.writeAttribute("height", QString::number(r.height()));
            w.writeAttribute("as", "geometry");
        };

        // Containers first (they sit behind), then devices, then text.
        QList<int> annOrder;
        for (int i = 0; i < doc.annotations.size(); ++i)
            if (isBehind(doc.annotations[i])) annOrder << i;
        for (int i = 0; i < doc.annotations.size(); ++i)
            if (!isBehind(doc.annotations[i])) annOrder << i;
        auto writeAnnotation = [&](int i) {
            const Annotation &a = doc.annotations[i];
            if (a.kind == QLatin1String("path")) {
                // A free line: a draw.io edge between two loose points.
                QString style = QStringLiteral("endArrow=%1;startArrow=%2;html=0;rounded=0;strokeColor=%3;strokeWidth=%4;")
                                    .arg(arrowStyle(a.closed ? QString() : a.style.arrowEnd),
                                         arrowStyle(a.closed ? QString() : a.style.arrowStart), cssColor(a.style.line))
                                    .arg(a.style.lineWidth);
                if (a.smooth) style += QStringLiteral("curved=1;");
                style += dashStyle(a.style.dash);
                QList<QPointF> pts;
                for (const QPointF &p : a.points)
                    pts << a.rect.topLeft() + p;
                if (pts.size() < 2)
                    return;
                if (a.closed)
                    pts << pts.first();
                w.writeStartElement("object");
                w.writeAttribute("label", QString());
                w.writeAttribute("netdraft", compactJson(janns[i].toObject()));
                w.writeAttribute("id", QStringLiteral("a-") + a.id);
                w.writeStartElement("mxCell");
                w.writeAttribute("style", style);
                w.writeAttribute("edge", "1");
                w.writeAttribute("parent", parentOf(a.layer));
                w.writeStartElement("mxGeometry");
                w.writeAttribute("relative", "1");
                w.writeAttribute("as", "geometry");
                auto point = [&](const QPointF &p, const char *as) {
                    w.writeEmptyElement("mxPoint");
                    w.writeAttribute("x", QString::number(p.x()));
                    w.writeAttribute("y", QString::number(p.y()));
                    if (as) w.writeAttribute("as", QLatin1String(as));
                };
                point(pts.first(), "sourcePoint");
                point(pts.last(), "targetPoint");
                if (pts.size() > 2) {
                    w.writeStartElement("Array");
                    w.writeAttribute("as", "points");
                    for (int k = 1; k + 1 < pts.size(); ++k)
                        point(pts[k], nullptr);
                    w.writeEndElement();
                }
                w.writeEndElement();   // mxGeometry
                w.writeEndElement();   // mxCell
                w.writeEndElement();   // object
                return;
            }
            QString style;
            if (a.kind == QLatin1String("shape"))
                style = drawioShapeStyle(a);
            else if (a.kind == QLatin1String("container"))
                style = QStringLiteral("rounded=1;arcSize=4;whiteSpace=wrap;html=0;verticalAlign=top;spacingLeft=8;"
                                       "container=1;collapsible=0;");
            else if (a.style.line.isEmpty() && a.style.fill.isEmpty())
                style = QStringLiteral("text;whiteSpace=wrap;html=0;verticalAlign=top;");
            else
                style = QStringLiteral("rounded=1;arcSize=6;whiteSpace=wrap;html=0;verticalAlign=top;spacingLeft=6;");
            style += QStringLiteral("fillColor=%1;strokeColor=%2;strokeWidth=%3;")
                         .arg(cssColor(a.style.fill), cssColor(a.style.line))
                         .arg(a.style.lineWidth);
            style += dashStyle(a.style.dash) + textStyle(a.style);
            w.writeStartElement("object");
            w.writeAttribute("label", a.text);
            w.writeAttribute("netdraft", compactJson(janns[i].toObject()));
            w.writeAttribute("id", QStringLiteral("a-") + a.id);
            w.writeStartElement("mxCell");
            w.writeAttribute("style", style);
            w.writeAttribute("vertex", "1");
            w.writeAttribute("parent", parentOf(a.layer));
            geometry(a.rect);
            w.writeEndElement();
            w.writeEndElement();
        };
        for (int i : annOrder)
            if (isBehind(doc.annotations[i]))
                writeAnnotation(i);

        for (int i = 0; i < doc.nodes.size(); ++i) {
            const Node &n = doc.nodes[i];
            const ShapeInfo &s = shape(n.stencilId);
            QString style = QStringLiteral("shape=image;html=0;verticalLabelPosition=bottom;verticalAlign=top;"
                                           "labelBackgroundColor=none;imageAspect=0;aspect=fixed;");
            if (!s.svg.isEmpty())
                style += QStringLiteral("image=data:image/svg+xml,") + QString::fromLatin1(s.svg.toBase64()) + ';';
            else if (!s.png.isEmpty())
                style += QStringLiteral("image=data:image/png,") + QString::fromLatin1(s.png.toBase64()) + ';';
            if (n.rotation != 0) style += QStringLiteral("rotation=%1;").arg(n.rotation);
            if (n.flipH) style += QStringLiteral("flipH=1;");
            if (n.flipV) style += QStringLiteral("flipV=1;");
            if (n.locked) style += QStringLiteral("movable=0;resizable=0;rotatable=0;");
            style += textStyle(n.labelStyle);
            style += QStringLiteral("netdraftStencil=%1;").arg(safeStyleToken(n.stencilId));

            w.writeStartElement("object");
            w.writeAttribute("label", n.label);
            // Readable fields, for draw.io's Edit Data and placeholders.
            writeFields(w, n.properties);
            if (!n.notes.isEmpty()) {
                QStringList tip;
                for (const Note &note : n.notes)
                    tip << note.title + QStringLiteral(":\n") + note.body.left(1500);
                w.writeAttribute("tooltip", tip.join(QStringLiteral("\n\n")));
            }
            w.writeAttribute("netdraft", compactJson(jnodes[i].toObject()));
            w.writeAttribute("id", QStringLiteral("n-") + n.id);
            w.writeStartElement("mxCell");
            w.writeAttribute("style", style);
            w.writeAttribute("vertex", "1");
            w.writeAttribute("parent", parentOf(n.layer));
            geometry(QRectF(n.pos, n.size));
            w.writeEndElement();
            w.writeEndElement();
        }

        QHash<QString, const Node *> byId;
        for (const Node &n : doc.nodes)
            byId.insert(n.id, &n);
        for (int i = 0; i < doc.links.size(); ++i) {
            const Link &l = doc.links[i];
            QString style;
            if (l.route == QLatin1String("straight"))
                style = QStringLiteral("endArrow=%1;startArrow=%2;html=0;");
            else if (l.route == QLatin1String("curved"))
                style = QStringLiteral("curved=1;endArrow=%1;startArrow=%2;html=0;");
            else
                style = QStringLiteral("edgeStyle=orthogonalEdgeStyle;rounded=0;endArrow=%1;startArrow=%2;html=0;");
            style = style.arg(arrowStyle(l.style.arrowEnd), arrowStyle(l.style.arrowStart));
            style += QStringLiteral("strokeColor=%1;strokeWidth=%2;")
                         .arg(cssColor(l.style.color, QStringLiteral("#334155")))
                         .arg(l.style.width);
            style += dashStyle(l.style.dash);
            auto port = [&](const QString &node, int index, const char *prefix) {
                const Node *n = byId.value(node);
                if (!n || index < 0) return;
                const QList<QPointF> ports = shape(n->stencilId).ports;
                if (index >= ports.size()) return;
                style += QStringLiteral("%1X=%2;%1Y=%3;%1Dx=0;%1Dy=0;")
                             .arg(QLatin1String(prefix))
                             .arg(ports[index].x())
                             .arg(ports[index].y());
            };
            port(l.fromNode, l.fromPort, "exit");
            port(l.toNode, l.toPort, "entry");

            w.writeStartElement("object");
            w.writeAttribute("label", l.label);
            writeFields(w, l.properties);
            w.writeAttribute("netdraft", compactJson(jlinks[i].toObject()));
            w.writeAttribute("id", QStringLiteral("l-") + l.id);
            w.writeStartElement("mxCell");
            w.writeAttribute("style", style);
            w.writeAttribute("edge", "1");
            w.writeAttribute("parent", parentOf(l.layer));
            w.writeAttribute("source", QStringLiteral("n-") + l.fromNode);
            w.writeAttribute("target", QStringLiteral("n-") + l.toNode);
            w.writeStartElement("mxGeometry");
            w.writeAttribute("relative", "1");
            w.writeAttribute("as", "geometry");
            if (!l.waypoints.isEmpty()) {
                w.writeStartElement("Array");
                w.writeAttribute("as", "points");
                for (const QPointF &pt : l.waypoints) {
                    w.writeEmptyElement("mxPoint");
                    w.writeAttribute("x", QString::number(pt.x()));
                    w.writeAttribute("y", QString::number(pt.y()));
                }
                w.writeEndElement();
            }
            w.writeEndElement();
            w.writeEndElement();
            w.writeEndElement();
        }

        for (int i : annOrder)
            if (!isBehind(doc.annotations[i]))
                writeAnnotation(i);

        w.writeEndElement();  // root
        w.writeEndElement();  // mxGraphModel
        w.writeEndElement();  // diagram
    }
    w.writeEndElement();
    w.writeEndDocument();
    return out;
}

// --- draw.io import ------------------------------------------------------------------

namespace {

struct Cell {
    QString id, parent, value, style, source, target;
    bool vertex = false, edge = false;
    QRectF geo;
    bool relative = false;
    QList<QPointF> points;
    QHash<QString, QString> attrs;   // object/UserObject attributes
};

QHash<QString, QString> parseStyle(const QString &style)
{
    QHash<QString, QString> m;
    for (const QString &part : style.split(';', Qt::SkipEmptyParts)) {
        const int eq = int(part.indexOf('='));
        if (eq < 0)
            m.insert(part, QStringLiteral("1"));   // a bare shape name: "text", "ellipse"…
        else
            m.insert(part.left(eq), part.mid(eq + 1));
    }
    return m;
}

// Labels with html=1 hold markup: keep the text and the line breaks.
QString plainLabel(QString s, bool html)
{
    if (!html)
        return s;
    static const QRegularExpression br(QStringLiteral("<\\s*(br|/div|/p|/li)\\s*/?>"), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression tag(QStringLiteral("<[^>]*>"));
    s.replace(br, QStringLiteral("\n"));
    s.remove(tag);
    s.replace(QStringLiteral("&nbsp;"), QStringLiteral(" "));
    s.replace(QStringLiteral("&lt;"), QStringLiteral("<"));
    s.replace(QStringLiteral("&gt;"), QStringLiteral(">"));
    s.replace(QStringLiteral("&quot;"), QStringLiteral("\""));
    s.replace(QStringLiteral("&#39;"), QStringLiteral("'"));
    s.replace(QStringLiteral("&amp;"), QStringLiteral("&"));
    return s.trimmed();
}

// Compressed diagrams: base64 of raw deflate of the URL-encoded XML.
// `left`: how much the whole file may still unpack to.
QByteArray inflateDiagram(const QString &text, qsizetype *left)
{
    const QByteArray raw = QByteArray::fromBase64(text.trimmed().toLatin1());
    if (raw.isEmpty())
        return {};
    // Streamed with a ceiling: a few KB must not unpack to gigabytes.
    struct Sink { QByteArray data; qsizetype max; } sink{{}, std::min<qsizetype>(64 * 1024 * 1024, *left)};
    size_t inLen = size_t(raw.size());
    const int ok = tinfl_decompress_mem_to_callback(
        raw.constData(), &inLen,
        [](const void *buf, int len, void *user) -> int {
            auto *out = static_cast<Sink *>(user);
            if (out->data.size() + len > out->max) return 0;   // stop
            out->data.append(static_cast<const char *>(buf), len);
            return 1;
        },
        &sink, 0);
    *left -= sink.data.size();
    if (!ok)
        return {};
    return QUrl::fromPercentEncoding(sink.data).toUtf8();
}

QList<Cell> readCells(QXmlStreamReader &x)
{
    // x is positioned inside <root>.
    QList<Cell> cells;
    QHash<QString, QString> pendingAttrs;
    QString pendingId, pendingLabel;
    bool inObject = false;
    while (!x.atEnd()) {
        x.readNext();
        if (x.isEndElement() && x.name() == QLatin1String("root"))
            break;
        if (x.isStartElement() && (x.name() == QLatin1String("object") || x.name() == QLatin1String("UserObject"))) {
            inObject = true;
            pendingAttrs.clear();
            for (const QXmlStreamAttribute &a : x.attributes())
                pendingAttrs.insert(a.name().toString(), a.value().toString());
            pendingId = pendingAttrs.value("id");
            pendingLabel = pendingAttrs.value("label");
        } else if (x.isEndElement() && (x.name() == QLatin1String("object") || x.name() == QLatin1String("UserObject"))) {
            inObject = false;
        } else if (x.isStartElement() && x.name() == QLatin1String("mxCell")) {
            Cell c;
            const auto at = x.attributes();
            c.id = at.value("id").toString();
            c.parent = at.value("parent").toString();
            c.value = at.value("value").toString();
            c.style = at.value("style").toString();
            c.source = at.value("source").toString();
            c.target = at.value("target").toString();
            c.vertex = at.value("vertex") == QLatin1String("1");
            c.edge = at.value("edge") == QLatin1String("1");
            if (inObject) {
                c.id = pendingId;
                c.value = pendingLabel;
                c.attrs = pendingAttrs;
            }
            // Geometry and points.
            while (!x.atEnd()) {
                x.readNext();
                if (x.isEndElement() && x.name() == QLatin1String("mxCell"))
                    break;
                if (x.isStartElement() && x.name() == QLatin1String("mxGeometry")) {
                    const auto g = x.attributes();
                    c.geo = QRectF(g.value("x").toDouble(), g.value("y").toDouble(), g.value("width").toDouble(),
                                   g.value("height").toDouble());
                    c.relative = g.value("relative") == QLatin1String("1");
                } else if (x.isStartElement() && x.name() == QLatin1String("Array")
                           && x.attributes().value("as") == QLatin1String("points")) {
                    while (!x.atEnd()) {
                        x.readNext();
                        if (x.isEndElement() && x.name() == QLatin1String("Array"))
                            break;
                        if (x.isStartElement() && x.name() == QLatin1String("mxPoint"))
                            c.points << QPointF(x.attributes().value("x").toDouble(), x.attributes().value("y").toDouble());
                    }
                }
            }
            cells << c;
        }
    }
    return cells;
}

QString colorOf(const QHash<QString, QString> &st, const QString &key, const QString &fallback)
{
    const QString v = st.value(key);
    if (v.isEmpty() || v == QLatin1String("default"))
        return fallback;
    if (v == QLatin1String("none"))
        return {};
    return v;
}

Document pageFromCells(const QList<Cell> &cells, const std::function<QString(const QString &)> &stencilFor)
{
    QHash<QString, const Cell *> byId;
    for (const Cell &c : cells)
        byId.insert(c.id, &c);

    // Root and layers.
    QString rootId;
    QJsonObject pageMeta;
    for (const Cell &c : cells)
        if (c.parent.isEmpty() && !c.vertex && !c.edge) {
            rootId = c.id;
            pageMeta = QJsonDocument::fromJson(c.attrs.value("netdraftPage").toUtf8()).object();
            break;
        }
    QList<const Cell *> layerCells;
    for (const Cell &c : cells)
        if (!rootId.isEmpty() && c.parent == rootId && !c.vertex && !c.edge)
            layerCells << &c;

    // Absolute position: vertices inside groups/containers are relative to them.
    // Iterative and bounded: a file may make cells their own parents.
    auto origin = [&](const Cell *c) -> QPointF {
        QPointF at;
        QSet<const Cell *> seen{c};
        for (const Cell *p = byId.value(c->parent); p && p->vertex && !seen.contains(p); p = byId.value(p->parent)) {
            seen.insert(p);
            at += p->geo.topLeft();
        }
        return at;
    };

    QJsonArray jnodes, jlinks, janns;
    QHash<QString, QString> nodeIdOf;   // cell id → node id
    QSet<QString> used;
    auto uniqueId = [&](QString id) {
        if (id.isEmpty() || used.contains(id))
            id = Document::newId();
        used.insert(id);
        return id;
    };
    QHash<QString, QString> layerIdOf;
    if (pageMeta.contains("layers")) {
        // Our own layer cells are "layer-<id>".
        for (const Cell *l : layerCells)
            if (l->id.startsWith(QLatin1String("layer-")))
                layerIdOf.insert(l->id, l->id.mid(6));
    } else if (layerCells.size() > 1) {
        QJsonArray jl;
        for (const Cell *l : layerCells) {
            const QString id = uniqueId(l->id);
            layerIdOf.insert(l->id, id);
            const auto st = parseStyle(l->style);
            jl.append(QJsonObject{{"id", id}, {"name", l->value.isEmpty() ? QStringLiteral("Background") : l->value},
                                  {"visible", true}, {"locked", st.value("locked") == QLatin1String("1")},
                                  {"printable", true}});
        }
        pageMeta.insert("layers", jl);
    }
    auto layerOf = [&](const Cell *c) {
        const Cell *p = c;
        QSet<const Cell *> seen;
        while (p && !layerIdOf.contains(p->id) && !seen.contains(p)) {
            seen.insert(p);
            p = byId.value(p->parent);
        }
        return p && layerIdOf.contains(p->id) ? layerIdOf.value(p->id) : QString();
    };
    // Labels of edges are often child vertices of the edge.
    QHash<QString, QStringList> edgeLabels;
    for (const Cell &c : cells)
        if (c.vertex && byId.value(c.parent) && byId.value(c.parent)->edge && !c.value.isEmpty())
            edgeLabels[c.parent] << plainLabel(c.value, parseStyle(c.style).value("html") == QLatin1String("1"));

    for (const Cell &c : cells) {
        if (!c.vertex)
            continue;
        const Cell *parent = byId.value(c.parent);
        if (parent && parent->edge)
            continue;   // edge label
        const auto st = parseStyle(c.style);
        const bool html = st.value("html") == QLatin1String("1");
        const QString label = plainLabel(c.value, html);
        const QRectF rect(origin(&c) + c.geo.topLeft(), c.geo.size());
        const QJsonObject saved = QJsonDocument::fromJson(c.attrs.value("netdraft").toUtf8()).object();

        // Ours, coming back: restore everything, keep draw.io's position and text.
        if (!saved.isEmpty() && saved.contains("stencil")) {
            QJsonObject o = saved;
            o["id"] = uniqueId(o.value("id").toString());
            o["label"] = label;
            o["x"] = rect.x(); o["y"] = rect.y(); o["w"] = rect.width(); o["h"] = rect.height();
            const QString layer = layerOf(&c);
            if (!layer.isEmpty()) o["layer"] = layer;
            nodeIdOf.insert(c.id, o.value("id").toString());
            jnodes.append(o);
            continue;
        }
        if (!saved.isEmpty() && saved.contains("kind")) {
            QJsonObject o = saved;
            o["id"] = uniqueId(o.value("id").toString());
            o["text"] = label;
            o["x"] = rect.x(); o["y"] = rect.y(); o["w"] = rect.width(); o["h"] = rect.height();
            janns.append(o);
            continue;
        }

        // Someone else's drawing.
        const bool isText = st.contains("text") || (st.value("strokeColor") == QLatin1String("none")
                                                     && (st.value("fillColor").isEmpty() || st.value("fillColor") == QLatin1String("none"))
                                                     && !st.contains("shape") && !st.contains("image"));
        const bool isContainer = st.contains("swimlane") || st.value("container") == QLatin1String("1")
            || st.contains("group");
        QString stencil;
        if (!isText && !isContainer)
            stencil = stencilFor ? stencilFor(c.style + QLatin1Char(' ') + label + QLatin1Char(' ') + st.value("netdraftStencil"))
                                 : QString();
        if (!stencil.isEmpty()) {
            QJsonObject props;
            for (auto it = c.attrs.cbegin(); it != c.attrs.cend(); ++it)
                if (it.key() != QLatin1String("id") && it.key() != QLatin1String("label") && it.key() != QLatin1String("placeholders")
                    && it.key() != QLatin1String("tooltip") && it.key() != QLatin1String("link") && !it.value().isEmpty())
                    props.insert(it.key(), it.value());
            QJsonObject o{{"id", uniqueId(QString())}, {"stencil", stencil}, {"label", label},
                          {"x", rect.x()}, {"y", rect.y()}, {"w", rect.width()}, {"h", rect.height()},
                          {"properties", props}};
            if (st.contains("rotation")) o.insert("rotation", st.value("rotation").toDouble());
            if (st.value("flipH") == QLatin1String("1")) o.insert("flipH", true);
            if (st.value("flipV") == QLatin1String("1")) o.insert("flipV", true);
            const QString tip = c.attrs.value("tooltip");
            if (!tip.isEmpty())
                o.insert("notes", QJsonArray{QJsonObject{{"title", QStringLiteral("draw.io")}, {"body", tip}}});
            const QString link = c.attrs.value("link");
            if (!link.isEmpty() && !link.startsWith(QLatin1String("data:")))
                props.insert("attachments", QJsonArray{QJsonObject{{"name", link}, {"url", link}}}), o["properties"] = props;
            const QString layer = layerOf(&c);
            if (!layer.isEmpty()) o.insert("layer", layer);
            nodeIdOf.insert(c.id, o.value("id").toString());
            jnodes.append(o);
            continue;
        }
        if (label.isEmpty() && !isContainer && colorOf(st, "fillColor", "#ffffff").isEmpty())
            continue;   // a bare decoration line or empty box
        Annotation a = makeAnnotation(isContainer || rect.width() * rect.height() > 60000 ? QStringLiteral("container")
                                                                                           : QStringLiteral("text"));
        a.rect = rect;
        a.text = label;
        if (!isText) {
            a.style.fill = colorOf(st, "fillColor", "#ffffff");
            a.style.line = colorOf(st, "strokeColor", "#000000");
            a.style.lineWidth = st.value("strokeWidth", "1").toDouble();
            a.style.dash = st.value("dashed") == QLatin1String("1") ? QStringLiteral("dash") : QStringLiteral("solid");
        }
        if (st.contains("fontColor")) a.style.textColor = colorOf(st, "fontColor", "#000000");
        if (st.contains("fontSize")) a.style.fontSize = st.value("fontSize").toDouble() * 72.0 / 96.0;
        const int fs = st.value("fontStyle").toInt();
        a.style.bold = fs & 1;
        a.style.italic = fs & 2;
        if (st.contains("align")) a.style.align = st.value("align");
        a.layer = layerOf(&c);
        QJsonObject o{{"id", uniqueId(QString())}, {"kind", a.kind}, {"x", a.rect.x()}, {"y", a.rect.y()},
                      {"w", a.rect.width()}, {"h", a.rect.height()}, {"text", a.text},
                      {"style", QJsonObject{{"fill", a.style.fill}, {"line", a.style.line}, {"lineWidth", a.style.lineWidth},
                                            {"dash", a.style.dash}, {"textColor", a.style.textColor},
                                            {"fontSize", a.style.fontSize}, {"bold", a.style.bold},
                                            {"italic", a.style.italic}, {"align", a.style.align}}},
                      {"z", isContainer ? -1 : 0}};
        if (!a.layer.isEmpty()) o.insert("layer", a.layer);
        janns.append(o);
    }

    for (const Cell &c : cells) {
        if (!c.edge)
            continue;
        // Our free lines come back as they were.
        if (const QJsonObject saved = QJsonDocument::fromJson(c.attrs.value("netdraft").toUtf8()).object();
            saved.value("kind").toString() == QLatin1String("path")) {
            QJsonObject o = saved;
            o["id"] = uniqueId(o.value("id").toString());
            janns.append(o);
            continue;
        }
        const QString from = nodeIdOf.value(c.source), to = nodeIdOf.value(c.target);
        if (from.isEmpty() || to.isEmpty() || from == to)
            continue;
        const auto st = parseStyle(c.style);
        QString label = plainLabel(c.value, st.value("html") == QLatin1String("1"));
        if (label.isEmpty())
            label = edgeLabels.value(c.id).join(' ');
        QJsonObject o = QJsonDocument::fromJson(c.attrs.value("netdraft").toUtf8()).object();
        if (o.isEmpty()) {
            QJsonObject props;
            for (auto it = c.attrs.cbegin(); it != c.attrs.cend(); ++it)
                if (it.key() != QLatin1String("id") && it.key() != QLatin1String("label")
                    && it.key() != QLatin1String("placeholders") && !it.value().isEmpty())
                    props.insert(it.key(), it.value());
            o = QJsonObject{{"fromPort", -1}, {"toPort", -1}, {"properties", props}};
            o.insert("route", st.value("edgeStyle").isEmpty() ? (st.value("curved") == QLatin1String("1") ? "curved" : "straight")
                                                              : "orthogonal");
            QJsonObject style{{"color", colorOf(st, "strokeColor", "#475569")},
                              {"width", st.value("strokeWidth", "2").toDouble()},
                              {"dash", st.value("dashed") == QLatin1String("1") ? "dash" : "solid"},
                              {"arrowStart", st.value("startArrow", "none") == QLatin1String("none") ? "none" : "arrow"},
                              {"arrowEnd", st.value("endArrow", "classic") == QLatin1String("none") ? "none" : "arrow"}};
            o.insert("style", style);
        }
        o["id"] = uniqueId(o.value("id").toString());
        o["from"] = from;
        o["to"] = to;
        o["label"] = label;
        QJsonArray w;
        for (const QPointF &p : c.points)
            w.append(QJsonArray{p.x(), p.y()});
        if (w.isEmpty()) o.remove("waypoints");
        else o["waypoints"] = w;
        const QString layer = layerOf(&c);
        if (!layer.isEmpty()) o["layer"] = layer;
        jlinks.append(o);
    }

    QJsonObject page = pageMeta;
    page["nodes"] = jnodes;
    page["links"] = jlinks;
    page["annotations"] = janns;
    return Document::pageFromJson(page);
}

} // namespace

Drawing importDrawio(const QByteArray &data, const std::function<QString(const QString &)> &stencilFor, QString *error)
{
    Drawing d;
    QXmlStreamReader x(data);
    qsizetype unpackLeft = 256 * 1024 * 1024;
    auto readModel = [&](QXmlStreamReader &r, const QString &name) {
        while (!r.atEnd()) {
            r.readNext();
            if (r.isStartElement() && r.name() == QLatin1String("root")) {
                Document page = pageFromCells(readCells(r), stencilFor);
                if (!name.isEmpty()) page.pageName = name;
                if (page.pageId.isEmpty()) page.pageId = Document::newId();
                d.pages << page;
                return;
            }
        }
    };
    while (!x.atEnd()) {
        x.readNext();
        if (!x.isStartElement())
            continue;
        if (x.name() == QLatin1String("diagram")) {
            const QString name = x.attributes().value("name").toString();
            // Either an <mxGraphModel> child or compressed text.
            QString text;
            while (!x.atEnd()) {
                x.readNext();
                if (x.isCharacters()) {
                    text += x.text();
                } else if (x.isStartElement() && x.name() == QLatin1String("mxGraphModel")) {
                    readModel(x, name);
                    text.clear();
                    break;
                } else if (x.isEndElement() && x.name() == QLatin1String("diagram")) {
                    break;
                }
            }
            if (!text.trimmed().isEmpty()) {
                const QByteArray xml = inflateDiagram(text, &unpackLeft);
                QXmlStreamReader inner(xml);
                readModel(inner, name);
            }
        } else if (x.name() == QLatin1String("mxGraphModel") && d.pages.isEmpty()) {
            readModel(x, {});   // a bare model (exported "XML" without mxfile)
        }
    }
    if (x.hasError() && d.pages.isEmpty()) {
        if (error) *error = x.errorString();
        return {};
    }
    if (d.pages.isEmpty()) {
        if (error) *error = QCoreApplication::translate("Exchange", "No diagram found in the file.");
        return {};
    }
    return d;
}

// --- containerlab -------------------------------------------------------------------

namespace {
struct LabKind {
    QString kind, image;
};
LabKind labKind(const Node &n, DeviceClass c)
{
    const QString v = (n.properties.value("vendor").toString() + ' ' + n.properties.value("model").toString()).toLower();
    if (v.contains("arista")) return {"arista_ceos", "ceos:latest"};
    if (v.contains("nokia")) return {"nokia_srlinux", "ghcr.io/nokia/srlinux:latest"};
    if (v.contains("juniper")) return {"juniper_crpd", "crpd:latest"};
    if (v.contains("mikrotik")) return {"mikrotik_ros", "vrnetlab/mikrotik_routeros:latest"};
    if (v.contains("fortinet") || v.contains("fortigate")) return {"fortinet_fortigate", "vrnetlab/fortinet_fortigate:latest"};
    if (v.contains("cisco")) {
        if (c == DeviceClass::Switch) return {"cisco_iol", "vrnetlab/cisco_iol:L2-latest"};
        return {"cisco_iol", "vrnetlab/cisco_iol:latest"};
    }
    if (v.contains("palo")) return {"paloalto_panos", "vrnetlab/paloalto_pa-vm:latest"};
    if (c == DeviceClass::Switch) return {"linux", "ghcr.io/hellt/network-multitool"};
    if (c == DeviceClass::Router || c == DeviceClass::Firewall) return {"linux", "frrouting/frr:latest"};
    return {"linux", "ghcr.io/hellt/network-multitool"};
}

QString yamlName(const QString &s)
{
    QString out;
    for (const QChar c : s.toLower())
        out += (c.isLetterOrNumber() && c.unicode() < 128) || c == '-' || c == '_' ? c : QChar('-');
    while (out.contains("--")) out.replace("--", "-");
    out = out.mid(out.startsWith('-') ? 1 : 0);
    if (out.endsWith('-')) out.chop(1);
    return out.isEmpty() ? QStringLiteral("node") : out;
}

// A double-quoted YAML scalar: backslash, quote and every control character
// escaped, so text from the drawing can never start a new line of YAML.
QString yamlQuote(const QString &s)
{
    QString e;
    e.reserve(s.size() + 2);
    for (const QChar c : s) {
        const char16_t u = c.unicode();
        if (u == '\\') e += QStringLiteral("\\\\");
        else if (u == '"') e += QStringLiteral("\\\"");
        else if (u == '\n') e += QStringLiteral("\\n");
        else if (u == '\r') e += QStringLiteral("\\r");
        else if (u == '\t') e += QStringLiteral("\\t");
        else if (u < 0x20 || u == 0x7f || u == 0x85 || u == 0x2028 || u == 0x2029)
            e += QStringLiteral("\\u%1").arg(int(u), 4, 16, QChar('0'));
        else e += c;
    }
    return '"' + e + '"';
}

// Text after "# ": on one line (YAML 1.1 also breaks lines at NEL, LS and PS).
QString yamlComment(const QString &s)
{
    QString e;
    e.reserve(s.size());
    for (const QChar c : s) {
        const char16_t u = c.unicode();
        e += u < 0x20 || u == 0x7f || u == 0x85 || u == 0x2028 || u == 0x2029 ? QChar(' ') : c;
    }
    return e.simplified();
}

// Devices and links of all foreground pages, with unique names.
struct Topology {
    QList<const Node *> nodes;
    QList<const Link *> links;
    QHash<QString, QString> name;   // node id → unique name
};
Topology topology(const Drawing &d, const std::function<QString(const QString &)> &clean)
{
    Topology t;
    QSet<QString> taken;
    for (const Document &doc : d.pages) {
        if (doc.isBackground) continue;
        for (const Node &n : doc.nodes) {
            QString base = clean(nodeName(n)), name = base;
            for (int i = 2; taken.contains(name.toLower()); ++i)
                name = base + QStringLiteral("-%1").arg(i);
            taken.insert(name.toLower());
            t.name.insert(n.id, name);
            t.nodes << &n;
        }
        for (const Link &l : doc.links)
            t.links << &l;
    }
    return t;
}
} // namespace

QString exportContainerlab(const Drawing &d, const ShapeLookup &shapes, const QString &labName)
{
    const Topology t = topology(d, yamlName);
    QString y;
    y += QStringLiteral("# containerlab topology made by NetDraft from \"%1\".\n").arg(yamlComment(d.title));
    y += QStringLiteral("# Kinds and images are guesses from the vendor field: check them before deploying.\n");
    y += QStringLiteral("name: %1\n\ntopology:\n  nodes:\n").arg(yamlName(labName));
    for (const Node *n : t.nodes) {
        const DeviceClass c = deviceClass(*n, shapes ? shapes(n->stencilId) : ShapeInfo{});
        const LabKind k = labKind(*n, c);
        y += QStringLiteral("    %1:\n").arg(t.name.value(n->id));
        y += QStringLiteral("      kind: %1\n      image: %2\n").arg(k.kind, k.image);
        QStringList labels;
        labels << QStringLiteral("netdraft-label: %1").arg(yamlQuote(n->label));
        labels << QStringLiteral("netdraft-role: %1").arg(yamlQuote(deviceClassName(c)));
        const QString ip = n->properties.value("mgmtIp").toString();
        if (!ip.isEmpty()) labels << QStringLiteral("netdraft-mgmt-ip: %1").arg(yamlQuote(ip));
        y += QStringLiteral("      labels:\n");
        for (const QString &l : labels)
            y += QStringLiteral("        %1\n").arg(l);
    }
    y += QStringLiteral("\n  links:\n");
    QHash<QString, int> nextEth;
    for (const Link *l : t.links) {
        if (!t.name.contains(l->fromNode) || !t.name.contains(l->toNode))
            continue;
        const int a = ++nextEth[l->fromNode], b = ++nextEth[l->toNode];
        y += QStringLiteral("    - endpoints: [\"%1:eth%2\", \"%3:eth%4\"]")
                 .arg(t.name.value(l->fromNode)).arg(a).arg(t.name.value(l->toNode)).arg(b);
        const QString fi = l->properties.value("fromIf").toString(), ti = l->properties.value("toIf").toString();
        QString comment = l->label;
        if (!fi.isEmpty() || !ti.isEmpty())
            comment += QStringLiteral(" %1 ↔ %2").arg(fi.isEmpty() ? "?" : fi, ti.isEmpty() ? "?" : ti);
        comment = yamlComment(comment);
        if (!comment.isEmpty())
            y += QStringLiteral("  # ") + comment;
        y += '\n';
    }
    return y;
}

// --- GNS3 ------------------------------------------------------------------------------------

QByteArray exportGns3(const Drawing &d, const ShapeLookup &shapes, const QString &projectName)
{
    const Topology t = topology(d, [](const QString &s) { return s; });
    auto uuid = [] { return QUuid::createUuid().toString(QUuid::WithoutBraces); };
    QHash<QString, int> degree;
    for (const Link *l : t.links) {
        ++degree[l->fromNode];
        ++degree[l->toNode];
    }
    QHash<QString, QString> nodeUuid;
    QHash<QString, QString> nodeType;
    QJsonArray nodes;
    for (const Node *n : t.nodes) {
        const DeviceClass c = deviceClass(*n, shapes ? shapes(n->stencilId) : ShapeInfo{});
        const int ports = std::max(1, degree.value(n->id));
        QString type;
        QJsonObject props;
        if (c == DeviceClass::Switch) {
            type = QStringLiteral("ethernet_switch");
            QJsonArray mapping;
            for (int i = 0; i < std::max(8, ports); ++i)
                mapping.append(QJsonObject{{"name", QStringLiteral("Ethernet%1").arg(i)}, {"port_number", i},
                                           {"type", "access"}, {"vlan", 1}, {"ethertype", ""}});
            props.insert("ports_mapping", mapping);
        } else if (c == DeviceClass::Cloud && ports == 1) {
            type = QStringLiteral("nat");
        } else if ((c == DeviceClass::Host || c == DeviceClass::Server) && ports == 1) {
            type = QStringLiteral("vpcs");
        } else {
            type = QStringLiteral("qemu");
            props = QJsonObject{{"adapters", std::max(ports, 4)}, {"adapter_type", "e1000"}, {"ram", 1024},
                                {"hda_disk_image", ""}, {"platform", "x86_64"}, {"console_type", "telnet"}};
        }
        const QString id = uuid();
        nodeUuid.insert(n->id, id);
        nodeType.insert(n->id, type);
        const QRectF r(n->pos, n->size);
        QJsonObject o{{"node_id", id},
                      {"name", t.name.value(n->id)},
                      {"node_type", type},
                      {"compute_id", "local"},
                      {"console_type", type == QLatin1String("ethernet_switch") || type == QLatin1String("nat") ? QJsonValue("none") : QJsonValue("telnet")},
                      {"x", qRound(r.x())},
                      {"y", qRound(r.y())},
                      {"z", 1},
                      {"symbol", type == QLatin1String("ethernet_switch") ? ":/symbols/ethernet_switch.svg"
                                 : type == QLatin1String("nat")           ? ":/symbols/cloud.svg"
                                 : type == QLatin1String("vpcs")          ? ":/symbols/vpcs_guest.svg"
                                 : c == DeviceClass::Firewall             ? ":/symbols/firewall.svg"
                                 : c == DeviceClass::Router               ? ":/symbols/router.svg"
                                                                          : ":/symbols/qemu_guest.svg"},
                      {"label", QJsonObject{{"text", t.name.value(n->id)}, {"x", 0}, {"y", -25}, {"rotation", 0},
                                            {"style", "font-family: TypeWriter;font-size: 10.0;font-weight: bold;fill: #000000;fill-opacity: 1.0;"}}},
                      {"properties", props},
                      {"first_port_name", QJsonValue::Null},
                      {"port_name_format", "Ethernet{0}"},
                      {"port_segment_size", 0},
                      {"locked", false}};
        nodes.append(o);
    }
    QJsonArray links;
    QHash<QString, int> nextPort;
    for (const Link *l : t.links) {
        if (!nodeUuid.contains(l->fromNode) || !nodeUuid.contains(l->toNode))
            continue;
        auto end = [&](const QString &node) {
            const int port = nextPort[node]++;
            const QString type = nodeType.value(node);
            // VPCS and NAT have one adapter, port 0; QEMU numbers adapters; switches number ports.
            const bool perAdapter = type == QLatin1String("qemu") || type == QLatin1String("vpcs") || type == QLatin1String("nat");
            return QJsonObject{{"node_id", nodeUuid.value(node)},
                               {"adapter_number", perAdapter ? port : 0},
                               {"port_number", perAdapter ? 0 : port}};
        };
        links.append(QJsonObject{{"link_id", uuid()}, {"nodes", QJsonArray{end(l->fromNode), end(l->toNode)}},
                                 {"suspend", false}, {"filters", QJsonObject{}}});
    }
    QJsonArray drawings;
    for (const Document &doc : d.pages) {
        if (doc.isBackground) continue;
        for (const Annotation &a : doc.annotations) {
            if (a.text.isEmpty() || a.kind == QLatin1String("pageref")) continue;
            QString text = a.text.toHtmlEscaped();
            const QString svg = QStringLiteral("<svg width=\"%1\" height=\"%2\"><text font-family=\"Sans\" font-size=\"10\" fill=\"#000000\">%3</text></svg>")
                                    .arg(qRound(a.rect.width())).arg(qRound(a.rect.height())).arg(text);
            drawings.append(QJsonObject{{"drawing_id", uuid()}, {"x", qRound(a.rect.x())}, {"y", qRound(a.rect.y())},
                                        {"z", 2}, {"rotation", 0}, {"svg", svg}, {"locked", false}});
        }
    }
    QJsonObject project{{"name", projectName},
                        {"project_id", uuid()},
                        {"revision", 9},
                        {"type", "topology"},
                        {"version", "2.2.0"},
                        {"auto_start", false},
                        {"auto_open", false},
                        {"auto_close", true},
                        {"scene_width", 2000},
                        {"scene_height", 1000},
                        {"zoom", 100},
                        {"show_layers", false},
                        {"snap_to_grid", false},
                        {"show_grid", false},
                        {"grid_size", 75},
                        {"drawing_grid_size", 25},
                        {"show_interface_labels", false},
                        {"supplier", QJsonValue::Null},
                        {"variables", QJsonValue::Null},
                        {"topology", QJsonObject{{"nodes", nodes}, {"links", links}, {"drawings", drawings},
                                                 {"computes", QJsonArray{}}}}};
    return QJsonDocument(project).toJson(QJsonDocument::Indented);
}

// --- NetBox ----------------------------------------------------------------------------------

static QString slugify(const QString &s)
{
    QString out;
    for (const QChar c : s.toLower())
        out += (c.isLetterOrNumber() && c.unicode() < 128) ? c : QChar('-');
    while (out.contains("--")) out.replace("--", "-");
    if (out.startsWith('-')) out.remove(0, 1);
    if (out.endsWith('-')) out.chop(1);
    return out.isEmpty() ? QStringLiteral("x") : out.left(100);
}

QList<std::pair<QString, QList<QStringList>>> exportNetbox(const Drawing &d, const ShapeLookup &shapes, const QString &siteName)
{
    const Topology t = topology(d, [](const QString &s) { return s; });
    const QString site = siteName.trimmed().isEmpty() ? QStringLiteral("NetDraft") : siteName.trimmed();
    QList<QStringList> sites{{"name", "slug", "status"}, {site, slugify(site), "active"}};
    QList<QStringList> manufacturers{{"name", "slug"}};
    QList<QStringList> roles{{"name", "slug", "color"}};
    QList<QStringList> types{{"manufacturer", "model", "slug", "u_height"}};
    QList<QStringList> devices{{"name", "role", "manufacturer", "device_type", "site", "status", "serial", "comments"}};
    QList<QStringList> ifaces{{"device", "name", "type", "description", "mgmt_only"}};
    QList<QStringList> ips{{"address", "status", "device", "interface", "is_primary", "description"}};
    QList<QStringList> cables{{"side_a_device", "side_a_type", "side_a_name", "side_b_device", "side_b_type",
                               "side_b_name", "status", "label"}};
    QSet<QString> seenMan, seenRole, seenType;
    QHash<QString, QSet<QString>> ifNames;   // device → interfaces already listed
    static const QHash<QString, QString> roleColors{{"Router", "2196f3"}, {"Switch", "4caf50"}, {"Firewall", "f44336"},
                                                    {"Access Point", "9c27b0"}, {"Server", "607d8b"},
                                                    {"Host", "9e9e9e"}, {"Internet", "00bcd4"}, {"Device", "795548"}};
    auto addIface = [&](const QString &dev, const QString &name, const QString &desc, bool mgmt = false) {
        if (ifNames[dev].contains(name)) return;
        ifNames[dev].insert(name);
        ifaces << QStringList{dev, name, mgmt ? "virtual" : "other", desc, mgmt ? "true" : "false"};
    };
    auto cidr = [](const QString &ip) {
        if (ip.contains('/')) return ip;
        return ip + (QHostAddress(ip).protocol() == QAbstractSocket::IPv6Protocol ? "/128" : "/32");
    };
    for (const Node *n : t.nodes) {
        const DeviceClass c = deviceClass(*n, shapes ? shapes(n->stencilId) : ShapeInfo{});
        if (c == DeviceClass::Cloud)
            continue;   // the Internet is not a device in NetBox
        const QString dev = t.name.value(n->id);
        const QString role = deviceClassName(c);
        QString man = n->properties.value("vendor").toString().trimmed();
        if (man.isEmpty()) man = QStringLiteral("Generic");
        QString model = n->properties.value("model").toString().trimmed();
        if (model.isEmpty()) model = QStringLiteral("Generic %1").arg(role);
        if (!seenMan.contains(man.toLower())) {
            seenMan.insert(man.toLower());
            manufacturers << QStringList{man, slugify(man)};
        }
        if (!seenRole.contains(role)) {
            seenRole.insert(role);
            roles << QStringList{role, slugify(role), roleColors.value(role, "9e9e9e")};
        }
        if (!seenType.contains(man.toLower() + '|' + model.toLower())) {
            seenType.insert(man.toLower() + '|' + model.toLower());
            types << QStringList{man, model, slugify(man + '-' + model), "1"};
        }
        QStringList comments;
        for (const Note &note : n->notes)
            comments << QStringLiteral("**%1**\n\n%2").arg(note.title, note.body);
        devices << QStringList{dev, role, man, model, site, "active", n->properties.value("serial").toString(),
                               comments.join("\n\n")};
        for (const Interface &i : interfacesOf(n->properties)) {
            if (i.name.isEmpty()) continue;
            addIface(dev, i.name, i.description);
            if (!i.ip.isEmpty())
                ips << QStringList{cidr(i.ip), "active", dev, i.name, "false", i.description};
        }
        const QString mgmt = n->properties.value("mgmtIp").toString().trimmed();
        if (!mgmt.isEmpty()) {
            addIface(dev, "mgmt", "Management", true);
            ips << QStringList{cidr(mgmt), "active", dev, "mgmt", "true", "Management"};
        }
    }
    QHash<QString, int> nextPort;
    QSet<QString> skipped;
    for (const Node *n : t.nodes)
        if (deviceClass(*n, shapes ? shapes(n->stencilId) : ShapeInfo{}) == DeviceClass::Cloud)
            skipped.insert(n->id);
    for (const Link *l : t.links) {
        if (!t.name.contains(l->fromNode) || !t.name.contains(l->toNode)) continue;
        if (skipped.contains(l->fromNode) || skipped.contains(l->toNode)) continue;
        const QString a = t.name.value(l->fromNode), b = t.name.value(l->toNode);
        auto ifName = [&](const QString &dev, const QString &given) {
            QString name = given.trimmed();
            if (name.isEmpty()) {
                do name = QStringLiteral("port%1").arg(++nextPort[dev]);
                while (ifNames[dev].contains(name));
            }
            addIface(dev, name, {});
            return name;
        };
        const QString ai = ifName(a, l->properties.value("fromIf").toString());
        const QString bi = ifName(b, l->properties.value("toIf").toString());
        cables << QStringList{a, "dcim.interface", ai, b, "dcim.interface", bi, "connected", l->label};
    }
    return {{"1-sites.csv", sites},           {"2-manufacturers.csv", manufacturers}, {"3-device-roles.csv", roles},
            {"4-device-types.csv", types},    {"5-devices.csv", devices},             {"6-interfaces.csv", ifaces},
            {"7-ip-addresses.csv", ips},      {"8-cables.csv", cables}};
}

} // namespace netd
