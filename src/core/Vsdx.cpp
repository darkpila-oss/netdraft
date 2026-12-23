// SPDX-License-Identifier: GPL-3.0-or-later
// Writes a Visio .vsdx package (Open Packaging Conventions, Visio 2013+ XML).
#include <QCoreApplication>
#include "core/Exchange.h"
#include "core/NetworkData.h"
#include "core/DrawShapes.h"

#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QXmlStreamWriter>
#include <QtMath>

#include "miniz.h"

namespace netd {

namespace {

constexpr qreal kPx = 96.0;   // scene units per inch
const char *kNs = "http://schemas.microsoft.com/office/visio/2012/main";
const char *kRelNs = "http://schemas.openxmlformats.org/officeDocument/2006/relationships";

QString num(qreal v)
{
    return QString::number(v, 'g', 10);
}

// Shape Data row names: letters, digits and underscores.
QString rowName(const QString &key, int i)
{
    QString s;
    for (const QChar c : key)
        s += (c.isLetterOrNumber() && c.unicode() < 128) ? c : QChar('_');
    if (s.isEmpty() || s[0].isDigit())
        s = QStringLiteral("Row_%1").arg(i);
    return s;
}

class Writer {
public:
    explicit Writer(QByteArray *out) : w(out) {}
    void cell(const char *n, const QString &v, const char *u = nullptr, const QString &f = {})
    {
        w.writeEmptyElement("Cell");
        w.writeAttribute("N", n);
        w.writeAttribute("V", v);
        if (u) w.writeAttribute("U", u);
        if (!f.isEmpty()) w.writeAttribute("F", f);
    }
    void cell(const char *n, qreal v, const char *u = nullptr, const QString &f = {}) { cell(n, num(v), u, f); }
    QXmlStreamWriter w;
};

struct Part {
    QString name;
    QByteArray data;
};

QByteArray contentTypes(int pages, bool png)
{
    QByteArray b;
    QXmlStreamWriter w(&b);
    w.writeStartDocument();
    w.writeStartElement("Types");
    w.writeDefaultNamespace("http://schemas.openxmlformats.org/package/2006/content-types");
    auto def = [&](const char *ext, const char *type) {
        w.writeEmptyElement("Default");
        w.writeAttribute("Extension", ext);
        w.writeAttribute("ContentType", type);
    };
    auto over = [&](const QString &part, const char *type) {
        w.writeEmptyElement("Override");
        w.writeAttribute("PartName", part);
        w.writeAttribute("ContentType", type);
    };
    def("rels", "application/vnd.openxmlformats-package.relationships+xml");
    def("xml", "application/xml");
    if (png) def("png", "image/png");
    over("/visio/document.xml", "application/vnd.ms-visio.drawing.main+xml");
    over("/visio/pages/pages.xml", "application/vnd.ms-visio.pages+xml");
    for (int i = 1; i <= pages; ++i)
        over(QStringLiteral("/visio/pages/page%1.xml").arg(i), "application/vnd.ms-visio.page+xml");
    over("/visio/windows.xml", "application/vnd.ms-visio.windows+xml");
    over("/docProps/core.xml", "application/vnd.openxmlformats-package.core-properties+xml");
    over("/docProps/app.xml", "application/vnd.openxmlformats-officedocument.extended-properties+xml");
    w.writeEndElement();
    w.writeEndDocument();
    return b;
}

QByteArray rels(const QList<std::tuple<QString, QString, QString>> &list)   // id, type, target
{
    QByteArray b;
    QXmlStreamWriter w(&b);
    w.writeStartDocument();
    w.writeStartElement("Relationships");
    w.writeDefaultNamespace("http://schemas.openxmlformats.org/package/2006/relationships");
    for (const auto &[id, type, target] : list) {
        w.writeEmptyElement("Relationship");
        w.writeAttribute("Id", id);
        w.writeAttribute("Type", type);
        w.writeAttribute("Target", target);
    }
    w.writeEndElement();
    w.writeEndDocument();
    return b;
}

QByteArray documentXml()
{
    QByteArray b;
    Writer x(&b);
    QXmlStreamWriter &w = x.w;
    w.writeStartDocument();
    w.writeStartElement("VisioDocument");
    w.writeDefaultNamespace(kNs);
    w.writeNamespace(kRelNs, "r");
    w.writeAttribute("xml:space", "preserve");
    w.writeStartElement("DocumentSettings");
    w.writeAttribute("TopPage", "0");
    w.writeAttribute("DefaultTextStyle", "0");
    w.writeAttribute("DefaultLineStyle", "0");
    w.writeAttribute("DefaultFillStyle", "0");
    w.writeAttribute("DefaultGuideStyle", "0");
    w.writeTextElement("GlueSettings", "9");
    w.writeTextElement("SnapSettings", "295");
    w.writeTextElement("SnapExtensions", "34");
    w.writeTextElement("DynamicGridEnabled", "0");
    w.writeTextElement("ProtectStyles", "0");
    w.writeTextElement("ProtectShapes", "0");
    w.writeTextElement("ProtectMasters", "0");
    w.writeTextElement("ProtectBkgnds", "0");
    w.writeEndElement();
    w.writeStartElement("Colors");
    w.writeEmptyElement("ColorEntry");
    w.writeAttribute("IX", "0");
    w.writeAttribute("RGB", "#000000");
    w.writeEmptyElement("ColorEntry");
    w.writeAttribute("IX", "1");
    w.writeAttribute("RGB", "#FFFFFF");
    w.writeEndElement();
    w.writeStartElement("FaceNames");
    w.writeEmptyElement("FaceName");
    w.writeAttribute("NameU", "Calibri");
    w.writeAttribute("UnicodeRanges", "-536859905 -1073732485 9 0");
    w.writeAttribute("CharSets", "536871423 0");
    w.writeAttribute("Panos", "2 15 5 2 2 2 4 3 2 4");
    w.writeAttribute("Flags", "325");
    w.writeEndElement();
    w.writeStartElement("StyleSheets");
    w.writeStartElement("StyleSheet");
    w.writeAttribute("ID", "0");
    w.writeAttribute("NameU", "No Style");
    w.writeAttribute("IsCustomNameU", "1");
    w.writeAttribute("Name", "No Style");
    w.writeAttribute("IsCustomName", "1");
    for (auto [n, v] : std::initializer_list<std::pair<const char *, const char *>>{
             {"EnableLineProps", "1"}, {"EnableFillProps", "1"}, {"EnableTextProps", "1"}, {"HideForApply", "0"},
             {"LineWeight", "0.01041666666666667"}, {"LineColor", "0"}, {"LinePattern", "1"}, {"Rounding", "0"},
             {"EndArrowSize", "2"}, {"BeginArrow", "0"}, {"EndArrow", "0"}, {"LineCap", "0"}, {"BeginArrowSize", "2"},
             {"LineColorTrans", "0"}, {"FillForegnd", "1"}, {"FillBkgnd", "0"}, {"FillPattern", "1"},
             {"ShdwForegnd", "0"}, {"ShdwPattern", "0"}, {"FillForegndTrans", "0"}, {"FillBkgndTrans", "0"},
             {"LeftMargin", "0.05555555555555555"}, {"RightMargin", "0.05555555555555555"},
             {"TopMargin", "0.05555555555555555"}, {"BottomMargin", "0.05555555555555555"}, {"VerticalAlign", "1"},
             {"TextBkgnd", "0"}, {"TextDirection", "0"}, {"TextBkgndTrans", "0"}, {"NoObjHandles", "0"},
             {"NonPrinting", "0"}, {"NoCtlHandles", "0"}, {"NoAlignBox", "0"}, {"UpdateAlignBox", "0"},
             {"HideText", "0"}, {"ObjType", "0"}, {"QuickStyleLineColor", "100"}})
        x.cell(n, QString::fromLatin1(v));
    w.writeStartElement("Section");
    w.writeAttribute("N", "Character");
    w.writeStartElement("Row");
    w.writeAttribute("IX", "0");
    x.cell("Font", "Calibri");
    x.cell("Color", "0");
    x.cell("Style", "0");
    x.cell("Size", 0.1666666666666667);
    w.writeEndElement();
    w.writeEndElement();
    w.writeStartElement("Section");
    w.writeAttribute("N", "Paragraph");
    w.writeStartElement("Row");
    w.writeAttribute("IX", "0");
    x.cell("HorzAlign", "1");
    w.writeEndElement();
    w.writeEndElement();
    w.writeEndElement();  // StyleSheet
    w.writeEndElement();  // StyleSheets
    w.writeEndElement();
    w.writeEndDocument();
    return b;
}

QString arrow(const QString &a)
{
    if (a == QLatin1String("arrow")) return QStringLiteral("4");
    if (a == QLatin1String("open")) return QStringLiteral("1");
    if (a == QLatin1String("dot")) return QStringLiteral("10");
    return QStringLiteral("0");
}

QString pattern(const QString &dash)
{
    if (dash == QLatin1String("dash")) return QStringLiteral("2");
    if (dash == QLatin1String("dot")) return QStringLiteral("3");
    if (dash == QLatin1String("dashdot")) return QStringLiteral("4");
    return QStringLiteral("1");
}

} // namespace

QByteArray exportVsdx(const Drawing &d, const ShapeLookup &shapes, QString *error)
{
    QList<Part> parts;
    QHash<QString, ShapeInfo> cache;
    auto shape = [&](const QString &id) -> const ShapeInfo & {
        auto it = cache.find(id);
        if (it == cache.end())
            it = cache.insert(id, shapes ? shapes(id) : ShapeInfo{});
        return *it;
    };
    QHash<QString, QString> mediaOf;   // stencil id → media file name
    QByteArray pagesXml;
    QList<std::tuple<QString, QString, QString>> pagesRels;
    {
        QXmlStreamWriter pw(&pagesXml);
        pw.writeStartDocument();
        pw.writeStartElement("Pages");
        pw.writeDefaultNamespace(kNs);
        pw.writeNamespace(kRelNs, "r");
        pw.writeAttribute("xml:space", "preserve");

        int pageNo = 0;
        for (const Document &doc : d.pages) {
            ++pageNo;
            // Page frame around the content.
            QRectF content;
            for (const Node &n : doc.nodes) content |= QRectF(n.pos, n.size).adjusted(0, 0, 0, 24);
            for (const Annotation &a : doc.annotations) content |= a.rect;
            for (const Link &l : doc.links)
                for (const QPointF &p : l.waypoints) content |= QRectF(p, QSizeF(1, 1));
            if (content.isNull()) content = QRectF(0, 0, 1056, 816);
            const QRectF frame = content.adjusted(-48, -48, 48, 48);
            const qreal pageW = frame.width() / kPx, pageH = frame.height() / kPx;
            auto X = [&](qreal x) { return (x - frame.left()) / kPx; };
            auto Y = [&](qreal y) { return pageH - (y - frame.top()) / kPx; };

            pw.writeStartElement("Page");
            pw.writeAttribute("ID", QString::number(pageNo - 1));
            const QString name = doc.pageName.isEmpty() ? QStringLiteral("Page-%1").arg(pageNo) : doc.pageName;
            pw.writeAttribute("NameU", name);
            pw.writeAttribute("Name", name);
            if (doc.isBackground) pw.writeAttribute("Background", "1");
            for (int b = 0; b < d.pages.size(); ++b)
                if (!doc.backgroundPage.isEmpty() && d.pages[b].pageId == doc.backgroundPage) {
                    pw.writeAttribute("BackPage", QString::number(b));
                    break;
                }
            pw.writeStartElement("PageSheet");
            for (auto [n, v] : std::initializer_list<std::pair<const char *, QString>>{
                     {"PageWidth", num(pageW)}, {"PageHeight", num(pageH)}, {"ShdwOffsetX", "0.125"},
                     {"ShdwOffsetY", "-0.125"}, {"PageScale", "1"}, {"DrawingScale", "1"}, {"DrawingSizeType", "0"},
                     {"DrawingScaleType", "0"}, {"InhibitSnap", "0"}, {"UIVisibility", "0"}, {"ShdwType", "0"},
                     {"ShdwObliqueAngle", "0"}, {"ShdwScaleFactor", "1"}, {"DrawingResizeType", "1"},
                     {"PageShapeSplit", "1"}}) {
                pw.writeEmptyElement("Cell");
                pw.writeAttribute("N", n);
                pw.writeAttribute("V", v);
                if (QByteArray(n) == "PageWidth" || QByteArray(n) == "PageHeight" || QByteArray(n) == "PageScale"
                    || QByteArray(n) == "DrawingScale")
                    pw.writeAttribute("U", "IN");
            }
            pw.writeEndElement();  // PageSheet
            pw.writeEmptyElement("Rel");
            pw.writeAttribute(kRelNs, "id", QStringLiteral("rId%1").arg(pageNo));
            pw.writeEndElement();  // Page
            pagesRels << std::tuple{QStringLiteral("rId%1").arg(pageNo),
                                    QStringLiteral("http://schemas.microsoft.com/visio/2010/relationships/page"),
                                    QStringLiteral("page%1.xml").arg(pageNo)};

            // --- page contents ---
            QByteArray pageXml;
            Writer x(&pageXml);
            QXmlStreamWriter &w = x.w;
            QList<std::tuple<QString, QString, QString>> pageRels;
            QHash<QString, QString> relOfMedia;
            w.writeStartDocument();
            w.writeStartElement("PageContents");
            w.writeDefaultNamespace(kNs);
            w.writeNamespace(kRelNs, "r");
            w.writeAttribute("xml:space", "preserve");
            w.writeStartElement("Shapes");
            int nextId = 1;
            QHash<QString, int> shapeId;
            struct Glue { int from; const char *fromCell; int to; int toPart; QString toCell; };
            QList<Glue> glues;

            auto charSection = [&](const ShapeStyle &s) {
                w.writeStartElement("Section");
                w.writeAttribute("N", "Character");
                w.writeStartElement("Row");
                w.writeAttribute("IX", "0");
                x.cell("Color", s.textColor.isEmpty() ? QStringLiteral("#000000") : s.textColor);
                x.cell("Style", QString::number((s.bold ? 1 : 0) | (s.italic ? 2 : 0)));
                x.cell("Size", s.fontSize / 72.0, "PT");
                w.writeEndElement();
                w.writeEndElement();
                w.writeStartElement("Section");
                w.writeAttribute("N", "Paragraph");
                w.writeStartElement("Row");
                w.writeAttribute("IX", "0");
                x.cell("HorzAlign", s.align == QLatin1String("left") ? "0" : s.align == QLatin1String("right") ? "2" : "1");
                w.writeEndElement();
                w.writeEndElement();
            };
            auto rectGeometry = [&](const QSizeF &size, bool noFill, bool noLine) {
                const qreal wIn = size.width() / kPx, hIn = size.height() / kPx;
                w.writeStartElement("Section");
                w.writeAttribute("N", "Geometry");
                w.writeAttribute("IX", "0");
                x.cell("NoFill", noFill ? "1" : "0");
                x.cell("NoLine", noLine ? "1" : "0");
                const struct { const char *t; qreal x, y; const char *fx, *fy; } pts[] = {
                    {"MoveTo", 0, 0, nullptr, nullptr}, {"LineTo", wIn, 0, "Width*1", nullptr},
                    {"LineTo", wIn, hIn, "Width*1", "Height*1"}, {"LineTo", 0, hIn, nullptr, "Height*1"},
                    {"LineTo", 0, 0, nullptr, nullptr}};
                int ix = 1;
                for (const auto &p : pts) {
                    w.writeStartElement("Row");
                    w.writeAttribute("T", p.t);
                    w.writeAttribute("IX", QString::number(ix++));
                    x.cell("X", p.x, "IN", p.fx ? QString::fromLatin1(p.fx) : QString());
                    x.cell("Y", p.y, "IN", p.fy ? QString::fromLatin1(p.fy) : QString());
                    w.writeEndElement();
                }
                w.writeEndElement();
            };
            auto xform = [&](const QRectF &r, qreal rotation = 0) {
                x.cell("PinX", X(r.center().x()), "IN");
                x.cell("PinY", Y(r.center().y()), "IN");
                x.cell("Width", r.width() / kPx, "IN");
                x.cell("Height", r.height() / kPx, "IN");
                x.cell("LocPinX", r.width() / kPx / 2, "IN", "Width*0.5");
                x.cell("LocPinY", r.height() / kPx / 2, "IN", "Height*0.5");
                x.cell("Angle", -qDegreesToRadians(rotation), "DEG");
            };

            // Containers and text boxes behind… containers first.
            // NetDraft's own facts, so that importing the file again brings back the same objects.
            auto userSection = [&](const QList<std::pair<QString, QString>> &rows) {
                w.writeStartElement("Section");
                w.writeAttribute("N", "User");
                for (const auto &[name, value] : rows) {
                    w.writeStartElement("Row");
                    w.writeAttribute("N", name);
                    x.cell("Value", value, "STR");
                    w.writeEndElement();
                }
                w.writeEndElement();
            };
            auto writeAnnotation = [&](const Annotation &a) {
                if (a.kind == QLatin1String("pageref") && a.text.isEmpty()) return;
                const int id = nextId++;
                w.writeStartElement("Shape");
                w.writeAttribute("ID", QString::number(id));
                const bool drawing = a.kind == QLatin1String("shape") || a.kind == QLatin1String("path");
                w.writeAttribute("NameU", a.kind == QLatin1String("container") ? QStringLiteral("Container.%1").arg(id)
                                          : drawing                            ? QStringLiteral("Drawing.%1").arg(id)
                                                                               : QStringLiteral("Text.%1").arg(id));
                w.writeAttribute("Type", "Shape");
                w.writeAttribute("LineStyle", "0");
                w.writeAttribute("FillStyle", "0");
                w.writeAttribute("TextStyle", "0");
                // A straight line has no height (or width): Visio wants some.
                QRectF box = a.rect;
                if (box.width() < 0.5) box.adjust(-0.25, 0, 0.25, 0);
                if (box.height() < 0.5) box.adjust(0, -0.25, 0, 0.25);
                xform(box);
                const bool openPath = a.kind == QLatin1String("path") && !a.closed;
                const bool noFill = a.style.fill.isEmpty() || openPath, noLine = a.style.line.isEmpty();
                if (!noFill) x.cell("FillForegnd", a.style.fill);
                x.cell("FillPattern", noFill ? "0" : "1");
                if (!noLine) {
                    x.cell("LineColor", a.style.line);
                    x.cell("LineWeight", a.style.lineWidth / kPx, "PT");
                }
                x.cell("LinePattern", noLine ? "0" : pattern(a.style.dash));
                if (!noFill && a.style.fillOpacity < 1) x.cell("FillForegndTrans", 1 - a.style.fillOpacity);
                if (!noLine && a.style.lineOpacity < 1) x.cell("LineColorTrans", 1 - a.style.lineOpacity);
                if (openPath) {
                    x.cell("BeginArrow", arrow(a.style.arrowStart));
                    x.cell("EndArrow", arrow(a.style.arrowEnd));
                }
                x.cell("VerticalAlign", "0");
                charSection(a.style);
                if (!drawing) {
                    userSection({{QStringLiteral("netdraftKind"), a.kind}});
                    rectGeometry(a.rect.size(), noFill, noLine);
                } else {
                    // The whole drawing rides along, so NetDraft reads it back exactly.
                    Document one;
                    one.annotations << a;
                    const QJsonObject saved = one.pageToJson().value("annotations").toArray().first().toObject();
                    userSection({{QStringLiteral("netdraftKind"), a.kind},
                                 {QStringLiteral("netdraftDrawing"),
                                  // base64: Visio strips quotes from string cells
                                  QString::fromLatin1(QJsonDocument(saved).toJson(QJsonDocument::Compact).toBase64())}});
                    // Outline pieces, flattened, in the shape's own inches (y up).
                    const QPointF off = a.rect.topLeft() - box.topLeft();
                    int ix = 0;
                    for (const ShapeOutline &o : annotationOutline(a)) {
                        if (o.points.size() < 2) continue;
                        w.writeStartElement("Section");
                        w.writeAttribute("N", "Geometry");
                        w.writeAttribute("IX", QString::number(ix++));
                        x.cell("NoFill", noFill || !o.filled || !o.closed ? "1" : "0");
                        x.cell("NoLine", noLine ? "1" : "0");
                        QList<QPointF> pts = o.points;
                        if (o.closed) pts << pts.first();
                        int row = 1;
                        for (const QPointF &pt : pts) {
                            w.writeStartElement("Row");
                            w.writeAttribute("T", row == 1 ? "MoveTo" : "LineTo");
                            w.writeAttribute("IX", QString::number(row++));
                            x.cell("X", (pt.x() + off.x()) / kPx, "IN");
                            x.cell("Y", (box.height() - pt.y() - off.y()) / kPx, "IN");
                            w.writeEndElement();
                        }
                        w.writeEndElement();
                    }
                }
                w.writeTextElement("Text", a.text);
                w.writeEndElement();
            };
            auto behind = [](const Annotation &a) {
                return a.kind == QLatin1String("container")
                    || ((a.kind == QLatin1String("shape") || a.kind == QLatin1String("path")) && a.z < 0);
            };
            for (const Annotation &a : doc.annotations)
                if (behind(a)) writeAnnotation(a);

            for (const Node &n : doc.nodes) {
                const ShapeInfo &s = shape(n.stencilId);
                const int id = nextId++;
                shapeId.insert(n.id, id);
                const QRectF r(n.pos, n.size);
                QString media;
                if (!s.png.isEmpty()) {
                    media = mediaOf.value(n.stencilId);
                    if (media.isEmpty()) {
                        media = QStringLiteral("image%1.png").arg(mediaOf.size() + 1);
                        mediaOf.insert(n.stencilId, media);
                        parts << Part{QStringLiteral("visio/media/") + media, s.png};
                    }
                    if (!relOfMedia.contains(media)) {
                        const QString rid = QStringLiteral("rId%1").arg(relOfMedia.size() + 1);
                        relOfMedia.insert(media, rid);
                        pageRels << std::tuple{rid,
                                               QStringLiteral("http://schemas.openxmlformats.org/officeDocument/2006/relationships/image"),
                                               QStringLiteral("../media/") + media};
                    }
                }
                w.writeStartElement("Shape");
                w.writeAttribute("ID", QString::number(id));
                w.writeAttribute("NameU", (n.label.isEmpty() ? QStringLiteral("Device") : oneLine(n.label)) + QStringLiteral(".%1").arg(id));
                w.writeAttribute("Type", media.isEmpty() ? "Shape" : "Foreign");
                w.writeAttribute("LineStyle", "0");
                w.writeAttribute("FillStyle", "0");
                w.writeAttribute("TextStyle", "0");
                xform(r, n.rotation);
                if (n.flipH) x.cell("FlipX", "1");
                if (n.flipV) x.cell("FlipY", "1");
                if (!media.isEmpty()) {
                    x.cell("ImgOffsetX", 0, "IN");
                    x.cell("ImgOffsetY", 0, "IN");
                    x.cell("ImgWidth", r.width() / kPx, "IN", "Width*1");
                    x.cell("ImgHeight", r.height() / kPx, "IN", "Height*1");
                    x.cell("ClippingPath", "");
                    x.cell("FillPattern", "0");
                    x.cell("LineWeight", 0, "PT");
                } else {
                    x.cell("FillForegnd", "#E2E8F0");
                }
                x.cell("LinePattern", "0");
                // Label under the picture.
                x.cell("TxtPinX", r.width() / kPx / 2, "IN", "Width*0.5");
                x.cell("TxtPinY", -0.15, "IN");
                x.cell("TxtWidth", std::max(1.5, r.width() / kPx * 2), "IN");
                x.cell("TxtHeight", 0.3, "IN");
                x.cell("TxtLocPinX", std::max(1.5, r.width() / kPx * 2) / 2, "IN", "TxtWidth*0.5");
                x.cell("TxtLocPinY", 0.15, "IN", "TxtHeight*0.5");
                x.cell("TxtAngle", qDegreesToRadians(n.rotation), "DEG");
                charSection(n.labelStyle);
                // Connection points where NetDraft has them.
                if (!s.ports.isEmpty()) {
                    w.writeStartElement("Section");
                    w.writeAttribute("N", "Connection");
                    for (int i = 0; i < s.ports.size(); ++i) {
                        w.writeStartElement("Row");
                        w.writeAttribute("IX", QString::number(i));
                        x.cell("X", s.ports[i].x() * r.width() / kPx, "IN", QStringLiteral("Width*%1").arg(num(s.ports[i].x())));
                        x.cell("Y", (1 - s.ports[i].y()) * r.height() / kPx, "IN",
                               QStringLiteral("Height*%1").arg(num(1 - s.ports[i].y())));
                        x.cell("DirX", 0);
                        x.cell("DirY", 0);
                        x.cell("Type", "0");
                        w.writeEndElement();
                    }
                    w.writeEndElement();
                }
                // Fields, interfaces, relations and note titles as Shape Data.
                QList<std::pair<QString, QString>> data;
                for (auto it = n.properties.cbegin(); it != n.properties.cend(); ++it)
                    if (!isStructuredKey(it.key()) && !it.value().toString().isEmpty())
                        data << std::pair{it.key(), it.value().toString()};
                for (const Interface &i : interfacesOf(n.properties))
                    data << std::pair{QStringLiteral("Interface %1").arg(i.name),
                                      QStringList{i.ip, i.vlan.isEmpty() ? QString() : "VLAN " + i.vlan, i.description}.join(' ').simplified()};
                for (const Attachment &a : attachmentsOf(n.properties))
                    if (!a.isFile()) data << std::pair{QStringLiteral("Link %1").arg(a.name), a.url};
                for (const Note &note : n.notes)
                    data << std::pair{QStringLiteral("Note %1").arg(note.title), note.body.left(4000)};
                if (!data.isEmpty()) {
                    w.writeStartElement("Section");
                    w.writeAttribute("N", "Property");
                    QSet<QString> names;
                    for (int i = 0; i < data.size(); ++i) {
                        QString rn = rowName(data[i].first, i);
                        while (names.contains(rn)) rn += '_';
                        names.insert(rn);
                        w.writeStartElement("Row");
                        w.writeAttribute("N", rn);
                        x.cell("Label", data[i].first);
                        x.cell("Value", data[i].second, "STR");
                        x.cell("Type", "0");
                        w.writeEndElement();
                    }
                    w.writeEndElement();
                }
                userSection({{QStringLiteral("netdraftStencil"), n.stencilId}});
                // Pictures: an outline-free frame, or viewers draw a default box around them.
                rectGeometry(r.size(), !media.isEmpty(), true);
                w.writeTextElement("Text", n.label);
                if (!media.isEmpty()) {
                    w.writeStartElement("ForeignData");
                    w.writeAttribute("ForeignType", "Bitmap");
                    w.writeAttribute("CompressionType", "PNG");
                    w.writeEmptyElement("Rel");
                    w.writeAttribute(kRelNs, "id", relOfMedia.value(media));
                    w.writeEndElement();
                }
                w.writeEndElement();
            }

            // Connectors, glued to the devices.
            QHash<QString, const Node *> nodeById;
            for (const Node &n : doc.nodes) nodeById.insert(n.id, &n);
            for (const Link &l : doc.links) {
                const Node *a = nodeById.value(l.fromNode), *b = nodeById.value(l.toNode);
                if (!a || !b) continue;
                auto end = [&](const Node *n, int port, const QPointF &toward) {
                    const QRectF r(n->pos, n->size);
                    const QList<QPointF> ports = shape(n->stencilId).ports;
                    if (port >= 0 && port < ports.size() && n->rotation == 0 && !n->flipH && !n->flipV)
                        return QPointF(r.left() + ports[port].x() * r.width(), r.top() + ports[port].y() * r.height());
                    // Where the line to the other end leaves the shape.
                    const QPointF c = r.center(), dlt = toward - c;
                    if (qFuzzyIsNull(dlt.x()) && qFuzzyIsNull(dlt.y())) return c;
                    const qreal tx = qFuzzyIsNull(dlt.x()) ? 1e9 : r.width() / 2 / qAbs(dlt.x());
                    const qreal ty = qFuzzyIsNull(dlt.y()) ? 1e9 : r.height() / 2 / qAbs(dlt.y());
                    return c + dlt * std::min(tx, ty);
                };
                const QPointF towardA = l.waypoints.isEmpty() ? QRectF(b->pos, b->size).center() : l.waypoints.first();
                const QPointF towardB = l.waypoints.isEmpty() ? QRectF(a->pos, a->size).center() : l.waypoints.last();
                QList<QPointF> pts;
                pts << end(a, l.fromPort, towardA);
                if (l.route == QLatin1String("orthogonal") && l.waypoints.isEmpty()) {
                    // A simple elbow, as the route is recomputed on screen anyway.
                    const QPointF p = end(b, l.toPort, towardB);
                    if (!qFuzzyCompare(pts.first().x(), p.x()) && !qFuzzyCompare(pts.first().y(), p.y()))
                        pts << QPointF(pts.first().x(), (pts.first().y() + p.y()) / 2) << QPointF(p.x(), (pts.first().y() + p.y()) / 2);
                } else {
                    pts << l.waypoints;
                }
                pts << end(b, l.toPort, towardB);
                const int id = nextId++;
                const qreal bx = X(pts.first().x()), by = Y(pts.first().y());
                const qreal ex = X(pts.last().x()), ey = Y(pts.last().y());
                w.writeStartElement("Shape");
                w.writeAttribute("ID", QString::number(id));
                w.writeAttribute("NameU", QStringLiteral("Dynamic connector.%1").arg(id));
                w.writeAttribute("Type", "Shape");
                w.writeAttribute("LineStyle", "0");
                w.writeAttribute("FillStyle", "0");
                w.writeAttribute("TextStyle", "0");
                x.cell("PinX", (bx + ex) / 2, "IN", "(BeginX+EndX)/2");
                x.cell("PinY", (by + ey) / 2, "IN", "(BeginY+EndY)/2");
                x.cell("Width", ex - bx, "IN", "EndX-BeginX");
                x.cell("Height", ey - by, "IN", "EndY-BeginY");
                x.cell("LocPinX", (ex - bx) / 2, "IN", "Width*0.5");
                x.cell("LocPinY", (ey - by) / 2, "IN", "Height*0.5");
                x.cell("BeginX", bx, "IN");
                x.cell("BeginY", by, "IN");
                x.cell("EndX", ex, "IN");
                x.cell("EndY", ey, "IN");
                x.cell("ObjType", "2");
                x.cell("OneD", "1");
                x.cell("LineColor", l.style.color);
                x.cell("LineWeight", l.style.width * 0.75 / 72.0, "PT");
                x.cell("LinePattern", pattern(l.style.dash));
                x.cell("BeginArrow", arrow(l.style.arrowStart));
                x.cell("EndArrow", arrow(l.style.arrowEnd));
                x.cell("Rounding", l.route == QLatin1String("curved") ? 0.25 : 0, "IN");
                x.cell("TxtPinX", (ex - bx) / 2, "IN", "Width*0.5");
                x.cell("TxtPinY", (ey - by) / 2, "IN", "Height*0.5");
                x.cell("TxtWidth", 1.5, "IN");
                x.cell("TxtHeight", 0.25, "IN");
                x.cell("TxtLocPinX", 0.75, "IN", "TxtWidth*0.5");
                x.cell("TxtLocPinY", 0.125, "IN", "TxtHeight*0.5");
                QList<std::pair<QString, QString>> data;
                for (auto it = l.properties.cbegin(); it != l.properties.cend(); ++it)
                    if (!isStructuredKey(it.key()) && !it.value().toString().isEmpty())
                        data << std::pair{it.key(), it.value().toString()};
                if (!data.isEmpty()) {
                    w.writeStartElement("Section");
                    w.writeAttribute("N", "Property");
                    QSet<QString> names;
                    for (int i = 0; i < data.size(); ++i) {
                        QString rn = rowName(data[i].first, i);
                        while (names.contains(rn)) rn += '_';
                        names.insert(rn);
                        w.writeStartElement("Row");
                        w.writeAttribute("N", rn);
                        x.cell("Label", data[i].first);
                        x.cell("Value", data[i].second, "STR");
                        w.writeEndElement();
                    }
                    w.writeEndElement();
                }
                w.writeStartElement("Section");
                w.writeAttribute("N", "Geometry");
                w.writeAttribute("IX", "0");
                x.cell("NoFill", "1");
                for (int i = 0; i < pts.size(); ++i) {
                    w.writeStartElement("Row");
                    w.writeAttribute("T", i == 0 ? "MoveTo" : "LineTo");
                    w.writeAttribute("IX", QString::number(i + 1));
                    x.cell("X", X(pts[i].x()) - bx, "IN");
                    x.cell("Y", Y(pts[i].y()) - by, "IN");
                    w.writeEndElement();
                }
                w.writeEndElement();
                if (!l.label.isEmpty())
                    w.writeTextElement("Text", l.label);
                w.writeEndElement();
                auto glue = [&](const char *cell, const Node *n, int port) {
                    const int ports = int(shape(n->stencilId).ports.size());
                    if (port >= 0 && port < ports)
                        glues << Glue{id, cell, shapeId.value(n->id), 100 + port, QStringLiteral("Connections.X%1").arg(port + 1)};
                    else
                        glues << Glue{id, cell, shapeId.value(n->id), 3, QStringLiteral("PinX")};
                };
                glue("BeginX", a, l.fromPort);
                glue("EndX", b, l.toPort);
            }

            for (const Annotation &a : doc.annotations)
                if (!behind(a)) writeAnnotation(a);
            w.writeEndElement();  // Shapes

            if (!glues.isEmpty()) {
                w.writeStartElement("Connects");
                for (const Glue &g : glues) {
                    w.writeEmptyElement("Connect");
                    w.writeAttribute("FromSheet", QString::number(g.from));
                    w.writeAttribute("FromCell", g.fromCell);
                    w.writeAttribute("FromPart", QByteArray(g.fromCell) == "BeginX" ? "9" : "12");
                    w.writeAttribute("ToSheet", QString::number(g.to));
                    w.writeAttribute("ToCell", g.toCell);
                    w.writeAttribute("ToPart", QString::number(g.toPart));
                }
                w.writeEndElement();
            }
            w.writeEndElement();  // PageContents
            w.writeEndDocument();
            parts << Part{QStringLiteral("visio/pages/page%1.xml").arg(pageNo), pageXml};
            if (!pageRels.isEmpty())
                parts << Part{QStringLiteral("visio/pages/_rels/page%1.xml.rels").arg(pageNo), rels(pageRels)};
        }
        pw.writeEndElement();
        pw.writeEndDocument();
    }

    parts << Part{"visio/pages/pages.xml", pagesXml};
    parts << Part{"visio/pages/_rels/pages.xml.rels", rels(pagesRels)};
    parts << Part{"visio/document.xml", documentXml()};
    parts << Part{"visio/_rels/document.xml.rels",
                  rels({{"rId1", "http://schemas.microsoft.com/visio/2010/relationships/pages", "pages/pages.xml"},
                        {"rId2", "http://schemas.microsoft.com/visio/2010/relationships/windows", "windows.xml"}})};
    parts << Part{"visio/windows.xml",
                  QByteArray("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<Windows ClientWidth=\"1280\" ClientHeight=\"800\" "
                             "xmlns=\"http://schemas.microsoft.com/office/visio/2012/main\" "
                             "xmlns:r=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships\" "
                             "xml:space=\"preserve\"><Window ID=\"0\" WindowType=\"Drawing\" WindowState=\"1073741824\" "
                             "ClientWidth=\"1280\" ClientHeight=\"800\" Page=\"0\" ViewScale=\"-1\" ViewCenterX=\"0\" "
                             "ViewCenterY=\"0\"><ShowRulers>1</ShowRulers><ShowGrid>1</ShowGrid><ShowPageBreaks>0</ShowPageBreaks>"
                             "<ShowGuides>1</ShowGuides><ShowConnectionPoints>1</ShowConnectionPoints><GlueSettings>9</GlueSettings>"
                             "<SnapSettings>295</SnapSettings><SnapExtensions>34</SnapExtensions><DynamicGridEnabled>0</DynamicGridEnabled>"
                             "<TabSplitterPos>0.5</TabSplitterPos></Window></Windows>")};
    {
        QByteArray core;
        QXmlStreamWriter w(&core);
        w.writeStartDocument();
        w.writeStartElement("cp:coreProperties");
        w.writeNamespace("http://schemas.openxmlformats.org/package/2006/metadata/core-properties", "cp");
        w.writeNamespace("http://purl.org/dc/elements/1.1/", "dc");
        w.writeTextElement("dc:title", d.title);
        w.writeTextElement("dc:creator", "NetDraft");
        w.writeEndElement();
        w.writeEndDocument();
        parts << Part{"docProps/core.xml", core};
    }
    parts << Part{"docProps/app.xml",
                  QByteArray("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<Properties "
                             "xmlns=\"http://schemas.openxmlformats.org/officeDocument/2006/extended-properties\">"
                             "<Application>NetDraft</Application></Properties>")};
    parts << Part{"_rels/.rels",
                  rels({{"rId1", "http://schemas.microsoft.com/visio/2010/relationships/document", "visio/document.xml"},
                        {"rId2", "http://schemas.openxmlformats.org/package/2006/relationships/metadata/core-properties",
                         "docProps/core.xml"},
                        {"rId3", "http://schemas.openxmlformats.org/officeDocument/2006/relationships/extended-properties",
                         "docProps/app.xml"}})};
    parts.prepend(Part{"[Content_Types].xml", contentTypes(int(d.pages.size()), !mediaOf.isEmpty())});

    mz_zip_archive zip{};
    if (!mz_zip_writer_init_heap(&zip, 0, 64 * 1024)) {
        if (error) *error = QCoreApplication::translate("Vsdx", "Cannot create the package.");
        return {};
    }
    bool ok = true;
    for (const Part &p : parts)
        ok = ok && mz_zip_writer_add_mem(&zip, p.name.toUtf8().constData(), p.data.constData(), size_t(p.data.size()),
                                         MZ_DEFAULT_COMPRESSION);
    void *buf = nullptr;
    size_t size = 0;
    ok = ok && mz_zip_writer_finalize_heap_archive(&zip, &buf, &size);
    QByteArray out = ok ? QByteArray(static_cast<const char *>(buf), qsizetype(size)) : QByteArray();
    if (buf) mz_free(buf);   // handed over by finalize
    mz_zip_writer_end(&zip);
    if (!ok && error) *error = QCoreApplication::translate("Vsdx", "Cannot write the package.");
    return out;
}

} // namespace netd
