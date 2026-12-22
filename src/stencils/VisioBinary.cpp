// SPDX-License-Identifier: GPL-3.0-or-later
//
// Visio 2002–2010 drawings (.vsd) through libvisio, the reader LibreOffice uses.
// libvisio does not hand out Visio's objects: it draws the pages through
// librevenge's drawing interface (paths, pictures, text boxes, layers). This file
// records those calls, splits each page into the things Visio drew one by one,
// and rebuilds a NetDraft drawing from them:
//   - a drawn shape (or group) becomes a shape of the drawing, with its own look
//     (an SVG made by librevenge's SVG generator) and the text inside as label;
//   - an open line whose two ends touch two shapes becomes a link between them;
//   - other lines become drawings, other text becomes text boxes.
#include "stencils/VisioImport.h"
#include "stencils/Metafile.h"
#include "stencils/StencilLibrary.h"

#include <QColor>
#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QLineF>
#include <QRegularExpression>

#include <librevenge-generators/librevenge-generators.h>
#include <librevenge-stream/librevenge-stream.h>
#include <librevenge/librevenge.h>
#include <libvisio/libvisio.h>

#include <functional>
#include <memory>

namespace netd {

bool visioBinarySupported() { return true; }

namespace {

using librevenge::RVNGDrawingInterface;
using librevenge::RVNGPropertyList;
using librevenge::RVNGPropertyListVector;
using librevenge::RVNGString;

using Call = std::function<void(RVNGDrawingInterface *)>;

// One thing drawn at the top level of a page.
struct Unit {
    QList<Call> calls;       // replayed into the SVG generator (text left out)
    QList<Call> textCalls;   // the text objects, for text boxes
    QRectF box;              // inches, y down
    QString text;
    bool hasGraphics = false;
    bool onlyOpenLines = true;
    QList<QPointF> lineEnds; // first and last point of the line, if it is one
    QList<QPointF> linePoints;
    QString lineColor;
    double lineWidth = 0;
    bool arrowStart = false, arrowEnd = false;
    QString dash;
};

struct PageRec {
    RVNGPropertyList props;
    QString name;
    double width = 11, height = 8.5;
    QList<Unit> units;
    int unsupportedPictures = 0; // pictures NetDraft cannot draw
};

double prop(const RVNGPropertyList &p, const char *key, double def = 0)
{
    const librevenge::RVNGProperty *v = p[key];
    return v ? v->getDouble() : def;
}

QString str(const RVNGPropertyList &p, const char *key)
{
    const librevenge::RVNGProperty *v = p[key];
    return v ? QString::fromUtf8(v->getStr().cstr()) : QString();
}

class Recorder : public RVNGDrawingInterface {
public:
    QList<PageRec> pages;

