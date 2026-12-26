// SPDX-License-Identifier: GPL-3.0-or-later
#include <QCoreApplication>
#include "core/Document.h"

#include <algorithm>
#include <cmath>

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSaveFile>
#include <QUuid>

namespace netd {

Annotation makeAnnotation(const QString &kind)
{
    Annotation a;
    a.id = Document::newId();
    a.kind = kind;
    if (kind == "container") {
        a.rect = {0, 0, 320, 220};
        a.text = QStringLiteral("Container");
        a.style.fill = QStringLiteral("#eff6ff");
        a.style.line = QStringLiteral("#3b82f6");
        a.style.lineWidth = 1.5;
        a.style.dash = QStringLiteral("dash");
        a.style.textColor = QStringLiteral("#1e3a8a");
        a.style.bold = true;
    } else if (kind == "pageref") {
        a.rect = {0, 0, 150, 34};
        a.style.fill = QStringLiteral("#ecfdf5");
        a.style.line = QStringLiteral("#059669");
        a.style.lineWidth = 1.5;
        a.style.textColor = QStringLiteral("#065f46");
        a.style.bold = true;
        a.style.align = QStringLiteral("center");
    } else if (kind == "callout") {
        a.rect = {0, 0, 220, 120};
        a.style.fill = QStringLiteral("#fffbeb");
        a.style.line = QStringLiteral("#d97706");
        a.style.fontSize = 8.5;
    } else if (kind == "shape") {
        a.shape = QStringLiteral("rect");
        a.rect = {0, 0, 120, 80};
        a.style.fill = QStringLiteral("#bfdbfe");
        a.style.line = QStringLiteral("#1d4ed8");
        a.style.lineWidth = 2;
        a.style.align = QStringLiteral("center");
        a.style.fontSize = 11;
    } else if (kind == "path") {
        a.rect = {0, 0, 120, 0};
        a.points = {{0, 0}, {120, 0}};
        a.style.line = QStringLiteral("#1f2937");
        a.style.lineWidth = 2;
    } else {
        a.rect = {0, 0, 160, 40};
        a.style.line.clear();
        a.style.fontSize = 11;
    }
    return a;
}

QString Document::newId()
{
    return QUuid::createUuid().toString(QUuid::Id128).left(12);
}

static QJsonArray notesToJson(const QList<Note> &notes)
{
    QJsonArray a;
    for (const Note &n : notes)
        a.append(QJsonObject{{"title", n.title}, {"body", n.body}});
    return a;
}

static QList<Note> notesFromJson(const QJsonValue &v, QVariantMap &props)
{
    QList<Note> notes;
    for (const QJsonValue &e : v.toArray()) {
        const QJsonObject o = e.toObject();
        notes.append({o.value("title").toString(), o.value("body").toString()});
    }
    // Format 1 kept a one-line "notes" property: turn it into a real note.
    const QString legacy = props.take("notes").toString();
    if (!legacy.isEmpty())
        notes.prepend({QStringLiteral("Notes"), legacy});
    return notes;
}

static QJsonObject styleToJson(const ShapeStyle &s)
{
    QJsonObject o{{"fill", s.fill}, {"line", s.line}, {"lineWidth", s.lineWidth}, {"dash", s.dash},
                       {"textColor", s.textColor}, {"fontSize", s.fontSize}, {"bold", s.bold},
                       {"italic", s.italic}, {"align", s.align}};
    if (s.fillOpacity != 1) o.insert("fillOpacity", s.fillOpacity);
    if (s.lineOpacity != 1) o.insert("lineOpacity", s.lineOpacity);
    if (s.arrowStart != "none") o.insert("arrowStart", s.arrowStart);
    if (s.arrowEnd != "none") o.insert("arrowEnd", s.arrowEnd);
    return o;
}

static ShapeStyle styleFromJson(const QJsonValue &v, ShapeStyle s)
{
    const QJsonObject o = v.toObject();
    s.fill = o.value("fill").toString(s.fill);
    s.line = o.value("line").toString(s.line);
    s.lineWidth = o.value("lineWidth").toDouble(s.lineWidth);
    s.dash = o.value("dash").toString(s.dash);
    s.textColor = o.value("textColor").toString(s.textColor);
    s.fontSize = o.value("fontSize").toDouble(s.fontSize);
    s.bold = o.value("bold").toBool(s.bold);
    s.italic = o.value("italic").toBool(s.italic);
    s.align = o.value("align").toString(s.align);
    s.fillOpacity = std::clamp(o.value("fillOpacity").toDouble(s.fillOpacity), 0.0, 1.0);
    s.lineOpacity = std::clamp(o.value("lineOpacity").toDouble(s.lineOpacity), 0.0, 1.0);
    s.arrowStart = o.value("arrowStart").toString(s.arrowStart);
    s.arrowEnd = o.value("arrowEnd").toString(s.arrowEnd);
    return s;
}

QSizeF PageSetup::size() const
{
    static const QHash<QString, QSizeF> portrait{
        {"A4", {794, 1123}}, {"A3", {1123, 1587}}, {"Letter", {816, 1056}}, {"Tabloid", {1056, 1632}}};
    if (!portrait.contains(paper))
        return {};
    const QSizeF s = portrait.value(paper);
    return landscape ? s.transposed() : s;
}

QJsonObject Document::toJson() const
{
    QJsonObject o = pageToJson();
    o.insert("format", "netdraft");
    o.insert("version", kFormatVersion);
    o.insert("title", title);
    return o;
}

QJsonObject Document::pageToJson() const
{
    QJsonArray jnodes;
    for (const Node &n : nodes) {
        QJsonObject o{
            {"id", n.id},
            {"stencil", n.stencilId},
            {"label", n.label},
            {"x", n.pos.x()}, {"y", n.pos.y()},
            {"w", n.size.width()}, {"h", n.size.height()},
            {"properties", QJsonObject::fromVariantMap(n.properties)},
        };
        if (n.z != 0) o.insert("z", n.z);
        if (!n.group.isEmpty()) o.insert("group", n.group);
        if (!n.notes.isEmpty()) o.insert("notes", notesToJson(n.notes));
        if (n.rotation != 0) o.insert("rotation", n.rotation);
        if (n.flipH) o.insert("flipH", true);
        if (n.flipV) o.insert("flipV", true);
        if (n.locked) o.insert("locked", true);
        if (!(n.labelStyle == Node().labelStyle)) o.insert("labelStyle", styleToJson(n.labelStyle));
        if (!n.layer.isEmpty()) o.insert("layer", n.layer);
        jnodes.append(o);
    }
    QJsonArray jlinks;
    for (const Link &l : links) {
        QJsonObject o{
            {"id", l.id},
            {"from", l.fromNode}, {"fromPort", l.fromPort},
            {"to", l.toNode}, {"toPort", l.toPort},
            {"label", l.label},
            {"properties", QJsonObject::fromVariantMap(l.properties)},
        };
        if (!l.notes.isEmpty()) o.insert("notes", notesToJson(l.notes));
        if (l.route != "orthogonal") o.insert("route", l.route);
        if (!l.waypoints.isEmpty()) {
            QJsonArray w;
            for (const QPointF &p : l.waypoints)
                w.append(QJsonArray{p.x(), p.y()});
            o.insert("waypoints", w);
        }
        if (!(l.style == LineStyle())) {
            o.insert("style", QJsonObject{{"color", l.style.color}, {"width", l.style.width},
                                          {"dash", l.style.dash}, {"arrowStart", l.style.arrowStart},
                                          {"arrowEnd", l.style.arrowEnd}});
        }
        if (l.labelT != 0.5) o.insert("labelT", l.labelT);
        if (l.labelSide != 0) o.insert("labelSide", l.labelSide);
        const Link defLink;
        if (l.fromIfAt != defLink.fromIfAt) o.insert("fromIfAt", QJsonArray{l.fromIfAt.x(), l.fromIfAt.y()});
        if (l.toIfAt != defLink.toIfAt) o.insert("toIfAt", QJsonArray{l.toIfAt.x(), l.toIfAt.y()});
        if (!l.layer.isEmpty()) o.insert("layer", l.layer);
        jlinks.append(o);
    }
    QJsonArray jgroups;
    for (const Group &g : groups) {
        QJsonObject o{{"id", g.id}};
        if (!g.parent.isEmpty()) o.insert("parent", g.parent);
        if (!g.name.isEmpty()) o.insert("name", g.name);
        jgroups.append(o);
    }
    QJsonObject root{
        {"settings", QJsonObject{{"lineJumps", settings.lineJumps}, {"interfaceLabels", settings.interfaceLabels},
                                   {"relations", settings.relations}}},
        {"nodes", jnodes},
        {"links", jlinks},
        {"setup", QJsonObject{{"paper", setup.paper}, {"landscape", setup.landscape}}},
    };
    if (!pageId.isEmpty()) root.insert("id", pageId);
    if (!pageName.isEmpty()) root.insert("name", pageName);
    if (isBackground) root.insert("background", true);
    if (!backgroundPage.isEmpty()) root.insert("backgroundPage", backgroundPage);
    if (map.isSet()) {
        QJsonObject m{{"enabled", map.enabled}, {"lat", map.lat}, {"lon", map.lon}, {"zoom", map.zoom},
                      {"x", map.anchor.x()}, {"y", map.anchor.y()}, {"opacity", map.opacity}};
        if (!map.place.isEmpty()) m.insert("place", map.place);
        root.insert("map", m);
    }
    QJsonArray jlayers;
    for (const Layer &l : layers)
        jlayers.append(QJsonObject{{"id", l.id}, {"name", l.name}, {"visible", l.visible},
                                   {"locked", l.locked}, {"printable", l.printable}});
    if (!jlayers.isEmpty()) root.insert("layers", jlayers);
    if (!jgroups.isEmpty()) root.insert("groups", jgroups);
    QJsonArray jguides;
    for (const Guide &g : guides)
        jguides.append(QJsonObject{{"id", g.id},
                                   {"axis", g.orientation == Qt::Vertical ? "x" : "y"},
                                   {"pos", g.pos}});
    if (!jguides.isEmpty()) root.insert("guides", jguides);
    QJsonArray janns;
    for (const Annotation &a : annotations) {
        QJsonObject o{{"id", a.id}, {"kind", a.kind},
                      {"x", a.rect.x()}, {"y", a.rect.y()}, {"w", a.rect.width()}, {"h", a.rect.height()},
                      {"text", a.text}, {"style", styleToJson(a.style)}, {"z", a.z}};
        if (!a.target.isEmpty()) o.insert("target", a.target);
        if (a.noteIndex >= 0) o.insert("noteIndex", a.noteIndex);
        if (a.locked) o.insert("locked", true);
        if (!a.layer.isEmpty()) o.insert("layer", a.layer);
        if (!a.shape.isEmpty()) o.insert("shape", a.shape);
        if (a.rotation != 0) o.insert("rotation", a.rotation);
        if (a.flipH) o.insert("flipH", true);
        if (a.flipV) o.insert("flipV", true);
        if (!a.points.isEmpty()) {
            QJsonArray pts;
            for (const QPointF &p : a.points)
                pts.append(QJsonArray{p.x(), p.y()});
            o.insert("points", pts);
        }
        if (a.closed) o.insert("closed", true);
        if (a.smooth) o.insert("smooth", true);
        janns.append(o);
    }
    if (!janns.isEmpty()) root.insert("annotations", janns);
    return root;
}

Document Document::fromJson(const QJsonObject &obj, QString *error)
{
    Document doc;
    if (obj.value("format").toString() != "netdraft") {
        if (error) *error = QCoreApplication::translate("Document", "Not a NetDraft document");
        return doc;
    }
    if (obj.value("version").toDouble() > kFormatVersion) {   // toInt() reads 2.5 as 0
        if (error) *error = QCoreApplication::translate("Document", "Document was saved by a newer version");
        return doc;
    }
    doc = pageFromJson(obj);
    doc.title = obj.value("title").toString();
    if (error) error->clear();
    return doc;
}

Document Document::pageFromJson(const QJsonObject &obj)
{
    Document doc;
    doc.pageId = obj.value("id").toString();
    doc.pageName = obj.value("name").toString();
    doc.isBackground = obj.value("background").toBool();
    doc.backgroundPage = obj.value("backgroundPage").toString();
    const QJsonObject su = obj.value("setup").toObject();
    doc.setup.paper = su.value("paper").toString(QStringLiteral("fit"));
    doc.setup.landscape = su.value("landscape").toBool(true);
    if (obj.contains("map")) {
        const QJsonObject m = obj.value("map").toObject();
        doc.map.enabled = m.value("enabled").toBool();
        doc.map.lat = std::clamp(m.value("lat").toDouble(), -85.0511287798, 85.0511287798);
        doc.map.lon = std::clamp(m.value("lon").toDouble(), -180.0, 180.0);
        doc.map.zoom = std::clamp(m.value("zoom").toInt(12), 1, 19);
        doc.map.anchor = QPointF(m.value("x").toDouble(), m.value("y").toDouble());
        doc.map.opacity = std::clamp(m.value("opacity").toDouble(0.8), 0.05, 1.0);
        doc.map.place = m.value("place").toString().left(500);
    }
    for (const QJsonValue &v : obj.value("layers").toArray()) {
        const QJsonObject o = v.toObject();
        doc.layers.append({o.value("id").toString(), o.value("name").toString(), o.value("visible").toBool(true),
                           o.value("locked").toBool(), o.value("printable").toBool(true)});
    }
    const QJsonObject set = obj.value("settings").toObject();
    doc.settings.lineJumps = set.value("lineJumps").toBool(true);
    doc.settings.interfaceLabels = set.value("interfaceLabels").toBool(true);
    doc.settings.relations = set.value("relations").toBool(true);
    for (const QJsonValue &v : obj.value("nodes").toArray()) {
        const QJsonObject o = v.toObject();
        Node n;
        n.id = o.value("id").toString();
        n.stencilId = o.value("stencil").toString();
        n.label = o.value("label").toString();
        n.pos = {o.value("x").toDouble(), o.value("y").toDouble()};
        n.size = {o.value("w").toDouble(64), o.value("h").toDouble(64)};
        n.properties = o.value("properties").toObject().toVariantMap();
        n.notes = notesFromJson(o.value("notes"), n.properties);
        n.z = o.value("z").toDouble(0);
        n.group = o.value("group").toString();
        n.rotation = o.value("rotation").toDouble(0);
        n.flipH = o.value("flipH").toBool();
        n.flipV = o.value("flipV").toBool();
        n.locked = o.value("locked").toBool();
        n.labelStyle = styleFromJson(o.value("labelStyle"), n.labelStyle);
        n.layer = o.value("layer").toString();
        doc.nodes.append(n);
    }
    for (const QJsonValue &v : obj.value("links").toArray()) {
        const QJsonObject o = v.toObject();
        Link l;
        l.id = o.value("id").toString();
        l.fromNode = o.value("from").toString();
        l.fromPort = o.value("fromPort").toInt(-1);
        l.toNode = o.value("to").toString();
        l.toPort = o.value("toPort").toInt(-1);
        l.label = o.value("label").toString();
        l.properties = o.value("properties").toObject().toVariantMap();
        l.notes = notesFromJson(o.value("notes"), l.properties);
        l.route = o.value("route").toString(QStringLiteral("orthogonal"));
        if (l.route != QLatin1String("orthogonal") && l.route != QLatin1String("straight")
            && l.route != QLatin1String("curved"))
            l.route = QStringLiteral("orthogonal");
        for (const QJsonValue &w : o.value("waypoints").toArray())
            l.waypoints.append({w.toArray().at(0).toDouble(), w.toArray().at(1).toDouble()});
        const QJsonObject st = o.value("style").toObject();
        const LineStyle def;
        l.style.color = st.value("color").toString(def.color);
        l.style.width = st.value("width").toDouble(def.width);
        l.style.dash = st.value("dash").toString(def.dash);
        l.style.arrowStart = st.value("arrowStart").toString(def.arrowStart);
        l.style.arrowEnd = st.value("arrowEnd").toString(def.arrowEnd);
        l.labelT = o.value("labelT").toDouble(0.5);
        l.labelSide = o.value("labelSide").toInt(0);
        auto ifAt = [&o](const char *key, QPointF *out) {
            const QJsonArray a = o.value(QLatin1String(key)).toArray();
            if (a.size() == 2)
                *out = QPointF(a.at(0).toDouble(out->x()), a.at(1).toDouble(out->y()));
        };
        ifAt("fromIfAt", &l.fromIfAt);
        ifAt("toIfAt", &l.toIfAt);
        l.layer = o.value("layer").toString();
        doc.links.append(l);
    }
    for (const QJsonValue &v : obj.value("groups").toArray()) {
        const QJsonObject o = v.toObject();
        doc.groups.append({o.value("id").toString(), o.value("parent").toString(),
                           o.value("name").toString()});
    }
    for (const QJsonValue &v : obj.value("annotations").toArray()) {
        const QJsonObject o = v.toObject();
        Annotation a;
        a.id = o.value("id").toString();
        a.kind = o.value("kind").toString(a.kind);
        a.rect = {o.value("x").toDouble(), o.value("y").toDouble(), o.value("w").toDouble(160), o.value("h").toDouble(60)};
        a.text = o.value("text").toString();
        a.target = o.value("target").toString();
        a.noteIndex = o.value("noteIndex").toInt(-1);
        a.style = styleFromJson(o.value("style"), a.style);
        a.z = o.value("z").toDouble();
        a.locked = o.value("locked").toBool();
        a.layer = o.value("layer").toString();
        a.shape = o.value("shape").toString().left(40);
        a.rotation = ((o.value("rotation").toInt() / 90) % 4 + 4) % 4 * 90;
        a.flipH = o.value("flipH").toBool();
        a.flipV = o.value("flipV").toBool();
        const QJsonArray pts = o.value("points").toArray();
        for (qsizetype i = 0; i < pts.size() && i < 20000; ++i) {
            const QJsonArray pt = pts.at(i).toArray();
            const double px = pt.at(0).toDouble(), py = pt.at(1).toDouble();
            if (std::isfinite(px) && std::isfinite(py))
                a.points.append({px, py});
        }
        a.closed = o.value("closed").toBool();
        a.smooth = o.value("smooth").toBool();
        if (a.kind == QLatin1String("path") && a.points.size() < 2)
            continue;   // nothing to draw
        doc.annotations.append(a);
    }
    for (const QJsonValue &v : obj.value("guides").toArray()) {
        const QJsonObject o = v.toObject();
        doc.guides.append({o.value("id").toString(),
                           o.value("axis").toString() == "y" ? Qt::Horizontal : Qt::Vertical,
                           o.value("pos").toDouble()});
    }
    boundGeometry(doc);
    return doc;
}

void boundGeometry(Document &doc)
{
    constexpr double kMax = 1e6;
    auto within = [](double v, double lo, double hi, double def) { return std::isfinite(v) ? std::clamp(v, lo, hi) : def; };
    auto point = [&](const QPointF &p) { return QPointF(within(p.x(), -kMax, kMax, 0), within(p.y(), -kMax, kMax, 0)); };
    auto style = [&](ShapeStyle &s) {
        s.lineWidth = within(s.lineWidth, 0, 1000, 1);
        s.fontSize = within(s.fontSize, 1, 1000, 10);
        s.fillOpacity = within(s.fillOpacity, 0, 1, 1);
        s.lineOpacity = within(s.lineOpacity, 0, 1, 1);
    };
    doc.map.anchor = point(doc.map.anchor);
    for (Node &n : doc.nodes) {
        n.pos = point(n.pos);
        n.size = QSizeF(within(n.size.width(), 0.01, kMax, 64), within(n.size.height(), 0.01, kMax, 64));
        n.z = within(n.z, -1e9, 1e9, 0);
        n.rotation = std::isfinite(n.rotation) ? std::fmod(n.rotation, 360.0) : 0;
        if (n.rotation < 0)
            n.rotation += 360;
        style(n.labelStyle);
    }
    for (Link &l : doc.links) {
        if (l.waypoints.size() > 2000)
            l.waypoints.resize(2000);
        for (QPointF &w : l.waypoints)
            w = point(w);
        l.style.width = within(l.style.width, 0, 1000, 2);
        l.labelT = within(l.labelT, 0, 1, 0.5);
        l.labelSide = qBound(-1000, l.labelSide, 1000);
        for (QPointF *at : {&l.fromIfAt, &l.toIfAt})
            *at = QPointF(within(at->x(), -1000, 1000, 4),
                          at->y() < 0 ? within(at->y(), -1000, -1, -1) : within(at->y(), 1, 1000, 1));
    }
    for (Annotation &a : doc.annotations) {
        a.rect = QRectF(point(a.rect.topLeft()), QSizeF(within(a.rect.width(), 0, kMax, 160), within(a.rect.height(), 0, kMax, 60)));
        a.z = within(a.z, -1e9, 1e9, 0);
        for (QPointF &p : a.points)
            p = point(p);
        style(a.style);
    }
    for (Guide &g : doc.guides)
        g.pos = within(g.pos, -kMax, kMax, 0);
}

// MVP: plain JSON. Planned: zip container with document.json + embedded stencils.
bool Document::save(const QString &path, QString *error) const
{
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) {
        if (error) *error = f.errorString();
        return false;
    }
    f.write(QJsonDocument(toJson()).toJson(QJsonDocument::Indented));
    if (!f.commit()) {
        if (error) *error = f.errorString();
        return false;
    }
    return true;
}

