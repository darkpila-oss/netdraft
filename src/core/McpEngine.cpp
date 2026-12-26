// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/McpEngine.h"
#include "core/DrawShapes.h"

#include <QRegularExpression>
#include "core/Exchange.h"
#include "core/Layout.h"
#include "core/NetworkData.h"

#include <QDir>
#include <QFileInfo>
#include <QHash>
#include <QJsonDocument>
#include <QRectF>
#include <algorithm>
#include <cmath>

namespace netd {

namespace {

const QStringList kVersions{"2024-11-05", "2025-03-26", "2025-06-18", "2025-11-25"};

QJsonObject textResult(const QString &text, bool isError = false)
{
    QJsonObject r{{"content", QJsonArray{QJsonObject{{"type", "text"}, {"text", text}}}}};
    if (isError)
        r.insert("isError", true);
    return r;
}

QJsonObject jsonResult(const QJsonValue &v)
{
    const QByteArray text = v.isObject() ? QJsonDocument(v.toObject()).toJson(QJsonDocument::Indented)
                                         : QJsonDocument(v.toArray()).toJson(QJsonDocument::Indented);
    QJsonObject r{{"content", QJsonArray{QJsonObject{{"type", "text"}, {"text", QString::fromUtf8(text)}}}}};
    if (v.isObject())
        r.insert("structuredContent", v.toObject());
    return r;
}

struct ToolError {
    QString text;
};

// --- schema helpers ---
QJsonObject prop(const char *type, const QString &desc)
{
    return QJsonObject{{"type", type}, {"description", desc}};
}
QJsonObject schema(const QJsonObject &props, const QStringList &required = {})
{
    QJsonObject s{{"type", "object"}, {"properties", props}};
    if (!required.isEmpty())
        s.insert("required", QJsonArray::fromStringList(required));
    return s;
}
const QJsonObject kPage = QJsonObject{{"description", "Page index (0 = first) or page name. Default: the current page."},
                                      {"type", QJsonArray{"integer", "string"}}};
QJsonObject stringMap(const QString &desc)
{
    return QJsonObject{{"type", "object"}, {"description", desc}, {"additionalProperties", QJsonObject{{"type", QJsonArray{"string", "null"}}}}};
}
QJsonObject interfacesSchema()
{
    return QJsonObject{{"type", "array"},
                       {"description", "Interface table: name, ip (with /mask), vlan, description."},
                       {"items", schema({{"name", prop("string", "Gi1/0/1, eth0…")},
                                         {"ip", prop("string", "10.0.0.1/24")},
                                         {"vlan", prop("string", "VLAN id")},
                                         {"description", prop("string", "What it connects to")}},
                                        {"name"})}};
}

// --- drawing helpers ---
struct Ref {
    int page = -1;
    int index = -1;
    enum Kind { None, NodeK, LinkK, AnnK } kind = None;
};

QString lc(const QString &s) { return s.trimmed().toLower(); }

Ref findItem(const Drawing &d, const QString &ref, int preferPage)
{
    const QString r = lc(ref);
    if (r.isEmpty())
        return {};
    // Ids first, anywhere.
    for (int p = 0; p < d.pages.size(); ++p) {
        const Document &doc = d.pages[p];
        for (int i = 0; i < doc.nodes.size(); ++i)
            if (lc(doc.nodes[i].id) == r) return {p, i, Ref::NodeK};
        for (int i = 0; i < doc.links.size(); ++i)
            if (lc(doc.links[i].id) == r) return {p, i, Ref::LinkK};
        for (int i = 0; i < doc.annotations.size(); ++i)
            if (lc(doc.annotations[i].id) == r) return {p, i, Ref::AnnK};
    }
    // Then device labels / hostnames, preferring the given page.
    QList<int> order;
    if (preferPage >= 0 && preferPage < d.pages.size()) order << preferPage;
    for (int p = 0; p < d.pages.size(); ++p)
        if (p != preferPage) order << p;
    for (int p : order) {
        const Document &doc = d.pages[p];
        for (int i = 0; i < doc.nodes.size(); ++i)
            if (lc(doc.nodes[i].label) == r || lc(oneLine(doc.nodes[i].label)) == r || lc(doc.nodes[i].properties.value("hostname").toString()) == r)
                return {p, i, Ref::NodeK};
        for (int i = 0; i < doc.annotations.size(); ++i)
            if (lc(doc.annotations[i].text.section('\n', 0, 0)) == r) return {p, i, Ref::AnnK};
    }
    // Last, the first line of a label on several lines ("SW1" for "SW1\n10.0.0.2"),
    // when only one device has it: a guess could change the wrong one.
    Ref byFirstLine;
    int found = 0;
    for (int p = 0; p < d.pages.size(); ++p)
        for (int i = 0; i < d.pages[p].nodes.size(); ++i) {
            const QString &l = d.pages[p].nodes[i].label;
            if (l.contains('\n') && lc(l.section('\n', 0, 0)) == r) {
                byFirstLine = {p, i, Ref::NodeK};
                ++found;
            }
        }
    if (found == 1)
        return byFirstLine;
    return {};
}

QString label(const Document &doc, const QString &nodeId)
{
    for (const Node &n : doc.nodes)
        if (n.id == nodeId) return n.label;
    return nodeId;
}

QJsonArray interfacesJson(const QVariantMap &props)
{
    QJsonArray a;
    for (const Interface &i : interfacesOf(props)) {
        QJsonObject o{{"name", i.name}};
        if (!i.ip.isEmpty()) o.insert("ip", i.ip);
        if (!i.vlan.isEmpty()) o.insert("vlan", i.vlan);
        if (!i.description.isEmpty()) o.insert("description", i.description);
        a.append(o);
    }
    return a;
}

QJsonObject fieldsJson(const QVariantMap &props)
{
    QJsonObject o;
    for (auto it = props.cbegin(); it != props.cend(); ++it)
        if (!isStructuredKey(it.key()))
            o.insert(it.key(), it.value().toString());
    return o;
}

QJsonObject nodeSummary(const Node &n)
{
    QJsonObject o{{"id", n.id}, {"label", n.label}, {"shape", n.stencilId},
                  {"x", qRound(n.pos.x())}, {"y", qRound(n.pos.y())},
                  {"width", qRound(n.size.width())}, {"height", qRound(n.size.height())}};
    const QJsonObject f = fieldsJson(n.properties);
    if (!f.isEmpty()) o.insert("fields", f);
    const QJsonArray ifs = interfacesJson(n.properties);
    if (!ifs.isEmpty()) o.insert("interfaces", ifs);
    if (!n.notes.isEmpty()) {
        QJsonArray t;
        for (const Note &note : n.notes) t.append(note.title);
        o.insert("notes", t);
    }
    return o;
}

QJsonObject linkSummary(const Document &doc, const Link &l)
{
    QJsonObject o{{"id", l.id}, {"from", l.fromNode}, {"fromLabel", label(doc, l.fromNode)},
                  {"to", l.toNode}, {"toLabel", label(doc, l.toNode)}};
    if (!l.label.isEmpty()) o.insert("label", l.label);
    const QJsonObject f = fieldsJson(l.properties);
    if (!f.isEmpty()) o.insert("fields", f);
    return o;
}

QJsonObject annSummary(const Annotation &a)
{
    QJsonObject o{{"id", a.id}, {"kind", a.kind}, {"text", a.text},
                  {"x", qRound(a.rect.x())}, {"y", qRound(a.rect.y())},
                  {"width", qRound(a.rect.width())}, {"height", qRound(a.rect.height())}};
    if (a.kind == QLatin1String("shape")) o.insert("shape", a.shape);
    if (a.kind == QLatin1String("path")) {
        o.insert("points", int(a.points.size()));
        if (a.closed) o.insert("closed", true);
    }
    return o;
}

QRectF contentRect(const Document &doc)
{
    QRectF r;
    for (const Node &n : doc.nodes) r |= QRectF(n.pos, n.size + QSizeF(0, 24));
    for (const Annotation &a : doc.annotations) r |= a.rect;
    return r;
}

bool overlaps(const Document &doc, const QRectF &r)
{
    const QRectF g = r.adjusted(-30, -30, 30, 50);   // room for the label
    for (const Node &n : doc.nodes)
        if (g.intersects(QRectF(n.pos, n.size))) return true;
    for (const Annotation &a : doc.annotations)
        if (a.kind != QLatin1String("container") && g.intersects(a.rect)) return true;
    return false;
}

// Coordinates and sizes from a client stay on a page of sane size.
constexpr qreal kMaxCoord = 1e6;
qreal coord(const QJsonValue &v)
{
    const double x = v.toDouble();
    return std::isfinite(x) ? std::clamp(x, -kMaxCoord, kMaxCoord) : 0.0;
}
qreal extent(const QJsonValue &v, qreal min)
{
    const double x = v.toDouble();
    return std::isfinite(x) ? std::clamp(x, min, kMaxCoord) : min;
}

QPointF snap(QPointF p)
{
    // std::round: qRound returns an int, which overflows on huge values.
    return QPointF(std::round(p.x() / 10.0) * 10.0, std::round(p.y() / 10.0) * 10.0);
}

// A free spot: next to `near` if given, else in a row under the drawing.
QPointF freeSpot(const Document &doc, const QSizeF &size, const Node *near)
{
    if (near) {
        const QPointF c = QRectF(near->pos, near->size).center();
        const qreal dx = std::max<qreal>(130, size.width() + 60), dy = std::max<qreal>(130, size.height() + 80);
        const QList<QPointF> offsets{{0, dy}, {dx, 0}, {-dx, 0}, {dx, dy}, {-dx, dy}, {0, -dy}, {0, 2 * dy},
                                     {2 * dx, 0}, {-2 * dx, 0}, {dx, 2 * dy}, {-dx, 2 * dy}};
        for (const QPointF &o : offsets) {
            const QPointF tl = snap(c + o - QPointF(size.width() / 2, size.height() / 2));
            if (!overlaps(doc, QRectF(tl, size))) return tl;
        }
    }
    const QRectF content = contentRect(doc);
    if (content.isNull()) return QPointF(100, 100);
    const qreal left = std::isfinite(content.left()) ? std::clamp(content.left(), -kMaxCoord, kMaxCoord) : 0.0;
    const qreal y = std::isfinite(content.bottom()) ? std::clamp(content.bottom() + 80, -kMaxCoord, kMaxCoord) : 100.0;
    // Bounded: with far-away items x + 120 could round back to x.
    for (int i = 0; i < 10000; ++i) {
        const QPointF tl = snap(QPointF(left + i * 120.0, y));
        if (!overlaps(doc, QRectF(tl, size))) return tl;
    }
    return snap(QPointF(left, y));
}

void mergeFields(QVariantMap &props, const QJsonObject &fields)
{
    for (auto it = fields.begin(); it != fields.end(); ++it) {
        if (isStructuredKey(it.key())) continue;
        if (it.value().isNull() || (it.value().isString() && it.value().toString().isEmpty()))
            props.remove(it.key());
        else
            props.insert(it.key(), it.value().toVariant().toString());
    }
}

QList<Interface> interfacesFrom(const QJsonArray &a)
{
    QList<Interface> out;
    for (const QJsonValue &v : a) {
        const QJsonObject o = v.toObject();
        out << Interface{o.value("name").toString(), o.value("ip").toString(), o.value("vlan").toString(),
                         o.value("description").toString()};
    }
    return out;
}

QList<QJsonObject> rowsToObjects(const QList<QStringList> &rows)
{
    QList<QJsonObject> out;
    if (rows.isEmpty()) return out;
    for (int r = 1; r < rows.size(); ++r) {
        QJsonObject o;
        for (int c = 0; c < rows[0].size() && c < rows[r].size(); ++c)
            if (!rows[r][c].isEmpty()) o.insert(rows[0][c], rows[r][c]);
        out << o;
    }
    return out;
}

} // namespace

QString McpEngine::protocolVersion(const QString &requested)
{
    return kVersions.contains(requested) ? requested : kVersions.last();
}

bool McpEngine::allowedReadOnly(const QJsonObject &tool)
{
    // select only moves the user's view, open_file only loads a file to look
    // at (netdraft-mcp): harmless, and needed to look at things.
    const QString name = tool.value("name").toString();
    return tool.value("annotations").toObject().value("readOnlyHint").toBool() || name == QLatin1String("select")
           || name == QLatin1String("open_file");
}

QJsonArray McpEngine::tools(bool readOnly) const
{
    if (readOnly) {
        QJsonArray out;
        for (const QJsonValue &v : tools(false)) {
            const QJsonObject o = v.toObject();
            if (allowedReadOnly(o)
                && !(o.value("name").toString() == QLatin1String("open_file") && m_host.fileRoot.isEmpty()))
                out.append(v);
        }
        return out;
    }
    const bool fileMode = bool(m_host.open);
    QJsonArray t;
    auto tool = [&t](const QString &name, const QString &title, const QString &desc, const QJsonObject &input,
                     bool readOnly = false) {
        QJsonObject o{{"name", name}, {"title", title}, {"description", desc}, {"inputSchema", input}};
        o.insert("annotations", QJsonObject{{"readOnlyHint", readOnly}, {"destructiveHint", name.startsWith("delete")},
                                            {"openWorldHint", false}});
        t.append(o);
    };
    tool("get_overview", "Drawing overview",
         "Title, pages with their device/link counts, the current page" + QString(fileMode ? " and the open file." : ".")
             + " Start here.",
         schema({}), true);
    tool("list_shapes", "Find shapes",
         "Shapes that can be placed as devices: id, name, group, library. Filter with a query "
         "(words in name, group, keywords, e.g. \"switch 48\", \"firewall\", \"aws\").",
         schema({{"query", prop("string", "Words to match; empty lists everything")},
                 {"limit", prop("integer", "At most this many (default 40)")}}),
         true);
    tool("list_items", "List page content",
         "Devices (with fields and interfaces), links and text/containers of a page.",
         schema({{"page", kPage}}), true);
    tool("get_item", "Item details",
         "Everything about one device, link or text: fields, interfaces, notes with their text, "
         "files and links (names), relations and the links of a device. Accepts an id or a device label.",
         schema({{"id", prop("string", "Item id or device label")}}, {"id"}), true);
    tool("add_device", "Add a device",
         "Place a device. `shape` is a shape id from list_shapes or a plain type such as router, switch, "
         "firewall, server, pc, laptop, access point, cloud. Without x/y it goes next to `near`, or in a "
         "free row under the drawing; call auto_layout when you have added several.",
         schema({{"label", prop("string", "Name shown under the device, e.g. SW-Core. A line break starts a second line, e.g. for the IP address")},
                 {"shape", prop("string", "Shape id or type")},
                 {"page", kPage},
                 {"x", prop("number", "Left, in pixels")},
                 {"y", prop("number", "Top, in pixels")},
                 {"near", prop("string", "Put it next to this device (id or label)")},
                 {"fields", stringMap("hostname, vendor, model, mgmtIp and any custom field (serial, rack…)")},
                 {"interfaces", interfacesSchema()}},
                {"label", "shape"}));
    tool("update_device", "Change a device",
         "Rename, move, resize or change fields/interfaces of a device. Fields are merged (null or "
         "empty removes one); interfaces replace the whole table.",
         schema({{"id", prop("string", "Device id or label")},
                 {"label", prop("string", "New label; a line break starts a second line")},
                 {"x", prop("number", "Left")}, {"y", prop("number", "Top")},
                 {"width", prop("number", "Width")}, {"height", prop("number", "Height")},
                 {"fields", stringMap("Fields to set or remove")},
                 {"interfaces", interfacesSchema()}},
                {"id"}));
    tool("connect", "Connect two devices",
         "Draw a link between two devices of the same page, with interface names on each end.",
         schema({{"from", prop("string", "Device id or label")},
                 {"to", prop("string", "Device id or label")},
                 {"from_interface", prop("string", "Interface on the first device, e.g. Gi1/0/1")},
                 {"to_interface", prop("string", "Interface on the second device")},
                 {"label", prop("string", "Text on the link")},
                 {"speed", prop("string", "1G, 10G…")},
                 {"vlan", prop("string", "VLAN(s)")},
                 {"color", prop("string", "#rrggbb")},
                 {"dash", prop("string", "solid, dash, dot")}},
                {"from", "to"}));
    tool("update_link", "Change a link",
         "Label, interface names, fields or look of a link.",
         schema({{"id", prop("string", "Link id")},
                 {"label", prop("string", "Text on the link")},
                 {"from_interface", prop("string", "Interface at the 'from' end")},
                 {"to_interface", prop("string", "Interface at the 'to' end")},
                 {"fields", stringMap("Fields to set or remove (speed, vlan…)")},
                 {"color", prop("string", "#rrggbb")},
                 {"dash", prop("string", "solid, dash, dot")}},
                {"id"}));
    tool("delete", "Delete items",
         "Delete devices (with their links), links or text boxes.",
         schema({{"ids", QJsonObject{{"type", "array"}, {"items", QJsonObject{{"type", "string"}}},
                                     {"description", "Ids or device labels"}}}},
                {"ids"}));
    tool("set_note", "Write a note",
         "Create or replace a note (title + text, Markdown welcome) on a device or link. "
         "Use it for configurations, procedures, contacts.",
         schema({{"id", prop("string", "Device/link id or device label")},
                 {"title", prop("string", "Note title, e.g. running-config")},
                 {"text", prop("string", "Note text")},
                 {"append", prop("boolean", "Add to the end of the note instead of replacing it")}},
                {"id", "title", "text"}));
    tool("delete_note", "Delete a note", "Remove a note by title.",
         schema({{"id", prop("string", "Device/link id or label")}, {"title", prop("string", "Note title")}},
                {"id", "title"}));
    tool("add_relation", "Relate two devices",
         "A typed relation from one device to another (any page): depends on, protected by, powered by, "
         "managed by, backed up to, redundant with, hosted on, part of… Shown as a dashed arrow.",
         schema({{"from", prop("string", "Device id or label")},
                 {"to", prop("string", "Device id or label")},
                 {"type", prop("string", "Relation type")},
                 {"description", prop("string", "Optional detail")}},
                {"from", "to", "type"}));
    tool("remove_relation", "Remove a relation", "Remove relations from one device to another (of a type, or all).",
         schema({{"from", prop("string", "Device")}, {"to", prop("string", "Device")}, {"type", prop("string", "Only this type")}},
                {"from", "to"}));
    tool("attach", "Attach a file or link",
         "Keep a text file (e.g. a config backup) inside the drawing, or a link to documentation, on a device or link.",
         schema({{"id", prop("string", "Device/link id or device label")},
                 {"name", prop("string", "File name or link title")},
                 {"content", prop("string", "Text content, for a file")},
                 {"url", prop("string", "Address, for a link")},
                 {"description", prop("string", "Optional")}},
                {"id", "name"}));
    tool("add_text", "Add text",
         "A free text box on a page. Without width the box is as wide as its longest line (up to 1200); with a width the "
         "text wraps there. Without height it is as tall as the text.",
         schema({{"text", prop("string", "Text")}, {"page", kPage}, {"x", prop("number", "Left")}, {"y", prop("number", "Top")},
                 {"width", prop("number", "Width")}, {"height", prop("number", "Height")},
                 {"color", prop("string", "Text colour #rrggbb")}},
                {"text"}));
    tool("update_text", "Change a text, container or shape",
         "Change the text, position, size or colour of a text box, callout, container, drawing shape or line "
         "(update_device is for devices). Changing the width or the text of a text box adjusts its height, "
         "unless you give one. Moving a container does not move what is inside it.",
         schema({{"id", prop("string", "Item id, or the first line of its text")},
                 {"text", prop("string", "New text (the title of a container)")},
                 {"x", prop("number", "Left")}, {"y", prop("number", "Top")},
                 {"width", prop("number", "Width")}, {"height", prop("number", "Height")},
                 {"fit", prop("boolean", "Text boxes: resize the box to its text, without wrapping unless width is given")},
                 {"color", prop("string", "Colour #rrggbb: of the text, of a container's frame and title, or of a line")}},
                {"id"}));
    tool("add_container", "Add a container",
         "A titled frame (VLAN, rack, site, zone). With `around`, it encloses those devices.",
         schema({{"title", prop("string", "Title")},
                 {"around", QJsonObject{{"type", "array"}, {"items", QJsonObject{{"type", "string"}}},
                                        {"description", "Devices to enclose (ids or labels)"}}},
                 {"page", kPage},
                 {"x", prop("number", "Left")}, {"y", prop("number", "Top")},
                 {"width", prop("number", "Width")}, {"height", prop("number", "Height")},
                 {"color", prop("string", "Frame colour #rrggbb")}},
                {"title"}));
    {
        QJsonArray shapeIds;
        for (const DrawShapeInfo &d : drawShapes())
            shapeIds.append(d.id);
        tool("add_shape", "Draw a shape",
             "A drawing shape (rectangle, ellipse, star, arrow, cloud...) with fill, outline and optional text inside. "
             "Good for zones, highlights and simple pictures; use add_device for network devices.",
             schema({{"shape", QJsonObject{{"type", "string"}, {"enum", shapeIds}, {"description", "Which shape"}}},
                     {"page", kPage},
                     {"x", prop("number", "Left")}, {"y", prop("number", "Top")},
                     {"width", prop("number", "Width (default 120)")}, {"height", prop("number", "Height (default 80)")},
                     {"text", prop("string", "Text inside (optional)")},
                     {"fill", prop("string", "Fill colour #rrggbb, or \"none\"")},
                     {"outline", prop("string", "Outline colour #rrggbb, or \"none\"")},
                     {"outline_width", prop("number", "Outline width in points")},
                     {"opacity", prop("number", "Fill opacity 0..1 (default 1)")},
                     {"rotation", prop("number", "0, 90, 180 or 270 degrees clockwise")},
                     {"behind", prop("boolean", "Put it behind devices and links (for zones)")}},
                    {"shape"}));
    }
    tool("add_line", "Draw a line",
         "A free line, polyline or polygon through points (not a network link: use connect for that).",
         schema({{"points", QJsonObject{{"type", "array"},
                                        {"items", QJsonObject{{"type", "array"}, {"items", QJsonObject{{"type", "number"}}}}},
                                        {"description", "Points [[x, y], ...], at least 2"}}},
                 {"page", kPage},
                 {"closed", prop("boolean", "Join the last point to the first (polygon)")},
                 {"smooth", prop("boolean", "A curve through the points")},
                 {"color", prop("string", "Line colour #rrggbb")},
                 {"width", prop("number", "Line width in points")},
                 {"fill", prop("string", "Fill colour of a closed line #rrggbb")},
                 {"dash", QJsonObject{{"type", "string"}, {"enum", QJsonArray{"solid", "dash", "dot", "dashdot"}}}},
                 {"arrow_start", QJsonObject{{"type", "string"}, {"enum", QJsonArray{"none", "arrow", "open", "dot"}}}},
                 {"arrow_end", QJsonObject{{"type", "string"}, {"enum", QJsonArray{"none", "arrow", "open", "dot"}}}}},
                {"points"}));
    tool("add_page", "Add a page", "Append a page and return its index.",
         schema({{"name", prop("string", "Page name")}}, {"name"}));
    tool("auto_layout", "Tidy the layout",
         "Arrange devices in tiers (Internet, firewalls, routers, switches, hosts) with fewer crossings.",
         schema({{"page", kPage},
                 {"ids", QJsonObject{{"type", "array"}, {"items", QJsonObject{{"type", "string"}}},
                                     {"description", "Only these devices (default: the whole page)"}}}}));
    if (m_host.arrangeLabels)
        tool("arrange_labels", "Tidy the labels",
             "Move link labels and interface names so they don't cover each other, devices, texts or other "
             "lines. Call it when the diagram is built (auto_layout already does it) and after moving things.",
             schema({{"page", kPage},
                     {"ids", QJsonObject{{"type", "array"}, {"items", QJsonObject{{"type", "string"}}},
                                         {"description", "Only the labels of these links, or of the links of these "
                                                         "devices (default: the whole page)"}}}}));
    tool("search", "Search", "Find text in labels, fields, interfaces, notes, attached configs, links and relations.",
         schema({{"query", prop("string", "Text to find")}}, {"query"}), true);
    tool("inventory", "Inventory", "Tables of devices, links or interfaces across all pages.",
         schema({{"kind", QJsonObject{{"type", "string"}, {"enum", QJsonArray{"devices", "links", "interfaces"}}}}}, {"kind"}),
         true);
    tool("check_ips", "Check IP addresses", "Duplicate or invalid IP addresses across the drawing.", schema({}), true);
    if (m_host.renderPage)
        tool("render_page", "See a page", "A picture (PNG) of a page, to check how the drawing looks.",
             schema({{"page", kPage}}), true);
    if (m_host.exportTo)
        tool("export", "Export",
             "Write the drawing to a file: netd, drawio, vsdx, containerlab, gns3, netbox (a folder), "
             "notes (Markdown), png/svg (current page), pdf.",
             schema({{"format", QJsonObject{{"type", "string"},
                                            {"enum", QJsonArray{"netd", "drawio", "vsdx", "containerlab", "gns3",
                                                                "netbox", "notes", "png", "svg", "pdf"}}}},
                     {"path", prop("string", m_host.fileRoot.isEmpty()
                                                 ? QStringLiteral("Absolute path of the file (a folder for netbox)")
                                                 : QStringLiteral("File name (a folder for netbox), inside %1")
                                                       .arg(QDir::toNativeSeparators(m_host.fileRoot)))}},
                    {"format", "path"}));
    if (m_host.selection) {
        tool("get_selection", "Selection", "Ids of the items the user has selected in the app.", schema({}), true);
        tool("select", "Show items", "Select items in the app and scroll to them (switches page if needed).",
             schema({{"ids", QJsonObject{{"type", "array"}, {"items", QJsonObject{{"type", "string"}}}}}}, {"ids"}));
    }
    if (fileMode) {
        tool("open_file", "Open a drawing", "Open a .netd (or .drawio) file to work on.",
             schema({{"path", prop("string", "Absolute path")}}, {"path"}));
        tool("save_file", "Save the drawing", "Save to the open file, or to `path` as .netd.",
             schema({{"path", prop("string", "Absolute path (default: the open file)")}}));
        tool("new_drawing", "New drawing", "Start an empty drawing (save it with save_file).",
             schema({{"title", prop("string", "Title")}}));
    } else if (m_host.saveOpenFile) {
        tool("save_file", "Save the drawing",
             "Save the drawing to the file open in the app (always that file). It works only if the user "
             "allowed it in the AI menu and has already saved the drawing once; saving can't be undone, so "
             "do it when the user asks. To write a copy use export with format netd.",
             schema({}));
    }
    return t;
}

QString McpEngine::confinePath(const QString &root, const QString &path, QString *error, bool createRoot)
{
    auto fail = [&](const QString &text) {
        if (error) *error = text;
        return QString();
    };
    if (path.trimmed().isEmpty()) return fail(QStringLiteral("Give a path."));
    if (path.contains(QChar('\0'))) return fail(QStringLiteral("Invalid path."));
    if (createRoot)
        QDir().mkpath(root);
    const QString base = QFileInfo(root).canonicalFilePath();
    if (base.isEmpty()) return fail(QStringLiteral("The folder %1 is not available.").arg(root));
    const QString basePrefix = base.endsWith('/') ? base : base + '/';

    QString wanted = QDir::cleanPath(QDir::isAbsolutePath(path) ? path : basePrefix + path);
    // Resolve symlinks (including dangling ones) iteratively so a symlink inside
    // root cannot redirect writes outside root.
    QString real;
    for (int hops = 0; hops < 16; ++hops) {
        QString probe = wanted, rest;
        bool followedLink = false;
        while (true) {
            const QFileInfo fi(probe);
            if (fi.isSymLink()) {
                QString target = fi.symLinkTarget();
                if (target.isEmpty())
                    return fail(QStringLiteral("Cannot use the path %1.").arg(path));
                if (!QDir::isAbsolutePath(target))
                    target = fi.absolutePath() + '/' + target;
                wanted = QDir::cleanPath(rest.isEmpty() ? target : target + '/' + rest);
                followedLink = true;
                break;
            }
            if (fi.exists())
                break;
            const QString up = fi.path();
            if (up == probe)
                break;
            rest = rest.isEmpty() ? fi.fileName() : fi.fileName() + '/' + rest;
            probe = up;
        }
        if (followedLink)
            continue;
        real = QFileInfo(probe).canonicalFilePath();
        if (real.isEmpty())
            return fail(QStringLiteral("Cannot use the path %1.").arg(path));
        if (!rest.isEmpty())
            real += (real.endsWith('/') ? QString() : QStringLiteral("/")) + rest;
        break;
    }
    if (real.isEmpty())
        return fail(QStringLiteral("Too many symbolic links in %1.").arg(path));
#ifdef Q_OS_WIN
    const Qt::CaseSensitivity cs = Qt::CaseInsensitive;
#else
    const Qt::CaseSensitivity cs = Qt::CaseSensitive;
#endif
    if (real.compare(base, cs) != 0 && !real.startsWith(basePrefix, cs))
        return fail(QStringLiteral("Files can only be read and written inside %1 (asked: %2).")
                        .arg(QDir::toNativeSeparators(base), path));
    return real;
}

QJsonObject McpEngine::handle(const QJsonObject &msg, Drawing &d, Change *change, bool readOnly)
{
    const QString method = msg.value("method").toString();
    const QJsonValue id = msg.value("id");
    const bool isRequest = msg.contains("id") && !method.isEmpty();
    auto reply = [&](const QJsonObject &result) {
        return QJsonObject{{"jsonrpc", "2.0"}, {"id", id}, {"result", result}};
    };
    auto fail = [&](int code, const QString &text) {
        return QJsonObject{{"jsonrpc", "2.0"}, {"id", id}, {"error", QJsonObject{{"code", code}, {"message", text}}}};
    };
    if (!isRequest)
        return {};   // notifications (initialized, cancelled…) and responses need no answer
    const QJsonObject params = msg.value("params").toObject();
    if (method == QLatin1String("initialize")) {
        return reply(QJsonObject{
            {"protocolVersion", protocolVersion(params.value("protocolVersion").toString())},
            {"capabilities", QJsonObject{{"tools", QJsonObject{{"listChanged", false}}}}},
            {"serverInfo", QJsonObject{{"name", "netdraft"}, {"title", m_host.name}, {"version", NETD_VERSION}}},
            {"instructions",
             "NetDraft is a network diagram editor. Pages hold devices (shapes with a label, fields such as "
             "hostname/vendor/model/mgmtIp, an interface table and notes), links between devices (with "
             "interface names), relations, text and containers. Typical flow: get_overview, list_shapes to "
             "pick shapes, add_device for each device, connect them, auto_layout (it also tidies the "
             "labels; after later changes call arrange_labels), then render_page (if available) to look at the result. Refer to devices by id or by label."
                 + QString(readOnly ? " This connection is READ ONLY: you can look at the drawing, search it and "
                                      "check it, but not change it."
                       : m_host.save ? " Changes stay in memory until save_file." : " Every change shows up in the open "
                                                                                     "window and can be undone there. "
                                                                                     "Saving is up to the user: call "
                                                                                     "save_file only when they ask.")}});
    }
    if (method == QLatin1String("ping"))
        return reply({});
    if (method == QLatin1String("tools/list"))
        return reply(QJsonObject{{"tools", tools(readOnly)}});
    if (method == QLatin1String("tools/call")) {
        const QString name = params.value("name").toString();
        bool known = false, permitted = false;
        for (const QJsonValue &t : tools())
            if (t.toObject().value("name").toString() == name) {
                known = true;
                permitted = !readOnly
                            || (allowedReadOnly(t.toObject())
                                && !(name == QLatin1String("open_file") && m_host.fileRoot.isEmpty()));
            }
        if (!known)
            return fail(-32602, QStringLiteral("Unknown tool: %1").arg(name));
        if (!permitted)   // a tool error the model can read, not a protocol error
            return reply(QJsonObject{
                {"isError", true},
                {"content", QJsonArray{QJsonObject{
                                {"type", "text"},
                                {"text", QStringLiteral("%1 is not allowed: this connection to NetDraft is read only. "
                                                        "Ask the user for the full-access token to make changes.")
                                             .arg(name)}}}}});
        // All or nothing: a tool that fails half way (say delete with one wrong id
        // among good ones) leaves the drawing as it was.
        Drawing work = d;
        Change c;
        const QJsonObject result = callTool(name, params.value("arguments").toObject(), work, &c);
        if (!result.value("isError").toBool()) {
            d = std::move(work);
            if (change) {
                change->pages.unite(c.pages);
                change->structure |= c.structure;
                if (!c.summary.isEmpty())
                    change->summary += (change->summary.isEmpty() ? QString() : QStringLiteral(", ")) + c.summary;
            }
        }
        return reply(result);
    }
    if (method == QLatin1String("resources/list"))
        return reply(QJsonObject{{"resources", QJsonArray{}}});
    if (method == QLatin1String("prompts/list"))
        return reply(QJsonObject{{"prompts", QJsonArray{}}});
    return fail(-32601, QStringLiteral("Method not found: %1").arg(method));
}

QJsonObject McpEngine::callTool(const QString &name, const QJsonObject &a, Drawing &d, Change *change)
{
    Change dummy;
    Change &ch = change ? *change : dummy;
    try {
        if (d.pages.isEmpty()) {
            Document p;
            p.pageId = Document::newId();
            p.pageName = QStringLiteral("Page-1");
            d.pages << p;
            ch.structure = true;
        }
        const int current = std::clamp(m_host.currentPage ? m_host.currentPage() : 0, 0, int(d.pages.size()) - 1);
        auto pageOf = [&](const QJsonValue &v) {
            if (v.isDouble()) {
                const int p = v.toInt();
                if (p < 0 || p >= d.pages.size()) throw ToolError{QStringLiteral("No page %1 (there are %2).").arg(p).arg(d.pages.size())};
                return p;
            }
            if (v.isString() && !v.toString().isEmpty()) {
                bool num = false;
                const int p = v.toString().toInt(&num);
                if (num && p >= 0 && p < d.pages.size()) return p;
                for (int i = 0; i < d.pages.size(); ++i)
                    if (lc(d.pages[i].pageName) == lc(v.toString())) return i;
                throw ToolError{QStringLiteral("No page named \"%1\".").arg(v.toString())};
            }
            return current;
        };
        auto need = [&](const QString &ref, Ref::Kind kind = Ref::None, int prefer = -1) {
            const Ref r = findItem(d, ref, prefer < 0 ? current : prefer);
            if (r.kind == Ref::None)
                throw ToolError{QStringLiteral("Nothing called \"%1\". Use list_items to see ids and labels.").arg(ref)};
            if (kind != Ref::None && r.kind != kind)
                throw ToolError{QStringLiteral("\"%1\" is not a %2.%3")
                                    .arg(ref, kind == Ref::NodeK ? "device" : kind == Ref::LinkK ? "link" : "text, container or shape",
                                         r.kind == Ref::AnnK   ? " Use update_text to change it."
                                         : r.kind == Ref::NodeK && kind == Ref::AnnK ? " Use update_device to change it."
                                         : r.kind == Ref::LinkK && kind == Ref::AnnK ? " Use update_link to change it."
                                                                                     : "")};
            return r;
        };
        // Sizes a text box to its text; width <= 0: as wide as the text needs.
        auto fitText = [&](Annotation &x, qreal width) {
            if (width > 0) x.rect.setWidth(width);
            if (!m_host.textSize) return;
            const QSizeF size = m_host.textSize(x, width);
            if (width <= 0) x.rect.setWidth(extent(size.width(), 8.0));
            x.rect.setHeight(extent(size.height(), 8.0));
        };
        auto touch = [&](int page, const QString &what) {
            ch.pages.insert(page);
            if (!ch.summary.isEmpty()) ch.summary += QStringLiteral(", ");
            ch.summary += what;
        };
        auto shapeEntry = [&](const QString &id) -> ShapeEntry {
            if (m_host.shapes)
                for (const ShapeEntry &s : m_host.shapes())
                    if (s.id == id) return s;
            return ShapeEntry{id, id, {}, {}, {}, {64, 64}, {}};
        };

        if (name == QLatin1String("get_overview")) {
            QJsonArray pages;
            for (int p = 0; p < d.pages.size(); ++p) {
                const Document &doc = d.pages[p];
                QJsonObject o{{"index", p}, {"name", doc.pageName}, {"devices", int(doc.nodes.size())},
                              {"links", int(doc.links.size())}, {"texts", int(doc.annotations.size())}};
                if (doc.isBackground) o.insert("background", true);
                pages.append(o);
            }
            QJsonObject o{{"title", d.title}, {"pages", pages}, {"currentPage", current}};
            if (m_host.filePath) o.insert("file", m_host.filePath());
            return jsonResult(o);
        }
        if (name == QLatin1String("list_shapes")) {
            const QStringList words = a.value("query").toString().toLower().split(' ', Qt::SkipEmptyParts);
            const int limit = a.value("limit").toInt(40);
            QJsonArray out;
            int total = 0;
            for (const ShapeEntry &s : m_host.shapes ? m_host.shapes() : QList<ShapeEntry>()) {
                const QString hay = (s.id + ' ' + s.name + ' ' + s.group + ' ' + s.library + ' ' + s.keywords.join(' ')).toLower();
                bool ok = true;
                for (const QString &w : words) ok = ok && hay.contains(w);
                if (!ok) continue;
                if (++total > limit) continue;
                QJsonObject o{{"id", s.id}, {"name", s.name}, {"group", s.group}, {"library", s.library}};
                if (!s.portNames.isEmpty()) o.insert("ports", QJsonArray::fromStringList(s.portNames));
                out.append(o);
            }
            return jsonResult(QJsonObject{{"shapes", out}, {"total", total}});
        }
        if (name == QLatin1String("list_items")) {
            const int p = pageOf(a.value("page"));
            const Document &doc = d.pages[p];
            QJsonArray nodes, links, anns;
            for (const Node &n : doc.nodes) nodes.append(nodeSummary(n));
            for (const Link &l : doc.links) links.append(linkSummary(doc, l));
            for (const Annotation &x : doc.annotations) anns.append(annSummary(x));
            return jsonResult(QJsonObject{{"page", p}, {"name", doc.pageName}, {"devices", nodes}, {"links", links}, {"texts", anns}});
        }
        if (name == QLatin1String("get_item")) {
            const Ref r = need(a.value("id").toString());
            const Document &doc = d.pages[r.page];
            QJsonObject o;
            auto notes = [](const QList<Note> &ns) {
                QJsonArray arr;
                for (const Note &n : ns) arr.append(QJsonObject{{"title", n.title}, {"text", n.body}});
                return arr;
            };
            auto files = [](const QVariantMap &props) {
                QJsonArray arr;
                for (const Attachment &at : attachmentsOf(props)) {
                    QJsonObject f{{"name", at.name}};
                    if (at.isFile()) {
                        f.insert("size", int(at.data.size()));
                        if (at.isText() && at.data.size() < 20000) f.insert("text", QString::fromUtf8(at.data));
                    } else {
                        f.insert("url", at.url);
                    }
                    if (!at.description.isEmpty()) f.insert("description", at.description);
                    arr.append(f);
                }
                return arr;
            };
            if (r.kind == Ref::NodeK) {
                const Node &n = doc.nodes[r.index];
                o = nodeSummary(n);
                o.insert("type", "device");
                o.insert("page", r.page);
                o.insert("notes", notes(n.notes));
                o.insert("files", files(n.properties));
                QJsonArray rel;
                for (const Relation &x : relationsOf(n.properties)) {
                    const Ref t = findItem(d, x.target, r.page);
                    rel.append(QJsonObject{{"type", x.type}, {"to", x.target},
                                           {"toLabel", t.kind == Ref::NodeK ? d.pages[t.page].nodes[t.index].label : QString()},
                                           {"description", x.description}});
                }
                o.insert("relations", rel);
                QJsonArray links;
                for (const Link &l : doc.links)
                    if (l.fromNode == n.id || l.toNode == n.id) links.append(linkSummary(doc, l));
                o.insert("links", links);
            } else if (r.kind == Ref::LinkK) {
                const Link &l = doc.links[r.index];
                o = linkSummary(doc, l);
                o.insert("type", "link");
                o.insert("page", r.page);
                o.insert("notes", notes(l.notes));
                o.insert("files", files(l.properties));
            } else {
                o = annSummary(doc.annotations[r.index]);
                o.insert("type", "text");
                o.insert("page", r.page);
            }
            return jsonResult(o);
        }
        if (name == QLatin1String("add_device")) {
            const int p = pageOf(a.value("page"));
            Document &doc = d.pages[p];
            const QString shapeText = a.value("shape").toString();
            QString shape = m_host.resolveShape ? m_host.resolveShape(shapeText) : shapeText;
            if (shape.isEmpty()) throw ToolError{QStringLiteral("No shape matches \"%1\". Try list_shapes.").arg(shapeText)};
            const ShapeEntry s = shapeEntry(shape);
            Node n;
            n.id = Document::newId();
            n.stencilId = shape;
            n.label = a.value("label").toString();
            n.size = s.size;
            qreal z = 0;
            for (const Node &o : doc.nodes) z = std::max(z, o.z);
            n.z = z + 1;
            mergeFields(n.properties, a.value("fields").toObject());
            if (a.contains("interfaces")) setInterfaces(n.properties, interfacesFrom(a.value("interfaces").toArray()));
            if (a.contains("x") && a.contains("y")) {
                n.pos = QPointF(coord(a.value("x")), coord(a.value("y")));
            } else {
                const Node *near = nullptr;
                if (a.contains("near")) {
                    const Ref r = need(a.value("near").toString(), Ref::NodeK, p);
                    if (r.page == p) near = &doc.nodes[r.index];
                }
                n.pos = freeSpot(doc, n.size, near);
            }
            doc.nodes << n;
            touch(p, QStringLiteral("add_device %1").arg(oneLine(n.label)));
            return jsonResult(QJsonObject{{"id", n.id}, {"page", p}, {"shape", shape}, {"x", qRound(n.pos.x())}, {"y", qRound(n.pos.y())}});
        }
        if (name == QLatin1String("update_device")) {
            const Ref r = need(a.value("id").toString(), Ref::NodeK);
            Node &n = d.pages[r.page].nodes[r.index];
            if (a.contains("label")) n.label = a.value("label").toString();
            if (a.contains("x")) n.pos.setX(coord(a.value("x")));
            if (a.contains("y")) n.pos.setY(coord(a.value("y")));
            if (a.contains("width")) n.size.setWidth(extent(a.value("width"), 8.0));
            if (a.contains("height")) n.size.setHeight(extent(a.value("height"), 8.0));
            mergeFields(n.properties, a.value("fields").toObject());
            if (a.contains("interfaces")) setInterfaces(n.properties, interfacesFrom(a.value("interfaces").toArray()));
            touch(r.page, QStringLiteral("update_device %1").arg(oneLine(n.label)));
            return jsonResult(nodeSummary(n));
        }
        if (name == QLatin1String("connect")) {
            const Ref ra = need(a.value("from").toString(), Ref::NodeK);
            const Ref rb = need(a.value("to").toString(), Ref::NodeK, ra.page);
            if (ra.page != rb.page)
                throw ToolError{QStringLiteral("The two devices are on different pages: links stay on one page (use add_relation across pages).")};
            if (ra.index == rb.index) throw ToolError{QStringLiteral("A device can't be linked to itself.")};
            Document &doc = d.pages[ra.page];
            Link l;
            l.id = Document::newId();
            l.fromNode = doc.nodes[ra.index].id;
            l.toNode = doc.nodes[rb.index].id;
            l.label = a.value("label").toString();
            auto set = [&](const char *key, const char *arg) {
                const QString v = a.value(arg).toString().trimmed();
                if (!v.isEmpty()) l.properties.insert(key, v);
            };
            set("fromIf", "from_interface");
            set("toIf", "to_interface");
            set("speed", "speed");
            set("vlan", "vlan");
            if (a.contains("color")) {
                const QString c = a.value("color").toString().trimmed();
                static const QRegularExpression hex(QStringLiteral("^#[0-9a-fA-F]{6}$"));
                if (!c.isEmpty() && !hex.match(c).hasMatch())
                    throw ToolError{QStringLiteral("Colours are #rrggbb.")};
                l.style.color = c.toLower();
            }
            if (a.contains("dash")) {
                const QString v = a.value("dash").toString().trimmed().toLower();
                if (v.isEmpty() || v == QLatin1String("solid"))
                    l.style.dash.clear();
                else if (v == QLatin1String("dash") || v == QLatin1String("dot") || v == QLatin1String("dashdot"))
                    l.style.dash = v;
                else
                    throw ToolError{QStringLiteral("Dash must be solid, dash, dot or dashdot.")};
            }
            doc.links << l;
            touch(ra.page, QStringLiteral("connect %1–%2").arg(oneLine(doc.nodes[ra.index].label), oneLine(doc.nodes[rb.index].label)));
            return jsonResult(QJsonObject{{"id", l.id}, {"page", ra.page}});
        }
        if (name == QLatin1String("update_link")) {
            const Ref r = need(a.value("id").toString(), Ref::LinkK);
            Link &l = d.pages[r.page].links[r.index];
            if (a.contains("label")) l.label = a.value("label").toString();
            QJsonObject f = a.value("fields").toObject();
            if (a.contains("from_interface")) f.insert("fromIf", a.value("from_interface"));
            if (a.contains("to_interface")) f.insert("toIf", a.value("to_interface"));
            mergeFields(l.properties, f);
            if (a.contains("color")) {
                const QString c = a.value("color").toString().trimmed();
                static const QRegularExpression hex(QStringLiteral("^#[0-9a-fA-F]{6}$"));
                if (!c.isEmpty() && !hex.match(c).hasMatch())
                    throw ToolError{QStringLiteral("Colours are #rrggbb.")};
                l.style.color = c.toLower();
            }
            if (a.contains("dash")) {
                const QString v = a.value("dash").toString().trimmed().toLower();
                if (v.isEmpty() || v == QLatin1String("solid"))
                    l.style.dash.clear();
                else if (v == QLatin1String("dash") || v == QLatin1String("dot") || v == QLatin1String("dashdot"))
                    l.style.dash = v;
                else
                    throw ToolError{QStringLiteral("Dash must be solid, dash, dot or dashdot.")};
            }
            touch(r.page, QStringLiteral("update_link"));
            return jsonResult(linkSummary(d.pages[r.page], l));
        }
        if (name == QLatin1String("delete")) {
            // Find everything first: an unknown id changes nothing. A link that
            // went away with its device is not an error.
            QList<std::pair<int, QString>> targets;   // page, item id
            for (const QJsonValue &v : a.value("ids").toArray()) {
                const Ref r = need(v.toString());
                const Document &doc = d.pages[r.page];
                targets << std::pair{r.page, r.kind == Ref::NodeK   ? doc.nodes[r.index].id
                                             : r.kind == Ref::LinkK ? doc.links[r.index].id
                                                                    : doc.annotations[r.index].id};
            }
            auto indexOf = [](const auto &list, const QString &id) -> qsizetype {
                for (qsizetype i = 0; i < list.size(); ++i)
                    if (list[i].id == id) return i;
                return -1;
            };
            if (targets.isEmpty()) throw ToolError{QStringLiteral("Nothing deleted: give the ids of the items.")};
            QStringList done;
            // What was deleted: kind, name if it has one, id.
            auto deleted = [&](int page, const QString &kind, const QString &title, const QString &id) {
                const QString what = title.isEmpty() ? kind : QStringLiteral("%1 \"%2\"").arg(kind, title);
                done << QStringLiteral("%1 (%2)").arg(what, id);
                touch(page, QStringLiteral("delete %1").arg(title.isEmpty() ? kind : title));
            };
            for (const auto &[page, id] : targets) {
                Document &doc = d.pages[page];
                const qsizetype n = indexOf(doc.nodes, id);
                if (n >= 0) {
                    deleted(page, QStringLiteral("device"), oneLine(doc.nodes[n].label), id);
                    doc.nodes.removeAt(n);
                    doc.links.erase(std::remove_if(doc.links.begin(), doc.links.end(),
                                                   [&](const Link &l) { return l.fromNode == id || l.toNode == id; }),
                                    doc.links.end());
                } else if (const qsizetype l = indexOf(doc.links, id); l >= 0) {
                    deleted(page, QStringLiteral("link"), oneLine(doc.links[l].label), id);
                    doc.links.removeAt(l);
                } else if (const qsizetype t = indexOf(doc.annotations, id); t >= 0) {
                    const Annotation &an = doc.annotations[t];
                    deleted(page, an.kind == QLatin1String("path") ? QStringLiteral("line") : an.kind,
                            an.text.section('\n', 0, 0), id);
                    doc.annotations.removeAt(t);
                }   // else already gone with its device
            }
            return textResult(QStringLiteral("Deleted %1 item(s): %2").arg(done.size()).arg(done.join(", ")));
        }
        if (name == QLatin1String("set_note") || name == QLatin1String("delete_note")) {
            const Ref r = need(a.value("id").toString());
            if (r.kind == Ref::AnnK) throw ToolError{QStringLiteral("Notes go on devices and links.")};
            Document &doc = d.pages[r.page];
            QList<Note> &notes = r.kind == Ref::NodeK ? doc.nodes[r.index].notes : doc.links[r.index].notes;
            const QString title = a.value("title").toString().trimmed();
            int at = -1;
            for (int i = 0; i < notes.size(); ++i)
                if (lc(notes[i].title) == lc(title)) at = i;
            if (name == QLatin1String("delete_note")) {
                if (at < 0) throw ToolError{QStringLiteral("No note \"%1\".").arg(title)};
                notes.removeAt(at);
            } else if (at < 0) {
                notes << Note{title, a.value("text").toString()};
            } else if (a.value("append").toBool()) {
                notes[at].body += (notes[at].body.endsWith('\n') || notes[at].body.isEmpty() ? QString() : QStringLiteral("\n"))
                    + a.value("text").toString();
            } else {
                notes[at].body = a.value("text").toString();
            }
            touch(r.page, QStringLiteral("%1 %2").arg(name, title));
            return textResult(QStringLiteral("Done."));
        }
        if (name == QLatin1String("add_relation") || name == QLatin1String("remove_relation")) {
            const Ref ra = need(a.value("from").toString(), Ref::NodeK);
            const Ref rb = need(a.value("to").toString(), Ref::NodeK);
            Node &n = d.pages[ra.page].nodes[ra.index];
            const QString target = d.pages[rb.page].nodes[rb.index].id;
            QList<Relation> rels = relationsOf(n.properties);
            if (name == QLatin1String("add_relation")) {
                rels << Relation{a.value("type").toString(), target, a.value("description").toString()};
            } else {
                const QString type = lc(a.value("type").toString());
                const auto before = rels.size();
                rels.erase(std::remove_if(rels.begin(), rels.end(), [&](const Relation &x) {
                               return x.target == target && (type.isEmpty() || lc(x.type) == type);
                           }),
                           rels.end());
                if (rels.size() == before) throw ToolError{QStringLiteral("No such relation.")};
            }
            setRelations(n.properties, rels);
            touch(ra.page, name);
            return textResult(QStringLiteral("Done."));
        }
        if (name == QLatin1String("attach")) {
            const Ref r = need(a.value("id").toString());
            if (r.kind == Ref::AnnK) throw ToolError{QStringLiteral("Files go on devices and links.")};
            const QString attName = a.value("name").toString();
            for (const QChar c : attName)
                if (c.unicode() < 0x20)
                    throw ToolError{QStringLiteral("Attachment name contains invalid control characters.")};
            Document &doc = d.pages[r.page];
            QVariantMap &props = r.kind == Ref::NodeK ? doc.nodes[r.index].properties : doc.links[r.index].properties;
            QList<Attachment> list = attachmentsOf(props);
            if (a.contains("url")) {
                list << Attachment{attName, a.value("url").toString(), {}, a.value("description").toString()};
            } else {
                const QByteArray content = a.value("content").toString().toUtf8();
                if (content.size() > 20 * 1024 * 1024)
                    throw ToolError{QStringLiteral("Attachment content exceeds 20 MB limit.")};
                list << Attachment{attName, {}, content, a.value("description").toString()};
            }
            setAttachments(props, list);
            touch(r.page, QStringLiteral("attach %1").arg(attName));
            return textResult(QStringLiteral("Done."));
        }
        if (name == QLatin1String("add_text") || name == QLatin1String("add_container")) {
            const int p = pageOf(a.value("page"));
            Document &doc = d.pages[p];
            const bool container = name == QLatin1String("add_container");
            Annotation x = makeAnnotation(container ? QStringLiteral("container") : QStringLiteral("text"));
            x.text = a.value(container ? "title" : "text").toString();
            if (container && a.contains("around")) {
                QRectF box;
                for (const QJsonValue &v : a.value("around").toArray()) {
                    const Ref r = need(v.toString(), Ref::NodeK, p);
                    if (r.page != p) continue;
                    box |= QRectF(doc.nodes[r.index].pos, doc.nodes[r.index].size);
                }
                if (!box.isNull()) x.rect = box.adjusted(-40, -50, 40, 50);
            }
            if (!container)
                fitText(x, a.contains("width") ? extent(a.value("width"), 8.0) : 0);
            if (!container || !a.contains("around")) {
                const QRectF content = contentRect(doc);
                x.rect.moveTopLeft(content.isNull() ? QPointF(40, 40) : QPointF(content.left(), content.top() - x.rect.height() - 30));
            }
            if (a.contains("x")) x.rect.moveLeft(coord(a.value("x")));
            if (a.contains("y")) x.rect.moveTop(coord(a.value("y")));
            if (a.contains("width")) x.rect.setWidth(extent(a.value("width"), 8.0));
            if (a.contains("height")) x.rect.setHeight(extent(a.value("height"), 8.0));
            if (a.contains("color")) {
                const QString c = a.value("color").toString().trimmed();
                static const QRegularExpression hex(QStringLiteral("^#[0-9a-fA-F]{6}$"));
                if (!c.isEmpty() && !hex.match(c).hasMatch())
                    throw ToolError{QStringLiteral("Colours are #rrggbb.")};
                if (container) x.style.line = c.toLower();
                if (!c.isEmpty()) x.style.textColor = c.toLower();
            }
            if (container) x.z = -1;
            doc.annotations << x;
            touch(p, QStringLiteral("%1 %2").arg(name, x.text));
            return jsonResult(QJsonObject{{"id", x.id}, {"page", p}, {"width", qRound(x.rect.width())},
                                          {"height", qRound(x.rect.height())}});
        }
        if (name == QLatin1String("update_text")) {
            const Ref r = need(a.value("id").toString(), Ref::AnnK);
            Annotation x = d.pages[r.page].annotations[r.index];   // a copy: an error changes nothing
            const bool line = x.kind == QLatin1String("path");
            const bool liveNote = x.kind == QLatin1String("callout") && x.noteIndex >= 0;
            const bool textBox = (x.kind == QLatin1String("text") || x.kind == QLatin1String("callout")) && !liveNote;
            const bool fit = a.value("fit").toBool();
            if (a.contains("text")) {
                if (line) throw ToolError{QStringLiteral("A line has no text.")};
                if (liveNote) throw ToolError{QStringLiteral("This callout shows a note: change it with set_note.")};
                x.text = a.value("text").toString();
            }
            if (fit && !textBox) throw ToolError{QStringLiteral("Only text boxes can be fitted to their text.")};
            QRectF box = x.rect;
            if (a.contains("x")) box.moveLeft(coord(a.value("x")));
            if (a.contains("y")) box.moveTop(coord(a.value("y")));
            if (a.contains("width")) box.setWidth(extent(a.value("width"), 8.0));
            if (a.contains("height")) box.setHeight(extent(a.value("height"), 8.0));
            if (line) {
                resizePath(x, box);
            } else {
                x.rect = box;
                if (textBox && (fit || ((a.contains("width") || a.contains("text")) && !a.contains("height"))))
                    fitText(x, fit && !a.contains("width") ? 0 : box.width());
                if (fit && a.contains("height")) x.rect.setHeight(box.height());
            }
            if (a.contains("color")) {
                const QString c = a.value("color").toString().trimmed().toLower();
                static const QRegularExpression hex(QStringLiteral("^#[0-9a-f]{6}$"));
                if (!hex.match(c).hasMatch()) throw ToolError{QStringLiteral("Colours are #rrggbb.")};
                if (line || x.kind == QLatin1String("container")) x.style.line = c;
                if (!line) x.style.textColor = c;
            }
            d.pages[r.page].annotations[r.index] = x;
            touch(r.page, QStringLiteral("update_text %1").arg(x.text.section('\n', 0, 0)));
            return jsonResult(annSummary(x));
        }
        if (name == QLatin1String("add_shape") || name == QLatin1String("add_line")) {
            const int p = pageOf(a.value("page"));
            Document &doc = d.pages[p];
            auto color = [&](const char *key, QString &out) {
                if (!a.contains(key)) return;
                const QString c = a.value(key).toString().trimmed();
                if (c.compare("none", Qt::CaseInsensitive) == 0 || c.isEmpty()) { out.clear(); return; }
                static const QRegularExpression hex(QStringLiteral("^#[0-9a-fA-F]{6}$"));
                if (!hex.match(c).hasMatch()) throw ToolError{QStringLiteral("Colours are #rrggbb.")};
                out = c.toLower();
            };
            Annotation x;
            if (name == QLatin1String("add_shape")) {
                x = makeAnnotation(QStringLiteral("shape"));
                x.shape = a.value("shape").toString();
                if (!isDrawShape(x.shape)) throw ToolError{QStringLiteral("Unknown shape \"%1\".").arg(x.shape.left(40))};
                const QRectF content = contentRect(doc);
                x.rect.moveTopLeft(content.isNull() ? QPointF(40, 40) : QPointF(content.right() + 40, content.top()));
                if (a.contains("x")) x.rect.moveLeft(coord(a.value("x")));
                if (a.contains("y")) x.rect.moveTop(coord(a.value("y")));
                if (a.contains("width")) x.rect.setWidth(extent(a.value("width"), 4.0));
                if (a.contains("height")) x.rect.setHeight(extent(a.value("height"), 4.0));
                x.text = a.value("text").toString();
                color("fill", x.style.fill);
                color("outline", x.style.line);
                if (a.contains("outline_width")) x.style.lineWidth = std::clamp(a.value("outline_width").toDouble(2), 0.0, 40.0);
                if (a.contains("opacity")) x.style.fillOpacity = std::clamp(a.value("opacity").toDouble(1), 0.0, 1.0);
                if (a.contains("rotation")) rotateDrawing(x, int(std::fmod(std::clamp(a.value("rotation").toDouble(), -1e6, 1e6), 360.0)) / 90 * 90);
            } else {
                x = makeAnnotation(QStringLiteral("path"));
                x.points.clear();
                for (const QJsonValue &v : a.value("points").toArray()) {
                    const QJsonArray pt = v.toArray();
                    if (pt.size() >= 2) x.points << QPointF(coord(pt.at(0)), coord(pt.at(1)));
                    if (x.points.size() > 5000) break;
                }
                if (x.points.size() < 2) throw ToolError{QStringLiteral("A line needs at least 2 points.")};
                x.rect = QRectF();
                x.closed = a.value("closed").toBool() && x.points.size() >= 3;
                x.smooth = a.value("smooth").toBool();
                normalizePath(x);
                color("color", x.style.line);
                color("fill", x.style.fill);
                if (a.contains("width")) x.style.lineWidth = std::clamp(a.value("width").toDouble(2), 0.0, 40.0);
                static const QStringList dashes{"solid", "dash", "dot", "dashdot"}, ends{"none", "arrow", "open", "dot"};
                if (dashes.contains(a.value("dash").toString())) x.style.dash = a.value("dash").toString();
                if (ends.contains(a.value("arrow_start").toString())) x.style.arrowStart = a.value("arrow_start").toString();
                if (ends.contains(a.value("arrow_end").toString())) x.style.arrowEnd = a.value("arrow_end").toString();
            }
            // Stacked with the devices: on top, or behind everything but containers.
            qreal top = 0, bottom = 0;
            for (const Node &n : doc.nodes) top = std::max(top, n.z);
            for (const Annotation &o : doc.annotations)
                if (o.kind == QLatin1String("shape") || o.kind == QLatin1String("path")) {
                    top = std::max(top, o.z);
                    bottom = std::min(bottom, o.z);
                }
            x.z = a.value("behind").toBool() ? bottom - 1 : top + 1;
            doc.annotations << x;
            touch(p, QStringLiteral("%1 %2").arg(name, x.kind == QLatin1String("shape") ? x.shape : QStringLiteral("line")));
            return jsonResult(QJsonObject{{"id", x.id}, {"page", p}});
        }
        if (name == QLatin1String("add_page")) {
            Document p;
            p.pageId = Document::newId();
            p.pageName = a.value("name").toString();
            d.pages << p;
            ch.structure = true;
            touch(int(d.pages.size()) - 1, QStringLiteral("add_page %1").arg(p.pageName));
            return jsonResult(QJsonObject{{"index", int(d.pages.size()) - 1}});
        }
        if (name == QLatin1String("auto_layout")) {
            const int p = pageOf(a.value("page"));
            Document &doc = d.pages[p];
            QSet<QString> only;
            for (const QJsonValue &v : a.value("ids").toArray()) {
                const Ref r = need(v.toString(), Ref::NodeK, p);
                if (r.page == p) only.insert(doc.nodes[r.index].id);
            }
            QList<LayoutNode> ln;
            QRectF box;
            QList<int> idx;
            for (int i = 0; i < doc.nodes.size(); ++i) {
                const Node &n = doc.nodes[i];
                if (n.locked || (!only.isEmpty() && !only.contains(n.id))) continue;
                ln << LayoutNode{n.id, n.size, typeRank(n.stencilId + ' ' + n.label)};
                box |= QRectF(n.pos, n.size);
                idx << i;
            }
            if (ln.size() < 2) return textResult(QStringLiteral("Nothing to arrange."));
            QSet<QString> ids;
            for (const LayoutNode &x : ln) ids.insert(x.id);
            QList<QPair<QString, QString>> edges;
            for (const Link &l : doc.links)
                if (ids.contains(l.fromNode) && ids.contains(l.toNode)) edges << qMakePair(l.fromNode, l.toNode);
            const QHash<QString, QPointF> pos = layeredLayout(ln, edges, snap(box.topLeft()));
            for (int i : idx)
                doc.nodes[i].pos = snap(pos.value(doc.nodes[i].id, doc.nodes[i].pos));
            for (Link &l : doc.links)
                if (ids.contains(l.fromNode) || ids.contains(l.toNode)) l.waypoints.clear();
            if (m_host.arrangeLabels)
                m_host.arrangeLabels(doc, {});
            touch(p, QStringLiteral("auto_layout"));
            return textResult(QStringLiteral("Arranged %1 devices.").arg(ln.size()));
        }
        if (name == QLatin1String("arrange_labels") && m_host.arrangeLabels) {
            const int p = pageOf(a.value("page"));
            Document &doc = d.pages[p];
            QStringList ids;
            for (const QJsonValue &v : a.value("ids").toArray()) {
                const Ref r = need(v.toString(), Ref::None, p);
                if (r.page != p)
                    throw ToolError{QStringLiteral("\"%1\" is not on page %2.").arg(v.toString()).arg(p)};
                if (r.kind == Ref::LinkK) {
                    ids << doc.links[r.index].id;
                } else if (r.kind == Ref::NodeK) {
                    for (const Link &l : doc.links)
                        if (l.fromNode == doc.nodes[r.index].id || l.toNode == doc.nodes[r.index].id)
                            ids << l.id;
                } else {
                    throw ToolError{QStringLiteral("\"%1\" is not a device or link.").arg(v.toString())};
                }
            }
            if (!a.value("ids").toArray().isEmpty() && ids.isEmpty())
                return textResult(QStringLiteral("Those devices have no links."));
            const int moved = m_host.arrangeLabels(doc, ids);
            if (moved > 0)
                touch(p, QStringLiteral("arrange_labels"));
            return textResult(moved > 0 ? QStringLiteral("Moved the labels of %1 links.").arg(moved)
                                        : QStringLiteral("The labels already fit."));
        }
        if (name == QLatin1String("search")) {
            QJsonArray out;
            for (const SearchHit &h : searchDrawing(d, a.value("query").toString()))
                out.append(QJsonObject{{"page", h.page}, {"id", h.itemId}, {"kind", h.kind}, {"title", h.title},
                                       {"where", h.where}, {"text", h.snippet}});
            return jsonResult(QJsonObject{{"hits", out}});
        }
        if (name == QLatin1String("inventory")) {
            const QString kind = a.value("kind").toString();
            QList<QStringList> rows;
            if (kind == QLatin1String("links")) rows = linkInventory(d);
            else if (kind == QLatin1String("interfaces")) rows = interfaceInventory(d);
            else rows = deviceInventory(d, [this](const QString &id) {
                if (m_host.shapes)
                    for (const ShapeEntry &s : m_host.shapes())
                        if (s.id == id) return s.name;
                return id;
            });
            QJsonArray out;
            for (const QJsonObject &o : rowsToObjects(rows)) out.append(o);
            return jsonResult(QJsonObject{{kind, out}});
        }
        if (name == QLatin1String("check_ips")) {
            QJsonArray out;
            for (const IpIssue &i : checkIpAddresses(d)) {
                QJsonArray uses;
                for (const IpUse &u : i.uses) uses.append(QJsonObject{{"page", u.page}, {"device", u.device}, {"where", u.where}});
                out.append(QJsonObject{{"ip", i.ip}, {"problem", i.duplicate ? "duplicate" : "invalid"}, {"used", uses}});
            }
            return jsonResult(QJsonObject{{"issues", out}});
        }
        if (name == QLatin1String("render_page")) {
            const int p = pageOf(a.value("page"));
            const QByteArray png = m_host.renderPage(d, p);
            if (png.isEmpty()) throw ToolError{QStringLiteral("Cannot draw the page.")};
            return QJsonObject{{"content", QJsonArray{QJsonObject{{"type", "image"}, {"mimeType", "image/png"},
                                                                  {"data", QString::fromLatin1(png.toBase64())}}}}};
        }
        // Paths of the file tools, inside fileRoot when there is one.
        auto filePath = [&](const QString &path, bool createRoot = true) {
            if (m_host.fileRoot.isEmpty() || path.isEmpty()) return path;
            QString err;
            const QString inside = confinePath(m_host.fileRoot, path, &err, createRoot);
            if (inside.isEmpty()) throw ToolError{err};
            return inside;
        };
        if (name == QLatin1String("export")) {
            const QString path = filePath(a.value("path").toString());
            const QString err = m_host.exportTo(a.value("format").toString(), path, d);
            if (!err.isEmpty()) throw ToolError{err};
            return textResult(QStringLiteral("Written to %1").arg(QDir::toNativeSeparators(path)));
        }
        if (name == QLatin1String("get_selection"))
            return jsonResult(QJsonObject{{"ids", QJsonArray::fromStringList(m_host.selection())}});
        if (name == QLatin1String("select")) {
            QStringList ids;
            int page = -1;
            for (const QJsonValue &v : a.value("ids").toArray()) {
                const Ref r = need(v.toString());
                if (page < 0) page = r.page;
                if (r.page != page) continue;
                const Document &doc = d.pages[r.page];
                ids << (r.kind == Ref::NodeK ? doc.nodes[r.index].id : r.kind == Ref::LinkK ? doc.links[r.index].id
                                                                                          : doc.annotations[r.index].id);
            }
            m_host.select(page, ids);
            return textResult(QStringLiteral("Selected %1 item(s).").arg(ids.size()));
        }
        if (name == QLatin1String("open_file")) {
            Drawing loaded;
            const QString err = m_host.open(filePath(a.value("path").toString(), false), loaded);
            if (!err.isEmpty()) throw ToolError{err};
            d = std::move(loaded);
            ch.structure = true;
            return textResult(QStringLiteral("Opened %1").arg(a.value("path").toString()));
        }
        if (name == QLatin1String("save_file")) {
            if (!m_host.save) {   // in the app
                if (a.contains("path"))
                    throw ToolError{QStringLiteral("save_file only saves the file open in NetDraft, without a path. "
                                                   "To write a copy use export with format netd.")};
                QString saved;
                const QString err = m_host.saveOpenFile(&saved);
                if (!err.isEmpty()) throw ToolError{err};
                return textResult(saved);
            }
            const QString err = m_host.save(filePath(a.value("path").toString()), d);
            if (!err.isEmpty()) throw ToolError{err};
            return textResult(QStringLiteral("Saved %1").arg(m_host.filePath ? m_host.filePath() : a.value("path").toString()));
        }
        if (name == QLatin1String("new_drawing")) {
            d = Drawing{};
            if (m_host.reset) m_host.reset();
            d.title = a.value("title").toString();
            Document p;
            p.pageId = Document::newId();
            p.pageName = QStringLiteral("Page-1");
            d.pages << p;
            ch.structure = true;
            return textResult(QStringLiteral("New drawing."));
        }
        return textResult(QStringLiteral("Unknown tool %1").arg(name), true);
    } catch (const ToolError &e) {
        return textResult(e.text, true);
    }
}

} // namespace netd