    void startDocument(const RVNGPropertyList &) override {}
    void endDocument() override {}
    void setDocumentMetaData(const RVNGPropertyList &) override {}
    void defineEmbeddedFont(const RVNGPropertyList &) override {}
    void startPage(const RVNGPropertyList &p) override
    {
        PageRec pg;
        pg.props = p;
        pg.name = str(p, "draw:name");
        pg.width = prop(p, "svg:width", 11);
        pg.height = prop(p, "svg:height", 8.5);
        pages << pg;
        // A broken file may end a page inside a group or a text: start clean.
        m_depth = 0;
        m_inText = 0;
        m_textOwner.clear();
        m_single = false;
        m_inPage = true;
    }
    void endPage() override { m_inPage = false; }
    void startMasterPage(const RVNGPropertyList &) override { ++m_skip; }
    void endMasterPage() override { --m_skip; }
    void setStyle(const RVNGPropertyList &p) override
    {
        m_style = p;
        if (live() && inUnit())
            unit().calls << [p](RVNGDrawingInterface *d) { d->setStyle(p); };
    }
    void startLayer(const RVNGPropertyList &p) override
    {
        if (m_skip || !m_inPage) return;
        open();
        if (live()) unit().calls << [p](RVNGDrawingInterface *d) { d->startLayer(p); };
    }
    void endLayer() override
    {
        if (!live() || !inUnit()) return;
        unit().calls << [](RVNGDrawingInterface *d) { d->endLayer(); };
        close();
    }
    void startEmbeddedGraphics(const RVNGPropertyList &p) override { record([p](RVNGDrawingInterface *d) { d->startEmbeddedGraphics(p); }); }
    void endEmbeddedGraphics() override { record([](RVNGDrawingInterface *d) { d->endEmbeddedGraphics(); }); }
    void openGroup(const RVNGPropertyList &p) override
    {
        if (m_skip || !m_inPage) return;
        open();
        if (live()) unit().calls << [p](RVNGDrawingInterface *d) { d->openGroup(p); };
    }
    void closeGroup() override
    {
        if (!live() || !inUnit()) return;
        unit().calls << [](RVNGDrawingInterface *d) { d->closeGroup(); };
        close();
    }
    void drawRectangle(const RVNGPropertyList &p) override
    {
        shape(QRectF(prop(p, "svg:x"), prop(p, "svg:y"), prop(p, "svg:width"), prop(p, "svg:height")), true,
              [p](RVNGDrawingInterface *d) { d->drawRectangle(p); });
    }
    void drawEllipse(const RVNGPropertyList &p) override
    {
        const double rx = prop(p, "svg:rx"), ry = prop(p, "svg:ry");
        shape(QRectF(prop(p, "svg:cx") - rx, prop(p, "svg:cy") - ry, 2 * rx, 2 * ry), true,
              [p](RVNGDrawingInterface *d) { d->drawEllipse(p); });
    }
    void drawPolygon(const RVNGPropertyList &p) override
    {
        shape(points(p.child("svg:points")), true, [p](RVNGDrawingInterface *d) { d->drawPolygon(p); });
    }
    void drawPolyline(const RVNGPropertyList &p) override
    {
        shape(points(p.child("svg:points")), false, [p](RVNGDrawingInterface *d) { d->drawPolyline(p); });
    }
    void drawPath(const RVNGPropertyList &p) override
    {
        QList<QPointF> pts;
        bool closed = false;
        if (const RVNGPropertyListVector *v = p.child("svg:d"))
            for (unsigned long i = 0; i < v->count(); ++i) {
                const RVNGPropertyList &e = (*v)[i];
                const QString action = str(e, "librevenge:path-action");
                if (action == QLatin1String("Z"))
                    closed = true;
                else if (e["svg:x"] && e["svg:y"])
                    pts << QPointF(prop(e, "svg:x"), prop(e, "svg:y"));
                if (e["svg:x1"] && e["svg:y1"])
                    m_extra << QPointF(prop(e, "svg:x1"), prop(e, "svg:y1"));
                if (e["svg:x2"] && e["svg:y2"])
                    m_extra << QPointF(prop(e, "svg:x2"), prop(e, "svg:y2"));
            }
        if (pts.size() >= 2 && QLineF(pts.first(), pts.last()).length() < 1e-4)
            closed = true;
        shape(pts, closed, [p](RVNGDrawingInterface *d) { d->drawPath(p); });
    }
    void drawGraphicObject(const RVNGPropertyList &p) override
    {
        const QString mime = p["librevenge:mime-type"] ? QString::fromUtf8(p["librevenge:mime-type"]->getStr().cstr()) : QString();
        if (mime.contains(QLatin1String("emf")) || mime.contains(QLatin1String("wmf"))) {
            // Drawn as vectors when the SVG is made (metafile::inlineMetafileImages).
            const librevenge::RVNGProperty *data = p["office:binary-data"];
            const QByteArray bytes = data ? QByteArray::fromBase64(QByteArray(data->getStr().cstr())) : QByteArray();
            if (metafile::detect(bytes) == metafile::Kind::None) {
                if (m_inPage && !m_skip)
                    ++pages.last().unsupportedPictures;
                return;
            }
        }
        shape(QRectF(prop(p, "svg:x"), prop(p, "svg:y"), prop(p, "svg:width"), prop(p, "svg:height")), true,
              [p](RVNGDrawingInterface *d) { d->drawGraphicObject(p); });
    }
    void drawConnector(const RVNGPropertyList &p) override { record([p](RVNGDrawingInterface *d) { d->drawConnector(p); }); }
    void startTextObject(const RVNGPropertyList &p) override
    {
        if (m_skip || !m_inPage) return;
        const bool own = !inUnit();
        if (own)
            open();
        m_textOwner << own;   // one entry per open text: they may nest
        ++m_inText;
        if (!live()) return;
        Unit &u = unit();
        u.box = u.box.united(QRectF(prop(p, "svg:x"), prop(p, "svg:y"), prop(p, "svg:width"), prop(p, "svg:height")));
        if (!u.text.isEmpty() && !u.text.endsWith('\n'))
            u.text += '\n';
        u.textCalls << [p](RVNGDrawingInterface *d) { d->startTextObject(p); };
    }
    void endTextObject() override
    {
        if (!m_inText) return;
        text([](RVNGDrawingInterface *d) { d->endTextObject(); });
        --m_inText;
        if (!m_textOwner.isEmpty() && m_textOwner.takeLast())
            close();
    }
    void startTableObject(const RVNGPropertyList &) override {}
    void openTableRow(const RVNGPropertyList &) override {}
    void closeTableRow() override {}
    void openTableCell(const RVNGPropertyList &) override {}
    void closeTableCell() override {}
    void insertCoveredTableCell(const RVNGPropertyList &) override {}
    void endTableObject() override {}
    void insertTab() override { addText(QStringLiteral("\t"), [](RVNGDrawingInterface *d) { d->insertTab(); }); }
    void insertSpace() override { addText(QStringLiteral(" "), [](RVNGDrawingInterface *d) { d->insertSpace(); }); }
    void insertText(const RVNGString &t) override
    {
        const RVNGString copy(t);
        addText(QString::fromUtf8(t.cstr()), [copy](RVNGDrawingInterface *d) { d->insertText(copy); });
    }
    void insertLineBreak() override { addText(QStringLiteral("\n"), [](RVNGDrawingInterface *d) { d->insertLineBreak(); }); }
    void insertField(const RVNGPropertyList &p) override { text([p](RVNGDrawingInterface *d) { d->insertField(p); }); }
    void openOrderedListLevel(const RVNGPropertyList &p) override { text([p](RVNGDrawingInterface *d) { d->openOrderedListLevel(p); }); }
    void openUnorderedListLevel(const RVNGPropertyList &p) override { text([p](RVNGDrawingInterface *d) { d->openUnorderedListLevel(p); }); }
    void closeOrderedListLevel() override { text([](RVNGDrawingInterface *d) { d->closeOrderedListLevel(); }); }
    void closeUnorderedListLevel() override { text([](RVNGDrawingInterface *d) { d->closeUnorderedListLevel(); }); }
    void openListElement(const RVNGPropertyList &p) override { text([p](RVNGDrawingInterface *d) { d->openListElement(p); }); }
    void closeListElement() override { text([](RVNGDrawingInterface *d) { d->closeListElement(); }); }
    void defineParagraphStyle(const RVNGPropertyList &) override {}
    void openParagraph(const RVNGPropertyList &p) override
    {
        if (live() && m_inText && !unit().text.isEmpty() && !unit().text.endsWith('\n'))
            unit().text += '\n';
        text([p](RVNGDrawingInterface *d) { d->openParagraph(p); });
    }
    void closeParagraph() override { text([](RVNGDrawingInterface *d) { d->closeParagraph(); }); }
    void defineCharacterStyle(const RVNGPropertyList &) override {}
    void openSpan(const RVNGPropertyList &p) override { text([p](RVNGDrawingInterface *d) { d->openSpan(p); }); }
    void closeSpan() override { text([](RVNGDrawingInterface *d) { d->closeSpan(); }); }
    void openLink(const RVNGPropertyList &p) override { text([p](RVNGDrawingInterface *d) { d->openLink(p); }); }
    void closeLink() override { text([](RVNGDrawingInterface *d) { d->closeLink(); }); }

private:
    bool inUnit() const { return m_depth > 0 || m_inText > 0 || m_single; }
    // A unit can be written to: on a page (not a master page) that has one.
    bool live() const { return !m_skip && m_inPage && !pages.isEmpty() && !pages.last().units.isEmpty(); }
    Unit &unit() { return pages.last().units.last(); }