Document Document::load(const QString &path, QString *error)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        if (error) *error = f.errorString();
        return {};
    }
    QJsonParseError pe;
    const QJsonDocument jd = QJsonDocument::fromJson(f.readAll(), &pe);
    if (pe.error != QJsonParseError::NoError) {
        if (error) *error = pe.errorString();
        return {};
    }
    return fromJson(jd.object(), error);
}

QJsonObject Drawing::toJson() const
{
    QJsonArray jpages;
    for (const Document &p : pages)
        jpages.append(p.pageToJson());
    QJsonObject root{{"format", "netdraft"}, {"version", Document::kFormatVersion},
                     {"title", title}, {"pages", jpages}};
    if (!stencils.isEmpty()) {
        QJsonArray js;
        for (const QJsonObject &s : stencils)
            js.append(s);
        root.insert("stencils", js);
    }
    return root;
}

Drawing Drawing::fromJson(const QJsonObject &obj, QString *error)
{
    Drawing d;
    if (obj.value("format").toString() != "netdraft") {
        if (error) *error = QCoreApplication::translate("Document", "Not a NetDraft document");
        return d;
    }
    if (obj.value("version").toDouble() > Document::kFormatVersion) {
        if (error) *error = QCoreApplication::translate("Document", "Document was saved by a newer version");
        return d;
    }
    d.title = obj.value("title").toString();
    for (const QJsonValue &v : obj.value("stencils").toArray())
        d.stencils.append(v.toObject());
    if (obj.contains("pages")) {
        for (const QJsonValue &v : obj.value("pages").toArray())
            d.pages.append(Document::pageFromJson(v.toObject()));
    } else {
        d.pages.append(Document::pageFromJson(obj));   // single-page file
    }
    // Every page needs an id and a name.
    int n = 0;
    for (Document &p : d.pages) {
        ++n;
        if (p.pageId.isEmpty()) p.pageId = Document::newId();
        if (p.pageName.isEmpty()) p.pageName = QStringLiteral("Page %1").arg(n);
    }
    if (error) error->clear();
    return d;
}