    // A new unit at the top level, or one level deeper in the current one.
    void open()
    {
        if (m_skip || !m_inPage)
            return;
        if (m_depth == 0 && !m_inText) {
            pages.last().units << Unit();
            const RVNGPropertyList style = m_style;
            unit().calls << [style](RVNGDrawingInterface *d) { d->setStyle(style); };
        }
        ++m_depth;
    }
    void close()
    {
        if (m_depth > 0)
            --m_depth;
    }

    void record(const Call &c)
    {
        if (live() && inUnit())
            unit().calls << c;
    }
    void text(const Call &c)
    {
        if (live() && m_inText)
            unit().textCalls << c;
    }
    void addText(const QString &t, const Call &c)
    {
        if (!live() || !m_inText)
            return;
        unit().text += t;
        unit().textCalls << c;
    }

    static QList<QPointF> points(const RVNGPropertyListVector *v)
    {
        QList<QPointF> out;
        if (v)
            for (unsigned long i = 0; i < v->count(); ++i)
                out << QPointF(prop((*v)[i], "svg:x"), prop((*v)[i], "svg:y"));
        return out;
    }

    void shape(const QRectF &r, bool closed, const Call &c) { shape(QList<QPointF>{r.topLeft(), r.bottomRight()}, closed, c, r); }
    void shape(const QList<QPointF> &pts, bool closed, const Call &c, QRectF box = {})
    {
        if (m_skip || !m_inPage) {
            m_extra.clear();
            return;
        }
        const bool own = !inUnit();
        if (own) {
            open();
            m_single = true;
        }
        if (!live()) {
            m_extra.clear();
            m_single = false;
            return;
        }
        Unit &u = unit();
        u.calls << c;
        if (box.isNull())
            for (const QPointF &p : pts + m_extra)
                box = box.isNull() ? QRectF(p, QSizeF(1e-6, 1e-6)) : box.united(QRectF(p, QSizeF(1e-6, 1e-6)));
        m_extra.clear();
        u.box = u.box.isNull() ? box : u.box.united(box);
        u.hasGraphics = true;
        const bool filled = str(m_style, "draw:fill") != QLatin1String("none") && closed;
        if (filled || closed || pts.size() < 2) {
            u.onlyOpenLines = false;
        } else {
            u.linePoints += pts;
            u.lineColor = str(m_style, "svg:stroke-color");
            u.lineWidth = prop(m_style, "svg:stroke-width");
            u.dash = str(m_style, "draw:stroke");
            u.arrowStart = m_style["draw:marker-start-path"] != nullptr;
            u.arrowEnd = m_style["draw:marker-end-path"] != nullptr;
        }
        if (own) {
            close();
            m_single = false;
        }
    }

    RVNGPropertyList m_style;
    QList<QPointF> m_extra;
    int m_depth = 0;
    int m_inText = 0;
    int m_skip = 0;
    QList<bool> m_textOwner;   // per open text object: did it open its own unit?
    bool m_single = false;
    bool m_inPage = false;
};

// The SVG of some units of a page, cropped to `box` (inches).
QByteArray unitsSvg(const PageRec &page, const QList<const Unit *> &units, const QRectF &box)
{
    librevenge::RVNGStringVector out;
    librevenge::RVNGSVGDrawingGenerator gen(out, "");
    gen.startPage(page.props);
    for (const Unit *u : units)
        for (const Call &c : u->calls)
            c(&gen);
    gen.endPage();
    if (out.empty())
        return {};
    QString svg = QString::fromUtf8(out[0].cstr());
    // The generator works in points on the whole page: show only the unit.
    const double pt = 72, m = 2;   // a little margin for line widths
    const QRectF vb(box.left() * pt - m, box.top() * pt - m, box.width() * pt + 2 * m, box.height() * pt + 2 * m);
    static const QRegularExpression root(QStringLiteral("<svg([^>]*?)width=\"[^\"]*\"\\s*height=\"[^\"]*\"\\s*viewBox=\"[^\"]*\""));
    svg.replace(root, QStringLiteral("<svg\\1width=\"%1\" height=\"%2\" viewBox=\"%3 %4 %1 %2\"")
                          .arg(vb.width()).arg(vb.height()).arg(vb.left()).arg(vb.top()));
    const int start = int(svg.indexOf(QStringLiteral("<svg")));
    if (start > 0)
        svg = svg.mid(start);
    // EMF/WMF pictures become drawings; BMP pictures keep their transparency.
    if (svg.contains(QLatin1String("data:image/emf")) || svg.contains(QLatin1String("data:image/wmf"))
        || svg.contains(QLatin1String("data:image/bmp")))
        svg = metafile::inlineMetafileImages(svg);
    return svg.toUtf8();
}

QByteArray unitSvg(const PageRec &page, const Unit &u, const QRectF &box) { return unitsSvg(page, {&u}, box); }

// Accept only binary Visio containers (OLE2 or Visio 1-5 raw header) so
// crafted ZIP/OPC packages renamed to .vsd/.vss never reach libvisio's VSDXParser.
bool isBinaryVisioHeader(const QByteArray &bytes)
{
    static const QByteArray ole2("\xD0\xCF\x11\xE0\xA1\xB1\x1A\xE1", 8);
    static const QByteArray raw("Visio (TM) Drawing\r\n\0", 21);
    return bytes.startsWith(ole2) || bytes.startsWith(raw);
}

} // namespace

VisioImportResult importVisioBinaryStencil(const QString &path)
{
    VisioImportResult res;
    QFile file(path);
    const QByteArray bytes = file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
    if (!isBinaryVisioHeader(bytes)) {
        res.error = QCoreApplication::translate("VisioImport", "Not a Visio stencil NetDraft can read.");
        return res;
    }
    librevenge::RVNGStringStream input(reinterpret_cast<const unsigned char *>(bytes.constData()), unsigned(bytes.size()));
    Recorder rec;
    if (!libvisio::VisioDocument::isSupported(&input) || !libvisio::VisioDocument::parseStencils(&input, &rec)) {
        res.error = QCoreApplication::translate("VisioImport", "Not a Visio stencil NetDraft can read.");
        return res;
    }
    // One page per master: all it draws (text aside) is the shape.
    for (const PageRec &pg : std::as_const(rec.pages)) {
        QList<const Unit *> units;
        QRectF box;
        for (const Unit &u : pg.units)
            if (u.hasGraphics) {
                units << &u;
                box = box.isNull() ? u.box.normalized() : box.united(u.box.normalized());
            }
        if (pg.unsupportedPictures || units.isEmpty() || box.width() <= 0 || box.height() <= 0) {
            res.skipped << (pg.unsupportedPictures ? QStringLiteral("%1: picture NetDraft cannot draw (damaged, or EMF+ only)")
                                                    : QStringLiteral("%1: no drawing")).arg(pg.name);
            continue;
        }
        VisioShape shape;
        shape.name = pg.name.isEmpty() ? QStringLiteral("Shape %1").arg(res.shapes.size() + 1) : pg.name;
        shape.svg = unitsSvg(pg, units, box);
        shape.size = StencilLibrary::fitSize(QSizeF(box.width() * 96, box.height() * 96), 120, 32);
        res.shapes << shape;
    }
    if (res.shapes.isEmpty() && res.skipped.isEmpty())
        res.error = QCoreApplication::translate("VisioImport", "This file contains no shapes.");
    return res;
}

VisioDrawingResult importVisioBinary(const QString &path)
{
    VisioDrawingResult res;
    QFile file(path);
    const QByteArray bytes = file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
    if (!isBinaryVisioHeader(bytes)) {
        res.error = QCoreApplication::translate("VisioImport", "Not a Visio drawing NetDraft can read.");
        return res;
    }
    librevenge::RVNGStringStream input(reinterpret_cast<const unsigned char *>(bytes.constData()), unsigned(bytes.size()));
    if (!libvisio::VisioDocument::isSupported(&input)) {
        res.error = QCoreApplication::translate("VisioImport", "Not a Visio drawing NetDraft can read.");
        return res;
    }
    Recorder rec;
    if (!libvisio::VisioDocument::parse(&input, &rec) || rec.pages.isEmpty()) {
        res.error = QCoreApplication::translate("VisioImport", "This drawing could not be read.");
        return res;
    }
    constexpr double kPx = 96;
    const QString name = QFileInfo(path).completeBaseName();
    const QString libId = QStringLiteral("visio-drawing");
    QHash<QByteArray, QString> stencilOfSvg;

    for (const PageRec &pg : std::as_const(rec.pages)) {
        Document doc;
        doc.pageId = Document::newId();
        doc.pageName = pg.name.isEmpty() ? QCoreApplication::translate("VisioImport", "Page %1").arg(res.drawing.pages.size() + 1)
                                         : pg.name;
        doc.setup.landscape = pg.width >= pg.height;
        auto toScene = [](const QPointF &p) { return p * kPx; };
        auto sceneRect = [](const QRectF &r) { return QRectF(r.topLeft() * kPx, r.size() * kPx); };

        // Shapes first, so lines can find the shapes their ends touch.
        struct Placed { QString nodeId; QRectF box; };
        QList<Placed> shapes;
        QList<const Unit *> lines, texts;
        qreal z = 0;
        for (const Unit &u : pg.units) {
            if (!u.hasGraphics) {
                if (!u.text.trimmed().isEmpty())
                    texts << &u;
                continue;
            }
            if (u.onlyOpenLines && u.text.trimmed().isEmpty() && u.linePoints.size() >= 2) {
                lines << &u;
                continue;
            }
            const QRectF box = u.box.normalized();
            if (box.width() <= 0 && box.height() <= 0)
                continue;
            const QByteArray svg = unitSvg(pg, u, box);
            if (svg.isEmpty())
                continue;
            QString stencilId = stencilOfSvg.value(svg);
            if (stencilId.isEmpty()) {
                stencilId = libId + QStringLiteral("/s%1").arg(stencilOfSvg.size() + 1);
                stencilOfSvg.insert(svg, stencilId);
                res.drawing.stencils << QJsonObject{{"id", stencilId}, {"name", QStringLiteral("Shape %1").arg(stencilOfSvg.size())},
                                                    {"library", name},
                                                    {"size", QJsonArray{box.width() * kPx, box.height() * kPx}},
                                                    {"svg", QString::fromUtf8(svg)}};
            }
            Node n;
            n.id = Document::newId();
            n.stencilId = stencilId;
            n.label = u.text.trimmed();
            const QRectF r = sceneRect(box.adjusted(-2.0 / 72, -2.0 / 72, 2.0 / 72, 2.0 / 72));
            n.pos = r.topLeft();
            n.size = r.size();
            n.z = ++z;
            doc.nodes << n;
            shapes << Placed{n.id, box};
        }
        // Lines whose two ends touch two shapes are links.
        auto shapeAt = [&](const QPointF &p) -> QString {
            const double tol = 0.08;   // inches
            QString best;
            double bestArea = 0;
            for (const Placed &s : std::as_const(shapes)) {
                if (!s.box.adjusted(-tol, -tol, tol, tol).contains(p))
                    continue;
                const double area = s.box.width() * s.box.height();
                if (best.isEmpty() || area < bestArea) {
                    best = s.nodeId;
                    bestArea = area;
                }
            }
            return best;
        };
        for (const Unit *u : std::as_const(lines)) {
            const QString a = shapeAt(u->linePoints.first()), b = shapeAt(u->linePoints.last());
            if (!a.isEmpty() && !b.isEmpty() && a != b) {
                Link l;
                l.id = Document::newId();
                l.fromNode = a;
                l.toNode = b;
                bool square = true;
                for (int i = 1; i < u->linePoints.size(); ++i)
                    if (std::abs(u->linePoints[i].x() - u->linePoints[i - 1].x()) > 0.005
                        && std::abs(u->linePoints[i].y() - u->linePoints[i - 1].y()) > 0.005)
                        square = false;
                l.route = square ? QStringLiteral("orthogonal") : QStringLiteral("straight");
                if (!square)
                    for (int i = 1; i + 1 < u->linePoints.size(); ++i)
                        l.waypoints << toScene(u->linePoints[i]);
                if (QColor(u->lineColor).isValid())
                    l.style.color = QColor(u->lineColor).name();
                if (u->lineWidth > 0)
                    l.style.width = std::clamp(u->lineWidth * kPx, 1.0, 12.0);
                if (u->dash == QLatin1String("dash"))
                    l.style.dash = QStringLiteral("dash");
                if (u->arrowStart) l.style.arrowStart = QStringLiteral("arrow");
                if (u->arrowEnd) l.style.arrowEnd = QStringLiteral("arrow");
                doc.links << l;
                continue;
            }
            // A free line: keep it as a drawing.
            const QRectF box = u->box.normalized().adjusted(-0.01, -0.01, 0.01, 0.01);
            const QByteArray svg = unitSvg(pg, *u, box);
            const QString stencilId = libId + QStringLiteral("/s%1").arg(stencilOfSvg.size() + 1);
            stencilOfSvg.insert(svg + QByteArray::number(stencilOfSvg.size()), stencilId);
            res.drawing.stencils << QJsonObject{{"id", stencilId}, {"name", QStringLiteral("Line")}, {"library", name},
                                                {"size", QJsonArray{box.width() * kPx, box.height() * kPx}},
                                                {"ports", QJsonArray{}}, {"svg", QString::fromUtf8(svg)}};
            Node n;
            n.id = Document::newId();
            n.stencilId = stencilId;
            const QRectF r = sceneRect(box);
            n.pos = r.topLeft();
            n.size = r.size();
            n.z = ++z;
            doc.nodes << n;
        }
        for (const Unit *u : std::as_const(texts)) {
            Annotation a = makeAnnotation(QStringLiteral("text"));
            a.id = Document::newId();
            a.rect = sceneRect(u->box.normalized());
            if (a.rect.width() < 20 || a.rect.height() < 12)
                a.rect.setSize(a.rect.size().expandedTo(QSizeF(120, 30)));
            a.text = u->text.trimmed();
            a.z = ++z;
            doc.annotations << a;
        }
        if (pg.unsupportedPictures)
            res.warnings << QCoreApplication::translate("VisioImport", "%1: picture NetDraft cannot draw (damaged, or EMF+ only)")
                                .arg(doc.pageName);
        res.drawing.pages << doc;
    }
    return res;
}

} // namespace netd