bool Drawing::save(const QString &path, QString *error) const
{
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) {
        if (error) *error = f.errorString();
        return false;
    }
    f.write(QJsonDocument(toJson()).toJson(QJsonDocument::Indented));
    if (!f.commit()) {
        if (error) *error = f.errorString();
        return false;
    }
    return true;
}

Drawing Drawing::load(const QString &path, QString *error)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        if (error) *error = f.errorString();
        return {};
    }
    QJsonParseError pe;
    const QJsonDocument jd = QJsonDocument::fromJson(f.readAll(), &pe);
    if (pe.error != QJsonParseError::NoError) {
        if (error) *error = pe.errorString();
        return {};
    }
    return fromJson(jd.object(), error);
}

bool copyFileOver(const QString &from, const QString &to, QString *error)
{
    QFile in(from);
    if (!in.exists())
        return true;
    QSaveFile out(to);
    auto fail = [error](const QString &e) {
        if (error) *error = e;
        return false;
    };
    if (!in.open(QIODevice::ReadOnly))
        return fail(in.errorString());
    if (!out.open(QIODevice::WriteOnly))
        return fail(out.errorString());
    const QByteArray data = in.readAll();
    if (in.error() != QFileDevice::NoError)
        return fail(in.errorString());
    if (out.write(data) != data.size() || !out.commit())
        return fail(out.errorString());
    return true;
}

QString oneLine(const QString &label)
{
    if (!label.contains('\n') && !label.contains('\r'))
        return label;
    static const QRegularExpression breaks(QStringLiteral("\\s*[\r\n]\\s*"));
    return QString(label).replace(breaks, QStringLiteral(" ")).trimmed();
}

} // namespace netd
