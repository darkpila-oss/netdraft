// SPDX-License-Identifier: GPL-3.0-or-later
//
// Visio 2013+ files are ZIP packages of XML parts (Open Packaging Conventions):
//   visio/masters/masters.xml        list of masters, each pointing to a part
//   visio/masters/masterN.xml        the master's shapes: cells and geometry rows
//   visio/document.xml               style sheets the shapes inherit from
//   visio/media/*                    pictures used by "foreign" shapes
// Coordinates are inches with y pointing up; angles are radians.
#include <QCoreApplication>
#include "stencils/VisioImport.h"
#include "stencils/Metafile.h"
#include "stencils/StencilLibrary.h"
#include "core/NetworkData.h"

#include "miniz.h"

#include <QBuffer>
#include <QColor>
#include <QLineF>
#include <QRegularExpression>
#include <QDir>
#include <QDomDocument>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <functional>
#include <QHash>
#include <QImage>
#include <QPainterPath>
#include <QTransform>
#include <QtMath>
#include <algorithm>
#include <cmath>
#include <optional>

namespace netd {

namespace {

class ZipReader {
public:
    static constexpr mz_uint64 kMaxEntrySize = 128ull * 1024 * 1024;
    explicit ZipReader(const QByteArray &data) : m_data(data)
    {
        mz_zip_zero_struct(&m_zip);
        m_ok = mz_zip_reader_init_mem(&m_zip, m_data.constData(), size_t(m_data.size()), 0);
    }
    ~ZipReader()
    {
        if (m_ok)
            mz_zip_reader_end(&m_zip);
    }
    bool ok() const { return m_ok; }
    QByteArray read(const QString &name)
    {
        if (!m_ok)
            return {};
        const int i = mz_zip_reader_locate_file(&m_zip, name.toUtf8().constData(), nullptr, 0);
        if (i < 0)
            return {};
        // Parts used more than once (a picture on many shapes) are unpacked once.
        if (const auto it = m_parts.constFind(i); it != m_parts.cend())
            return *it;
        // A small file that unpacks to gigabytes (zip bomb) is refused. miniz
        // never writes more than the size in the header, so checking it is enough.
        mz_zip_archive_file_stat st;
        if (!mz_zip_reader_file_stat(&m_zip, mz_uint(i), &st) || st.m_uncomp_size > kMaxEntrySize
            || st.m_uncomp_size > m_left)
            return {};
        m_left -= st.m_uncomp_size;
        size_t size = 0;
        void *p = mz_zip_reader_extract_to_heap(&m_zip, mz_uint(i), &size, 0);
        if (!p)
            return {};
        QByteArray out(static_cast<const char *>(p), qsizetype(size));
        mz_free(p);
        m_parts.insert(i, out);
        return out;
    }

private:
    QHash<int, QByteArray> m_parts;
    mz_uint64 m_left = 1024ull * 1024 * 1024;   // for the whole package
    QByteArray m_data;
    mz_zip_archive m_zip;
    bool m_ok = false;
};

QDomDocument parseXml(const QByteArray &data)
{
    QDomDocument d;
    if (data.isEmpty() || !d.setContent(data))
        return {};
    return d;
}

// Relationship id → package path, for the part at `partPath`.
QHash<QString, QString> readRels(ZipReader &zip, const QString &partPath)
{
    QHash<QString, QString> out;
    const QString dir = partPath.section('/', 0, -2);
    const QString relsPath = dir + QStringLiteral("/_rels/") + partPath.section('/', -1) + QStringLiteral(".rels");
    const QDomDocument d = parseXml(zip.read(relsPath));
    for (QDomElement r = d.documentElement().firstChildElement("Relationship"); !r.isNull();
         r = r.nextSiblingElement("Relationship")) {
        QString target = r.attribute("Target");
        target = target.startsWith('/') ? target.mid(1) : QDir::cleanPath(dir + '/' + target);
        out.insert(r.attribute("Id"), target);
    }
    return out;
}

using Cells = QHash<QString, QDomElement>;

Cells cellsOf(const QDomElement &parent)
{
    Cells c;
    for (QDomElement e = parent.firstChildElement("Cell"); !e.isNull(); e = e.nextSiblingElement("Cell"))
        c.insert(e.attribute("N"), e);
    return c;
}

std::optional<double> num(const Cells &c, const QString &name)
{
    const auto it = c.constFind(name);
    if (it == c.cend() || !it->hasAttribute("V"))
        return std::nullopt;
    bool ok = false;
    const double v = it->attribute("V").toDouble(&ok);
    // "nan", "inf" and absurd numbers count as missing.
    return ok && std::abs(v) < 1e9 ? std::optional<double>(v) : std::nullopt;
}

double num(const Cells &c, const QString &name, double def)
{
    return num(c, name).value_or(def);
}

QString text(const Cells &c, const QString &name)
{
    const auto it = c.constFind(name);
    return it == c.cend() ? QString() : it->attribute("V");
}

std::optional<QColor> colour(const QString &v)
{
    static const char *palette[] = {"#000000", "#FFFFFF", "#FF0000", "#00FF00", "#0000FF", "#FFFF00", "#FF00FF",
                                    "#00FFFF", "#800000", "#008000", "#000080", "#808000", "#800080", "#008080",
                                    "#C0C0C0", "#E6E6E6", "#CDCDCD", "#B3B3B3", "#9A9A9A", "#808080", "#666666",
                                    "#4D4D4D", "#333333", "#1A1A1A"};
    if (v.startsWith('#')) {
        const QColor c(v);
        return c.isValid() ? std::optional<QColor>(c) : std::nullopt;
    }
    bool ok = false;
    const int i = v.toInt(&ok);
    if (ok && i >= 0 && i < int(sizeof palette / sizeof *palette))
        return QColor(palette[i]);
    return std::nullopt;
}

// Style sheets: a cell missing on a shape comes from its line/fill style chain.
struct StyleSheet {
    Cells cells;
    QString lineStyle, fillStyle;
};

class Converter {
public:
    Converter(ZipReader &zip) : m_zip(zip)
    {
        const QDomDocument doc = parseXml(zip.read(QStringLiteral("visio/document.xml")));
        const QDomElement sheets = doc.documentElement().firstChildElement("StyleSheets");
        for (QDomElement s = sheets.firstChildElement("StyleSheet"); !s.isNull(); s = s.nextSiblingElement("StyleSheet"))
            m_styles.insert(s.attribute("ID"), StyleSheet{cellsOf(s), s.attribute("LineStyle"), s.attribute("FillStyle")});
    }

    struct Prim {
        QPainterPath fill, stroke;
        QColor fillColor, lineColor;
        double lineWidth = 0;
        QList<std::pair<double, QColor>> stops;   // linear gradient fill, if any
        double gradientAngle = 0;                 // radians, Office style: clockwise on screen
    };
    struct Pic {
        QImage image;
        QTransform pixelToPage;   // for a metafile: its unit square (y down) to the page
        QByteArray metafile;      // EMF/WMF, drawn as vectors

        QSizeF size() const { return metafile.isEmpty() ? QSizeF(image.size()) : QSizeF(1, 1); }
    };

    // Converts one master part; false with *why when there is nothing to draw.
    bool convert(const QString &partPath, VisioShape *out, QString *why)
    {
        begin(partPath);
        const QDomDocument d = parseXml(m_zip.read(partPath));
        if (d.isNull()) {
            *why = QStringLiteral("unreadable master");
            return false;
        }
        const QDomElement shapes = d.documentElement().firstChildElement("Shapes");
        for (QDomElement s = shapes.firstChildElement("Shape"); !s.isNull(); s = s.nextSiblingElement("Shape"))
            shape(s, QTransform(), true);
        QRectF box;
        return finish(out, why, &box);
    }

    // Converts one shape of a page (already merged with its master). *pageBox gets
    // where the drawing sits on the page, in inches with y up.
    bool convertElement(const QDomElement &s, const QString &relsPart, VisioShape *out, QString *why, QRectF *pageBox)
    {
        begin(relsPart);
        shape(s, QTransform(), true);
        return finish(out, why, pageBox);
    }

    // The shape's own frame on the page (inches, y up), ignoring what it draws.
    static QRectF pageRect(const QDomElement &s)
    {
        return toPageOf(cellsOf(s)).mapRect(QRectF(0, 0, num(cellsOf(s), "Width", 0), num(cellsOf(s), "Height", 0)));
    }

    // The points of a line shape (connector) on the page, in inches with y up.
    static QList<QPointF> polyline(const QDomElement &s)
    {
        const Cells c = cellsOf(s);
        const double W = num(c, "Width", 0), H = num(c, "Height", 0);
        const QTransform toPage = toPageOf(c);
        for (QDomElement sec = s.firstChildElement("Section"); !sec.isNull(); sec = sec.nextSiblingElement("Section"))
            if (sec.attribute("N") == QLatin1String("Geometry") && sec.attribute("Del") != "1") {
                bool closed = false;
                const QList<QPolygonF> polys = toPage.map(geometry(sec, W, H, &closed)).toSubpathPolygons();
                if (!polys.isEmpty() && polys.first().size() >= 2)
                    return polys.first().toList();
            }
        if (c.contains("BeginX") && c.contains("EndX"))
            return {QPointF(num(c, "BeginX", 0), num(c, "BeginY", 0)), QPointF(num(c, "EndX", 0), num(c, "EndY", 0))};
        return {};
    }

    // A line or fill cell of the shape, else of its styles.
    QString styleCell(const QDomElement &s, const QString &name, bool line) const
    {
        return styled(cellsOf(s), s, name, line);
    }

private:
    static QTransform toPageOf(const Cells &c)
    {
        const double W = num(c, "Width", 0), H = num(c, "Height", 0);
        const QTransform toOrigin = QTransform::fromTranslate(-num(c, "LocPinX", W / 2), -num(c, "LocPinY", H / 2));
        const QTransform flip = QTransform::fromScale(num(c, "FlipX", 0) != 0 ? -1 : 1, num(c, "FlipY", 0) != 0 ? -1 : 1);
        QTransform rot;
        rot.rotateRadians(num(c, "Angle", 0));
        return toOrigin * flip * rot * QTransform::fromTranslate(num(c, "PinX", W / 2), num(c, "PinY", H / 2));
    }

    void begin(const QString &relsPart)
    {
        m_prims.clear();
        m_pics.clear();
        m_picOrder.clear();
        m_ports.clear();
        m_metadata.clear();
        m_skippedPictures = 0;
        m_rels = readRels(m_zip, relsPart);
    }

    bool finish(VisioShape *out, QString *why, QRectF *pageBox)
    {
        QRectF box;
        for (const Prim &p : std::as_const(m_prims)) {
            const QRectF r = p.fill.boundingRect().united(p.stroke.boundingRect());
            box = box.isNull() ? r : box.united(r);
        }
        for (const Pic &p : std::as_const(m_pics)) {
            const QRectF r = p.pixelToPage.mapRect(QRectF(QPointF(0, 0), p.size()));
            box = box.isNull() ? r : box.united(r);
        }
        if (box.isNull() || box.width() <= 1e-6 || box.height() <= 1e-6) {
            if (box.isNull() || (box.width() <= 1e-6 && box.height() <= 1e-6)) {
                *why = m_skippedPictures ? QStringLiteral("picture NetDraft cannot draw (damaged, or EMF+ only)")
                                         : QStringLiteral("no drawing (text only)");
                return false;
            }
            box.adjust(-0.01, -0.01, 0.01, 0.01);   // a straight line: give it some thickness
        }

        constexpr double dpi = 96;
        const QTransform toSvg(dpi, 0, 0, -dpi, -box.left() * dpi, box.bottom() * dpi);
        const double w = box.width() * dpi, h = box.height() * dpi;
        auto f = [](double v) { return QString::number(v, 'f', 2).remove(QRegularExpression(QStringLiteral("\\.?0+$"))); };
        auto pathData = [&](const QPainterPath &pp) {
            const QPainterPath p = toSvg.map(pp);
            QString d;
            for (int i = 0; i < p.elementCount(); ++i) {
                const QPainterPath::Element e = p.elementAt(i);
                if (e.isMoveTo()) {
                    d += QStringLiteral("M%1 %2").arg(f(e.x), f(e.y));
                } else if (e.isLineTo()) {
                    d += QStringLiteral("L%1 %2").arg(f(e.x), f(e.y));
                } else if (e.isCurveTo()) {
                    const QPainterPath::Element c2 = p.elementAt(i + 1), c3 = p.elementAt(i + 2);
                    d += QStringLiteral("C%1 %2 %3 %4 %5 %6").arg(f(e.x), f(e.y), f(c2.x), f(c2.y), f(c3.x), f(c3.y));
                    i += 2;
                }
            }
            return d;
        };
        QString svg = QStringLiteral("<svg xmlns=\"http://www.w3.org/2000/svg\" xmlns:xlink=\"http://www.w3.org/1999/xlink\" "
                                     "width=\"%1\" height=\"%2\" viewBox=\"0 0 %1 %2\">\n")
                          .arg(f(w), f(h));
        // Shapes in document order; pictures where they were found.
        int pic = 0, gradients = 0;
        for (const Prim &p : std::as_const(m_prims)) {
            while (pic < m_pics.size() && m_picOrder.value(pic) <= &p - m_prims.constData())
                svg += picture(m_pics[pic++], toSvg, f);
            if (!p.fill.isEmpty() && !p.stops.isEmpty()) {
                const QString id = QStringLiteral("g%1").arg(++gradients);
                const double dx = std::cos(p.gradientAngle) / 2, dy = std::sin(p.gradientAngle) / 2;
                svg += QStringLiteral("<linearGradient id=\"%1\" x1=\"%2\" y1=\"%3\" x2=\"%4\" y2=\"%5\">")
                           .arg(id, f(0.5 - dx), f(0.5 - dy), f(0.5 + dx), f(0.5 + dy));
                for (const auto &[pos, col] : p.stops)
                    svg += QStringLiteral("<stop offset=\"%1\" stop-color=\"%2\" stop-opacity=\"%3\"/>")
                               .arg(f(pos), col.name(), f(col.alphaF()));
                svg += QStringLiteral("</linearGradient>\n<path d=\"%1\" fill=\"url(#%2)\" fill-rule=\"evenodd\" stroke=\"none\"/>\n")
                           .arg(pathData(p.fill), id);
            } else if (!p.fill.isEmpty()) {
                QString opacity = p.fillColor.alphaF() < 0.999 ? QStringLiteral(" fill-opacity=\"%1\"").arg(f(p.fillColor.alphaF())) : QString();
                svg += QStringLiteral("<path d=\"%1\" fill=\"%2\"%3 fill-rule=\"evenodd\" stroke=\"none\"/>\n")
                           .arg(pathData(p.fill), p.fillColor.name(), opacity);
            }
            if (!p.stroke.isEmpty())
                svg += QStringLiteral("<path d=\"%1\" fill=\"none\" stroke=\"%2\" stroke-width=\"%3\" "
                                      "stroke-linejoin=\"round\" stroke-linecap=\"round\"/>\n")
                           .arg(pathData(p.stroke), p.lineColor.name(), f(std::max(0.5, p.lineWidth * dpi)));
        }
        while (pic < m_pics.size())
            svg += picture(m_pics[pic++], toSvg, f);
        svg += QStringLiteral("</svg>\n");

        out->svg = svg.toUtf8();
        out->size = StencilLibrary::fitSize(QSizeF(w, h), 120, 32);
        out->metadata = m_metadata;
        out->ports.clear();
        for (const QPointF &p : std::as_const(m_ports))
            out->ports << QPointF(std::clamp((p.x() - box.left()) / box.width(), 0.0, 1.0),
                                  std::clamp((box.bottom() - p.y()) / box.height(), 0.0, 1.0));
        *pageBox = box;
        return true;
    }

public:
    int skippedPictures() const { return m_skippedPictures; }

private:
    template <typename F>
    QString picture(const Pic &p, const QTransform &toSvg, F f)
    {
        const QTransform m = p.pixelToPage * toSvg;
        if (!p.metafile.isEmpty())
            return metafile::svgElements(p.metafile, QRectF(0, 0, 1, 1), m, QStringLiteral("mf%1_").arg(++m_metafiles)) + '\n';
        QByteArray png;
        QBuffer buf(&png);
        buf.open(QIODevice::WriteOnly);
        p.image.save(&buf, "PNG");
        return QStringLiteral("<image width=\"%1\" height=\"%2\" transform=\"matrix(%3 %4 %5 %6 %7 %8)\" "
                              "xlink:href=\"data:image/png;base64,%9\"/>\n")
            .arg(p.image.width())
            .arg(p.image.height())
            .arg(f(m.m11()), f(m.m12()), f(m.m21()), f(m.m22()), f(m.dx()), f(m.dy()))
            .arg(QString::fromLatin1(png.toBase64()));
    }

    // A cell of the shape, else of its style chain (line or fill style).
    QString styled(const Cells &c, const QDomElement &shapeEl, const QString &name, bool line) const
    {
        if (c.contains(name) && c[name].hasAttribute("V"))
            return c[name].attribute("V");
        QString id = shapeEl.attribute(line ? "LineStyle" : "FillStyle");
        for (int guard = 0; !id.isEmpty() && guard < 16; ++guard) {
            const auto it = m_styles.constFind(id);
            if (it == m_styles.cend())
                break;
            if (it->cells.contains(name) && it->cells[name].hasAttribute("V"))
                return it->cells[name].attribute("V");
            id = line ? it->lineStyle : it->fillStyle;
        }
        return {};
    }

    // Groups nested deeper than this are a broken (or hostile) file: not drawn.
    static constexpr int kMaxDepth = 64;

    void shape(const QDomElement &s, const QTransform &parentToPage, bool topLevel, int depth = 0)
    {
        if (depth > kMaxDepth)
            return;
        const Cells c = cellsOf(s);
        const double W = num(c, "Width", 0), H = num(c, "Height", 0);
        const QTransform toOrigin = QTransform::fromTranslate(-num(c, "LocPinX", W / 2), -num(c, "LocPinY", H / 2));
        const QTransform flip = QTransform::fromScale(num(c, "FlipX", 0) != 0 ? -1 : 1, num(c, "FlipY", 0) != 0 ? -1 : 1);
        QTransform rot;
        rot.rotateRadians(num(c, "Angle", 0));
        const QTransform toPin = QTransform::fromTranslate(num(c, "PinX", W / 2), num(c, "PinY", H / 2));
        const QTransform toPage = toOrigin * flip * rot * toPin * parentToPage;

        // Line and fill, from the shape or its styles.
        const QString linePattern = styled(c, s, "LinePattern", true);
        const QString fillPattern = styled(c, s, "FillPattern", false);
        const QString lineColV = styled(c, s, "LineColor", true);
        const QString lineWV = styled(c, s, "LineWeight", true);
        const QString fillColV = styled(c, s, "FillForegnd", false);
        const double fillTrans = styled(c, s, "FillForegndTrans", false).toDouble();
        // "Themed": the value comes from the document theme; the Office theme's
        // defaults stand in for it (blue fill, darker blue line, 0.75 pt).
        auto themed = [](const QString &v) { return v == QLatin1String("Themed"); };
        Prim prim;
        prim.lineColor = themed(lineColV) ? QColor(0x41, 0x71, 0x9c) : colour(lineColV).value_or(QColor(Qt::black));
        prim.lineWidth = themed(lineWV) ? 0.75 / 72 : lineWV.isEmpty() ? 0.01 : lineWV.toDouble();
        prim.fillColor = themed(fillColV) ? QColor(0x5b, 0x9b, 0xd5) : colour(fillColV).value_or(QColor(Qt::white));
        prim.fillColor.setAlphaF(std::clamp(1.0 - fillTrans, 0.0, 1.0));
        const bool hasLine = linePattern.isEmpty() || themed(linePattern) || linePattern.toDouble() != 0;
        const bool hasFill = fillPattern.isEmpty() || themed(fillPattern) || fillPattern.toDouble() != 0;
        // A picture's frame is not drawn.
        const bool isPicture = s.attribute("Type") == QLatin1String("Foreign");
        if (styled(c, s, "FillGradientEnabled", false).toDouble() != 0) {
            QList<QDomElement> rows;
            for (QDomElement sec = s.firstChildElement("Section"); !sec.isNull(); sec = sec.nextSiblingElement("Section"))
                if (sec.attribute("N") == QLatin1String("FillGradient"))
                    for (QDomElement r = sec.firstChildElement("Row"); !r.isNull(); r = r.nextSiblingElement("Row"))
                        rows << r;
            for (int i = 0; i < rows.size(); ++i) {
                const Cells rc = cellsOf(rows[i]);
                std::optional<QColor> col = colour(text(rc, "GradientStopColor"));
                if (!col)
                    continue;
                col->setAlphaF(std::clamp(1.0 - num(rc, "GradientStopColorTrans", 0), 0.0, 1.0));
                const double def = rows.size() > 1 ? double(i) / (rows.size() - 1) : 0;
                prim.stops << std::pair{std::clamp(num(rc, "GradientStopPosition", def), 0.0, 1.0), *col};
            }
            prim.gradientAngle = styled(c, s, "FillGradientAngle", false).toDouble();
            if (prim.stops.size() < 2)
                prim.stops.clear();
        }

        for (QDomElement sec = s.firstChildElement("Section"); !sec.isNull(); sec = sec.nextSiblingElement("Section")) {
            if (sec.attribute("Del") == "1")
                continue;
            const QString kind = sec.attribute("N");
            if (kind == QLatin1String("Geometry") && !isPicture) {
                const Cells sc = cellsOf(sec);
                if (num(sc, "NoShow", 0) != 0)
                    continue;
                bool closed = true;
                const QPainterPath p = geometry(sec, W, H, &closed);
                if (p.isEmpty())
                    continue;
                const QPainterPath pagePath = toPage.map(p);
                if (hasFill && closed && num(sc, "NoFill", 0) == 0)
                    prim.fill.addPath(pagePath);
                if (hasLine && num(sc, "NoLine", 0) == 0)
                    prim.stroke.addPath(pagePath);
            } else if (kind == QLatin1String("Property") && topLevel) {
                // Shape data that comes filled in: keep it as the shape's metadata.
                for (QDomElement r = sec.firstChildElement("Row"); !r.isNull(); r = r.nextSiblingElement("Row")) {
                    const Cells rc = cellsOf(r);
                    QString label = text(rc, "Label").trimmed();
                    if (label.isEmpty())
                        label = r.attribute("N").trimmed();
                    const QString value = text(rc, "Value").trimmed();
                    if (!label.isEmpty() && !value.isEmpty() && value != QLatin1String("0"))
                        m_metadata.insert(label, value);
                }
            } else if (kind == QLatin1String("Connection") && topLevel) {
                for (QDomElement r = sec.firstChildElement("Row"); !r.isNull(); r = r.nextSiblingElement("Row")) {
                    const Cells rc = cellsOf(r);
                    m_ports << toPage.map(QPointF(num(rc, "X", 0), num(rc, "Y", 0)));
                }
            }
        }
        if (!prim.fill.isEmpty() || !prim.stroke.isEmpty())
            m_prims << prim;

        const QDomElement foreign = s.firstChildElement("ForeignData");
        if (!foreign.isNull())
            picture(foreign, c, W, H, toPage);

        const QDomElement kids = s.firstChildElement("Shapes");
        for (QDomElement k = kids.firstChildElement("Shape"); !k.isNull(); k = k.nextSiblingElement("Shape"))
            shape(k, toPage, false, depth + 1);
    }

    void picture(const QDomElement &foreign, const Cells &c, double W, double H, const QTransform &toPage)
    {
        const QString type = foreign.attribute("ForeignType");
        // Pictures of a shape merged with its master carry their package path already.
        const QDomElement relEl = foreign.firstChildElement("Rel");
        const QString part = relEl.hasAttribute("ndPart") ? relEl.attribute("ndPart") : m_rels.value(relEl.attribute("r:id"));
        const QByteArray bytes = m_zip.read(part);
        // Every use of a picture is copied into the drawing: many shapes may not
        // blow up one picture into gigabytes.
        m_pictureWork += bytes.size();
        if (m_pictureWork > 1024ll * 1024 * 1024) {
            ++m_skippedPictures;
            return;
        }
        const double ox = num(c, "ImgOffsetX", 0), oy = num(c, "ImgOffsetY", 0);
        const double iw = num(c, "ImgWidth", W), ih = num(c, "ImgHeight", H);
        if (metafile::detect(bytes) != metafile::Kind::None) {
            // Vectors: the picture's unit square onto its place in the shape.
            m_picOrder << int(m_prims.size());
            m_pics << Pic{QImage(), QTransform(iw, 0, 0, -ih, ox, oy + ih) * toPage, bytes};
            return;
        }
        QImage img;
        if (type != QLatin1String("EnhMetaFile") && type != QLatin1String("MetaFile"))
            img = bytes.startsWith("BM") ? metafile::bmpImage(bytes) : QImage::fromData(bytes);
        if (img.isNull()) {
            ++m_skippedPictures;
            return;
        }
        m_pictureWork += qint64(img.width()) * img.height() / 2;
        const QTransform pixToLocal(iw / img.width(), 0, 0, -ih / img.height(), ox, oy + ih);
        m_picOrder << int(m_prims.size());
        m_pics << Pic{img, pixToLocal * toPage, {}};
    }

    // --- geometry rows ------------------------------------------------------------

    static void arcThrough(QPainterPath &path, QPointF p0, QPointF q, QPointF p1, const QTransform &toCircle = {})
    {
        const QTransform back = toCircle.inverted();
        const QPointF a = toCircle.map(p0), b = toCircle.map(q), c = toCircle.map(p1);
        const double d = 2 * (a.x() * (b.y() - c.y()) + b.x() * (c.y() - a.y()) + c.x() * (a.y() - b.y()));
        if (std::abs(d) < 1e-12) {
            path.lineTo(p1);
            return;
        }
        const double a2 = a.x() * a.x() + a.y() * a.y(), b2 = b.x() * b.x() + b.y() * b.y(), c2 = c.x() * c.x() + c.y() * c.y();
        const QPointF ctr((a2 * (b.y() - c.y()) + b2 * (c.y() - a.y()) + c2 * (a.y() - b.y())) / d,
                          (a2 * (c.x() - b.x()) + b2 * (a.x() - c.x()) + c2 * (b.x() - a.x())) / d);
        const double r = std::hypot(a.x() - ctr.x(), a.y() - ctr.y());
        auto ang = [&ctr](QPointF p) { return std::atan2(p.y() - ctr.y(), p.x() - ctr.x()); };
        auto norm = [](double x) {
            x = std::fmod(x, 2 * M_PI);
            return x < 0 ? x + 2 * M_PI : x;
        };
        const double a0 = ang(a);
        const double ccw = norm(ang(c) - a0), viaQ = norm(ang(b) - a0);
        const double sweep = viaQ <= ccw ? ccw : ccw - 2 * M_PI;
        const int n = std::max(1, int(std::ceil(std::abs(sweep) / (M_PI / 2) - 1e-9)));
        const double step = sweep / n, k = 4.0 / 3.0 * std::tan(step / 4);
        for (int i = 0; i < n; ++i) {
            const double t1 = a0 + i * step, t2 = t1 + step;
            const QPointF q1 = ctr + r * QPointF(std::cos(t1), std::sin(t1));
            const QPointF q2 = ctr + r * QPointF(std::cos(t2), std::sin(t2));
            const QPointF c1 = q1 + k * r * QPointF(-std::sin(t1), std::cos(t1));
            const QPointF c2 = q2 - k * r * QPointF(-std::sin(t2), std::cos(t2));
            path.cubicTo(back.map(c1), back.map(c2), i == n - 1 ? p1 : back.map(q2));
        }
    }

    static void ellipticalArc(QPainterPath &path, QPointF p0, QPointF q, QPointF p1, double angle, double ratio)
    {
        if (ratio <= 1e-9) {
            path.lineTo(p1);
            return;
        }
        QTransform toCircle;   // rotate the major axis onto x, then squash it to the minor radius
        toCircle.scale(1 / ratio, 1);
        toCircle.rotateRadians(-angle);
        arcThrough(path, p0, q, p1, toCircle);
    }

    // Comma-separated arguments of NURBS(...) or POLYLINE(...).
    static QList<double> args(const QString &formula)
    {
        QList<double> out;
        const int open = int(formula.indexOf('(')), close = int(formula.lastIndexOf(')'));
        if (open < 0 || close <= open)
            return out;
        for (const QString &part : formula.mid(open + 1, close - open - 1).split(',')) {
            bool ok = false;
            const double v = part.trimmed().toDouble(&ok);
            out << (ok ? v : 0);
        }
        return out;
    }

    static void nurbs(QPainterPath &path, QPointF end, double lastKnot, double lastWeight, double firstKnot,
                      double firstWeight, const QString &e, double W, double H)
    {
        const QList<double> a = args(e);
        if (a.size() < 4) {
            path.lineTo(end);
            return;
        }
        const double knotLast = a[0];
        const int degree = int(std::clamp(std::isfinite(a[1]) ? a[1] : 1.0, 1.0, 9.0));
        const bool relX = a[2] == 0, relY = a[3] == 0;
        QList<QPointF> pts{path.currentPosition()};
        QList<double> knots{firstKnot}, weights{firstWeight};
        for (int i = 4; i + 3 < a.size(); i += 4) {
            pts << QPointF(relX ? a[i] * W : a[i], relY ? a[i + 1] * H : a[i + 1]);
            knots << a[i + 2];
            weights << a[i + 3];
        }
        pts << end;
        knots << lastKnot;
        weights << lastWeight;
        const int m = int(pts.size());
        while (knots.size() < m + degree + 1)
            knots << knotLast;
        knots = knots.mid(0, m + degree + 1);
        if (m <= degree) {
            for (int i = 1; i < m; ++i) path.lineTo(pts[i]);
            return;
        }
        const double t0 = knots[degree], t1 = knots[m];
        if (!(t1 > t0)) {
            path.lineTo(end);
            return;
        }
        const int samples = 8 * m;
        int k = degree;   // t only grows: the knot span is searched from the last one
        for (int s = 1; s <= samples; ++s) {
            const double t = s == samples ? t1 - 1e-9 * (t1 - t0) : t0 + (t1 - t0) * s / samples;
            while (k < m - 1 && t >= knots[k + 1]) ++k;
            QList<QPointF> d;
            QList<double> w;
            for (int j = 0; j <= degree; ++j) {
                const int i = k - degree + j;
                w << weights[i];
                d << pts[i] * weights[i];
            }
            for (int r = 1; r <= degree; ++r)
                for (int j = degree; j >= r; --j) {
                    const int i = k - degree + j;
                    const double den = knots[i + degree + 1 - r] - knots[i];
                    const double alpha = den == 0 ? 0 : (t - knots[i]) / den;
                    d[j] = (1 - alpha) * d[j - 1] + alpha * d[j];
                    w[j] = (1 - alpha) * w[j - 1] + alpha * w[j];
                }
            path.lineTo(w[degree] != 0 ? d[degree] / w[degree] : pts.last());
        }
        path.lineTo(end);
    }

    static QPainterPath geometry(const QDomElement &sec, double W, double H, bool *closed)
    {
        // Rows in IX order.
        QList<QDomElement> rows;
        for (QDomElement r = sec.firstChildElement("Row"); !r.isNull(); r = r.nextSiblingElement("Row"))
            if (r.attribute("Del") != "1")
                rows << r;
        std::stable_sort(rows.begin(), rows.end(), [](const QDomElement &a, const QDomElement &b) {
            return a.attribute("IX").toInt() < b.attribute("IX").toInt();
        });
        QPainterPath path;
        QPointF start;
        bool started = false;
        *closed = true;
        auto endSub = [&] {
            if (started && QLineF(path.currentPosition(), start).length() > 1e-4)
                *closed = false;
        };
        auto ensureStart = [&] {
            if (!started) {
                path.moveTo(0, 0);
                start = QPointF(0, 0);
                started = true;
            }
        };
        for (const QDomElement &r : rows) {
            const QString t = r.attribute("T");
            const Cells c = cellsOf(r);
            const double X = num(c, "X", 0), Y = num(c, "Y", 0), A = num(c, "A", 0), B = num(c, "B", 0),
                         C = num(c, "C", 0), D = num(c, "D", 0);
            if (t == "MoveTo" || t == "RelMoveTo") {
                endSub();
                const QPointF p = t == "MoveTo" ? QPointF(X, Y) : QPointF(X * W, Y * H);
                path.moveTo(p);
                start = p;
                started = true;
            } else if (t == "LineTo" || t == "RelLineTo") {
                ensureStart();
                path.lineTo(t == "LineTo" ? QPointF(X, Y) : QPointF(X * W, Y * H));
            } else if (t == "ArcTo") {
                ensureStart();
                const QPointF p0 = path.currentPosition(), p1(X, Y);
                const QLineF chord(p0, p1);
                if (std::abs(A) < 1e-9 || chord.length() < 1e-9) {
                    path.lineTo(p1);
                } else {
                    // Positive bow: drawn counter-clockwise, so it bulges to the right of the chord.
                    const QPointF dir = (p1 - p0) / chord.length();
                    const QPointF right(dir.y(), -dir.x());
                    arcThrough(path, p0, (p0 + p1) / 2 + A * right, p1);
                }
            } else if (t == "EllipticalArcTo" || t == "RelEllipticalArcTo") {
                ensureStart();
                const bool rel = t.startsWith("Rel");
                ellipticalArc(path, path.currentPosition(), rel ? QPointF(A * W, B * H) : QPointF(A, B),
                              rel ? QPointF(X * W, Y * H) : QPointF(X, Y), C, D);
            } else if (t == "Ellipse") {
                endSub();
                const QPointF ctr(X, Y), u(A - X, B - Y), v(C - X, D - Y);
                const double k = 4.0 / 3.0 * std::tan(M_PI / 8);
                auto P = [&](double a) { return ctr + u * std::cos(a) + v * std::sin(a); };
                auto Dv = [&](double a) { return -u * std::sin(a) + v * std::cos(a); };
                path.moveTo(P(0));
                for (int i = 0; i < 4; ++i) {
                    const double a1 = i * M_PI / 2, a2 = a1 + M_PI / 2;
                    path.cubicTo(P(a1) + k * Dv(a1), P(a2) - k * Dv(a2), P(a2));
                }
                path.closeSubpath();
                started = false;
            } else if (t == "RelCubBezTo") {
                ensureStart();
                path.cubicTo(QPointF(A * W, B * H), QPointF(C * W, D * H), QPointF(X * W, Y * H));
            } else if (t == "RelQuadBezTo") {
                ensureStart();
                const QPointF p0 = path.currentPosition(), cp(A * W, B * H), p1(X * W, Y * H);
                path.cubicTo(p0 + 2.0 / 3 * (cp - p0), p1 + 2.0 / 3 * (cp - p1), p1);
            } else if (t == "NURBSTo") {
                ensureStart();
                nurbs(path, QPointF(X, Y), A, B, C, D, c.value("E").attribute("V", c.value("E").attribute("F")), W, H);
            } else if (t == "PolylineTo") {
                ensureStart();
                const QList<double> a = args(c.value("A").attribute("V", c.value("A").attribute("F")));
                const bool relX = a.value(0) == 0, relY = a.value(1) == 0;
                for (int i = 2; i + 1 < a.size(); i += 2)
                    path.lineTo(relX ? a[i] * W : a[i], relY ? a[i + 1] * H : a[i + 1]);
                path.lineTo(X, Y);
            } else if (t == "SplineStart" || t == "SplineKnot") {
                ensureStart();
                path.lineTo(X, Y);
            }
            // InfiniteLine and unknown rows are ignored.
        }
        endSub();
        return path;
    }

    ZipReader &m_zip;
    QHash<QString, StyleSheet> m_styles;
    QHash<QString, QString> m_rels;
    QList<Prim> m_prims;
    QList<Pic> m_pics;
    QList<int> m_picOrder;
    QList<QPointF> m_ports;
    QVariantMap m_metadata;
    int m_skippedPictures = 0;
    qint64 m_pictureWork = 0;   // bytes of pictures used so far, in the whole file
    int m_metafiles = 0;   // ids of the metafile pictures drawn so far
};

} // namespace

VisioImportResult importVisioStencilData(const QByteArray &data)
{
    VisioImportResult res;
    ZipReader zip(data);
    if (!zip.ok()) {
        res.error = QCoreApplication::translate("VisioImport", "Not a Visio 2013+ file (.vssx). Older .vss stencils must first be saved as .vssx.");
        return res;
    }
    const QString mastersPath = QStringLiteral("visio/masters/masters.xml");
    const QDomDocument masters = parseXml(zip.read(mastersPath));
    if (masters.isNull()) {
        res.error = QCoreApplication::translate("VisioImport", "This file contains no shapes (no masters).");
        return res;
    }
    const QHash<QString, QString> rels = readRels(zip, mastersPath);
    Converter conv(zip);
    for (QDomElement m = masters.documentElement().firstChildElement("Master"); !m.isNull();
         m = m.nextSiblingElement("Master")) {
        if (m.attribute("Hidden") == "1")
            continue;
        const QString name = m.attribute("Name", m.attribute("NameU", QStringLiteral("Shape")));
        const QString part = rels.value(m.firstChildElement("Rel").attribute("r:id"));
        VisioShape shape;
        shape.name = name;
        shape.description = m.attribute("Prompt").trimmed();
        QString why;
        if (part.isEmpty()) {
            res.skipped << QStringLiteral("%1: missing master part").arg(name);
        } else if (conv.convert(part, &shape, &why)) {
            res.shapes << shape;
        } else {
            res.skipped << QStringLiteral("%1: %2").arg(name, why);
        }
    }
    if (res.shapes.isEmpty() && res.skipped.isEmpty())
        res.error = QCoreApplication::translate("VisioImport", "This file contains no shapes.");
    return res;
}

VisioImportResult importVisioStencil(const QString &path)
{
    if (QFileInfo(path).suffix().compare(QLatin1String("vss"), Qt::CaseInsensitive) == 0) {
#ifdef NETD_HAVE_LIBVISIO
        return importVisioBinaryStencil(path);
#else
        VisioImportResult r;
        r.error = QCoreApplication::translate("VisioImport", "Not a Visio 2013+ file (.vssx). Older .vss stencils must first be saved as .vssx.");
        return r;
#endif
    }
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        VisioImportResult r;
        r.error = f.errorString();
        return r;
    }
    return importVisioStencilData(f.readAll());
}

// --- Visio drawings (.vsdx) ---------------------------------------------------------
//
//   visio/pages/pages.xml            the pages (size, background page, layers)
//   visio/pages/pageN.xml            shapes of a page, and the Connects that glue
//                                    connectors to shapes
// A page shape that comes from a master only stores what it changes: it is merged
// with the master's shape first, cell by cell and row by row.

namespace {

QString textOf(const QDomElement &s)
{
    const QDomElement t = s.firstChildElement("Text");
    return t.isNull() ? QString() : t.text().replace(QChar(0x2028), '\n').trimmed();
}

// Writes the package path of every picture into its Rel, so a merged shape can
// find pictures of the master and of the page alike.
void markPictures(QDomElement e, const QHash<QString, QString> &rels)
{
    const QDomNodeList list = e.elementsByTagName("Rel");
    for (int i = 0; i < list.size(); ++i) {
        QDomElement r = list.at(i).toElement();
        if (!r.hasAttribute("ndPart") && r.parentNode().nodeName() == QLatin1String("ForeignData"))
            r.setAttribute("ndPart", rels.value(r.attribute("r:id")));
    }
}

QDomElement childWith(const QDomElement &parent, const QString &tag, const QString &attr, const QString &value)
{
    for (QDomElement c = parent.firstChildElement(tag); !c.isNull(); c = c.nextSiblingElement(tag))
        if (c.attribute(attr) == value)
            return c;
    return {};
}

void mergeCells(QDomElement target, const QDomElement &from, QDomDocument &doc)
{
    for (QDomElement c = from.firstChildElement("Cell"); !c.isNull(); c = c.nextSiblingElement("Cell")) {
        const QDomElement old = childWith(target, "Cell", "N", c.attribute("N"));
        const QDomNode copy = doc.importNode(c, true);
        if (old.isNull())
            target.appendChild(copy);
        else
            target.replaceChild(copy, old);
    }
}

qint64 countElements(const QDomElement &e)
{
    qint64 n = 0;
    QList<QDomElement> todo{e};
    while (!todo.isEmpty()) {
        const QDomElement x = todo.takeLast();
        if (x.isNull())
            continue;
        ++n;
        for (QDomElement c = x.firstChildElement(); !c.isNull(); c = c.nextSiblingElement())
            todo << c;
    }
    return n;
}

// `inst` (a page shape) over a copy of `base` (its master shape), in `doc`.
QDomElement mergeShape(const QDomElement &base, const QDomElement &inst, QDomDocument &doc,
                       const std::function<QDomElement(const QString &)> &masterShape, int depth = 0)
{
    if (depth > 64)   // nested deeper than any real drawing: keep the shape as it is
        return doc.importNode(inst, false).toElement();
    QDomElement out = base.isNull() ? doc.importNode(inst, true).toElement() : doc.importNode(base, true).toElement();
    if (base.isNull())
        return out;
    const QDomNamedNodeMap attrs = inst.attributes();
    for (int i = 0; i < attrs.size(); ++i)
        out.setAttribute(attrs.item(i).nodeName(), attrs.item(i).nodeValue());
    mergeCells(out, inst, doc);
    for (QDomElement c = inst.firstChildElement(); !c.isNull(); c = c.nextSiblingElement()) {
        const QString tag = c.tagName();
        if (tag == QLatin1String("Cell"))
            continue;
        if (tag == QLatin1String("Section")) {
            QDomElement sec;
            for (QDomElement o = out.firstChildElement("Section"); !o.isNull(); o = o.nextSiblingElement("Section"))
                if (o.attribute("N") == c.attribute("N") && o.attribute("IX") == c.attribute("IX"))
                    sec = o;
            if (sec.isNull()) {
                out.appendChild(doc.importNode(c, true));
                continue;
            }
            if (c.attribute("Del") == "1") {
                out.removeChild(sec);
                continue;
            }
            mergeCells(sec, c, doc);
            for (QDomElement r = c.firstChildElement("Row"); !r.isNull(); r = r.nextSiblingElement("Row")) {
                const bool byName = r.hasAttribute("N");
                QDomElement old = childWith(sec, "Row", byName ? "N" : "IX", r.attribute(byName ? "N" : "IX"));
                if (old.isNull()) {
                    sec.appendChild(doc.importNode(r, true));
                } else if (r.attribute("Del") == "1") {
                    sec.removeChild(old);
                } else {
                    if (r.hasAttribute("T"))
                        old.setAttribute("T", r.attribute("T"));
                    mergeCells(old, r, doc);
                }
            }
        } else if (tag == QLatin1String("Shapes")) {
            QDomElement kids = out.firstChildElement("Shapes");
            if (kids.isNull())
                kids = out.appendChild(doc.createElement("Shapes")).toElement();
            for (QDomElement k = c.firstChildElement("Shape"); !k.isNull(); k = k.nextSiblingElement("Shape")) {
                const QDomElement old = k.hasAttribute("MasterShape") ? childWith(kids, "Shape", "ID", k.attribute("MasterShape"))
                                                                       : QDomElement();
                if (!old.isNull()) {
                    // The master's copy is already in `doc`: merge into a fresh copy of it.
                    const QDomElement merged = mergeShape(old, k, doc, masterShape, depth + 1);
                    kids.replaceChild(merged, old);
                } else if (k.hasAttribute("Master")) {
                    kids.appendChild(mergeShape(masterShape(k.attribute("Master")), k, doc, masterShape, depth + 1));
                } else {
                    kids.appendChild(doc.importNode(k, true));
                }
            }
        } else {
            const QDomElement old = out.firstChildElement(tag);
            const QDomNode copy = doc.importNode(c, true);
            if (old.isNull())
                out.appendChild(copy);
            else
                out.replaceChild(copy, old);
        }
    }
    return out;
}

QString userCell(const QDomElement &s, const QString &row)
{
    for (QDomElement sec = s.firstChildElement("Section"); !sec.isNull(); sec = sec.nextSiblingElement("Section"))
        if (sec.attribute("N") == QLatin1String("User")) {
            const QDomElement r = childWith(sec, "Row", "N", row);
            if (!r.isNull())
                return text(cellsOf(r), "Value").remove('"');
        }
    return {};
}

// Shape data rows: (label, value) with a value.
QList<std::pair<QString, QString>> shapeData(const QDomElement &s)
{
    QList<std::pair<QString, QString>> out;
    for (QDomElement sec = s.firstChildElement("Section"); !sec.isNull(); sec = sec.nextSiblingElement("Section"))
        if (sec.attribute("N") == QLatin1String("Property"))
            for (QDomElement r = sec.firstChildElement("Row"); !r.isNull(); r = r.nextSiblingElement("Row")) {
                if (r.attribute("Del") == "1")
                    continue;
                const Cells rc = cellsOf(r);
                QString label = text(rc, "Label").trimmed();
                if (label.isEmpty())
                    label = r.attribute("N").trimmed();
                const QString value = text(rc, "Value").trimmed();
                if (!label.isEmpty() && !value.isEmpty())
                    out << std::pair{label, value};
            }
    return out;
}

// Shape data onto NetDraft's fields: its own keys (from NetDraft's Visio export),
// the usual Visio network shape data, interfaces, links and notes.
void applyShapeData(const QList<std::pair<QString, QString>> &data, QVariantMap &props, QList<Note> *notes)
{
    static const QHash<QString, QString> known{
        {"hostname", "hostname"}, {"host name", "hostname"}, {"network name", "hostname"}, {"nome host", "hostname"},
        {"vendor", "vendor"}, {"manufacturer", "vendor"}, {"produttore", "vendor"},
        {"model", "model"}, {"product number", "model"}, {"part number", "model"}, {"modello", "model"},
        {"mgmtip", "mgmtIp"}, {"ip address", "mgmtIp"}, {"management ip", "mgmtIp"}, {"indirizzo ip", "mgmtIp"},
        {"speed", "speed"}, {"vlan", "vlan"}, {"fromif", "fromIf"}, {"toif", "toIf"}};
    QList<Interface> ifs = interfacesOf(props);
    QList<Attachment> links = attachmentsOf(props);
    for (const auto &[label, value] : data) {
        const QString key = label.toLower();
        if (key.startsWith(QLatin1String("interface ")) && label.size() > 10) {
            Interface i;
            i.name = label.mid(10).trimmed();
            QStringList words = value.split(' ', Qt::SkipEmptyParts);
            if (!words.isEmpty() && words.first().contains('.') && words.first().at(0).isDigit())
                i.ip = words.takeFirst();
            if (words.size() >= 2 && words.first() == QLatin1String("VLAN")) {
                words.takeFirst();
                i.vlan = words.takeFirst();
            }
            i.description = words.join(' ');
            ifs << i;
        } else if (key.startsWith(QLatin1String("link ")) && value.contains(QLatin1String("://"))) {
            links << Attachment{label.mid(5).trimmed(), value, {}, {}};
        } else if (key.startsWith(QLatin1String("note ")) && notes) {
            *notes << Note{label.mid(5).trimmed(), value};
        } else if (known.contains(key)) {
            props.insert(known.value(key), value);
        } else {
            props.insert(label, value);
        }
    }
    if (!ifs.isEmpty())
        setInterfaces(props, ifs);
    if (!links.isEmpty())
        setAttachments(props, links);
}

} // namespace

VisioDrawingResult importVisioDrawing(const QByteArray &data, const QString &name)
{
    VisioDrawingResult res;
    ZipReader zip(data);
    const QString pagesPath = QStringLiteral("visio/pages/pages.xml");
    const QDomDocument pagesDoc = zip.ok() ? parseXml(zip.read(pagesPath)) : QDomDocument();
    if (pagesDoc.isNull()) {
        res.error = QCoreApplication::translate("VisioImport", "Not a Visio 2013+ drawing (.vsdx).");
        return res;
    }
    constexpr double kPx = 96;   // scene units per inch
    Converter conv(zip);

    // Masters: id → top shape, read once.
    const QString mastersPath = QStringLiteral("visio/masters/masters.xml");
    const QDomDocument mastersDoc = parseXml(zip.read(mastersPath));
    const QHash<QString, QString> masterRels = readRels(zip, mastersPath);
    QHash<QString, QDomDocument> masterParts;
    QHash<QString, QString> masterName;
    QHash<QString, QString> masterPart;
    for (QDomElement m = mastersDoc.documentElement().firstChildElement("Master"); !m.isNull();
         m = m.nextSiblingElement("Master")) {
        masterName.insert(m.attribute("ID"), m.attribute("Name", m.attribute("NameU")).section('.', 0, 0));
        masterPart.insert(m.attribute("ID"), masterRels.value(m.firstChildElement("Rel").attribute("r:id")));
    }
    // Every page shape gets a copy of its master: a small file can ask for a huge
    // number of copies of a big master. Past the limits shapes stay without it.
    QHash<QString, qint64> masterSize;
    qint64 copied = 0, copiedOnPage = 0;
    bool tooMany = false;
    auto masterShape = [&](const QString &id) -> QDomElement {
        const QString part = masterPart.value(id);
        if (part.isEmpty())
            return {};
        if (!masterParts.contains(id)) {
            QDomDocument d = parseXml(zip.read(part));
            if (!d.isNull())
                markPictures(d.documentElement(), readRels(zip, part));
            masterParts.insert(id, d);
        }
        const QDomElement top = masterParts[id].documentElement().firstChildElement("Shapes").firstChildElement("Shape");
        if (!masterSize.contains(id))
            masterSize.insert(id, countElements(top));
        const qint64 size = masterSize.value(id);
        if (copied + size > 12'000'000 || copiedOnPage + size > 4'000'000) {
            tooMany = true;
            return {};
        }
        copied += size;
        copiedOnPage += size;
        return top;
    };

    const QHash<QString, QString> pageRels = readRels(zip, pagesPath);
    const QString libId = QStringLiteral("visio-drawing");
    QHash<QByteArray, QString> stencilOfSvg;
    QHash<QString, QString> pageIdOf;     // Visio page id → NetDraft page id
    QList<std::pair<int, QString>> backPages;

    for (QDomElement pg = pagesDoc.documentElement().firstChildElement("Page"); !pg.isNull();
         pg = pg.nextSiblingElement("Page")) {
        Document doc;
        doc.pageId = Document::newId();
        doc.pageName = pg.attribute("Name", pg.attribute("NameU"));
        doc.isBackground = pg.attribute("Background") == QLatin1String("1");
        pageIdOf.insert(pg.attribute("ID"), doc.pageId);
        const QString backPageAttr = pg.hasAttribute("BackPage") ? pg.attribute("BackPage") : QString();
        const QDomElement sheet = pg.firstChildElement("PageSheet");
        const Cells sc = cellsOf(sheet);
        const double pageW = num(sc, "PageWidth", 11), pageH = num(sc, "PageHeight", 8.5);
        doc.setup.landscape = pageW >= pageH;
        // Layers of the page.
        QStringList layerIds;
        for (QDomElement sec = sheet.firstChildElement("Section"); !sec.isNull(); sec = sec.nextSiblingElement("Section"))
            if (sec.attribute("N") == QLatin1String("Layer"))
                for (QDomElement r = sec.firstChildElement("Row"); !r.isNull(); r = r.nextSiblingElement("Row")) {
                    const Cells rc = cellsOf(r);
                    Layer l;
                    l.id = Document::newId();
                    l.name = text(rc, "Name");
                    l.visible = num(rc, "Visible", 1) != 0;
                    l.printable = num(rc, "Print", 1) != 0;
                    l.locked = num(rc, "Lock", 0) != 0;
                    doc.layers << l;
                    layerIds << l.id;
                }

        const QString part = pageRels.value(pg.firstChildElement("Rel").attribute("r:id"));
        const QDomDocument pageDoc = parseXml(zip.read(part));
        if (pageDoc.isNull()) {
            res.warnings << QCoreApplication::translate("VisioImport", "Page \"%1\" could not be read.").arg(doc.pageName);
            continue;
        }
        const QHash<QString, QString> rels = readRels(zip, part);
        QDomDocument scratch;
        copiedOnPage = 0;
        auto toScene = [&](const QPointF &p) { return QPointF(p.x() * kPx, (pageH - p.y()) * kPx); };
        auto sceneRect = [&](const QRectF &r) { return QRectF(toScene(r.topLeft()), toScene(r.bottomRight())).normalized(); };

        QHash<QString, QString> nodeOfShape;          // Visio shape id (any depth) → node id
        QHash<QString, QList<QPointF>> portsOfNode;
        struct Connector { QDomElement el; QString id; };
        QList<Connector> connectors;
        qreal z = 0;

        const QDomElement shapes = pageDoc.documentElement().firstChildElement("Shapes");
        for (QDomElement raw = shapes.firstChildElement("Shape"); !raw.isNull(); raw = raw.nextSiblingElement("Shape")) {
            QDomElement inst = scratch.importNode(raw, true).toElement();
            markPictures(inst, rels);
            const QDomElement el = mergeShape(raw.hasAttribute("Master") ? masterShape(raw.attribute("Master")) : QDomElement(),
                                              inst, scratch, masterShape);
            const Cells c = cellsOf(el);
            const QString label = textOf(el);
            QString layer;
            const int li = text(c, "LayerMember").section(';', 0, 0).toInt(nullptr);
            if (!text(c, "LayerMember").isEmpty() && li >= 0 && li < layerIds.size())
                layer = layerIds[li];

            const bool oneD = num(c, "OneD", 0) != 0 || (int(num(c, "ObjType", 0)) & 2);
            if (oneD) {
                connectors << Connector{el, raw.attribute("ID")};
                continue;
            }
            // Text boxes, containers and callouts that NetDraft exported.
            const QString kind = userCell(el, "netdraftKind");
            if (kind == QLatin1String("shape") || kind == QLatin1String("path")) {
                Document one;
                QJsonObject page;
                page.insert("annotations", QJsonArray{QJsonDocument::fromJson(QByteArray::fromBase64(userCell(el, "netdraftDrawing").toLatin1())).object()});
                one = Document::pageFromJson(page);
                if (!one.annotations.isEmpty()) {
                    Annotation a = one.annotations.first();
                    a.id = Document::newId();
                    a.text = label;
                    // Where Visio has it now (it may have been moved there).
                    const QRectF at = sceneRect(Converter::pageRect(el));
                    a.rect.moveCenter(at.center());
                    a.layer = layer;
                    a.z = a.z < 0 ? a.z : ++z;
                    doc.annotations << a;
                    continue;
                }
            }
            if (!kind.isEmpty() && kind != QLatin1String("container")) {
                Annotation a = makeAnnotation(kind == QLatin1String("callout") ? kind : QStringLiteral("text"));
                a.id = Document::newId();
                a.rect = sceneRect(Converter::pageRect(el));
                a.text = label;
                if (std::optional<QColor> fill = colour(text(c, "FillForegnd")); fill && num(c, "FillPattern", 1) != 0)
                    a.style.fill = fill->name();
                a.layer = layer;
                a.z = ++z;
                doc.annotations << a;
                continue;
            }
            if (kind == QLatin1String("container")
                || userCell(el, "msvStructureType").compare(QLatin1String("Container"), Qt::CaseInsensitive) == 0) {
                Annotation a = makeAnnotation(QStringLiteral("container"));
                a.id = Document::newId();
                a.rect = sceneRect(Converter::pageRect(el));
                a.text = label;
                if (a.text.isEmpty())   // the heading is a sub-shape
                    for (QDomElement k = el.firstChildElement("Shapes").firstChildElement("Shape"); !k.isNull() && a.text.isEmpty();
                         k = k.nextSiblingElement("Shape"))
                        a.text = textOf(k);
                a.layer = layer;
                a.z = ++z;
                doc.annotations << a;
                continue;
            }
            // A NetDraft shape this computer knows: back to the original shape.
            if (const Stencil *known = StencilLibrary::instance().find(userCell(el, "netdraftStencil"))) {
                Node n;
                n.id = Document::newId();
                n.stencilId = known->fullId;
                n.label = label;
                const double W = num(c, "Width", 0) * kPx, H = num(c, "Height", 0) * kPx;
                const QPointF centre = toScene(QPointF(num(c, "PinX", 0), num(c, "PinY", 0)))
                                       + QPointF((W / 2 - num(c, "LocPinX", W / 2 / kPx) * kPx),
                                                 -(H / 2 - num(c, "LocPinY", H / 2 / kPx) * kPx));
                n.size = QSizeF(W, H);
                n.pos = centre - QPointF(W / 2, H / 2);
                n.rotation = -qRadiansToDegrees(num(c, "Angle", 0));
                n.flipH = num(c, "FlipX", 0) != 0;
                n.flipV = num(c, "FlipY", 0) != 0;
                n.layer = layer;
                n.z = ++z;
                applyShapeData(shapeData(el), n.properties, &n.notes);
                doc.nodes << n;
                portsOfNode.insert(n.id, known->ports);
                nodeOfShape.insert(raw.attribute("ID"), n.id);
                continue;
            }
            VisioShape vs;
            QString why;
            QRectF box;
            if (!conv.convertElement(el, part, &vs, &why, &box)) {
                if (!label.isEmpty()) {
                    Annotation a = makeAnnotation(QStringLiteral("text"));
                    a.id = Document::newId();
                    a.rect = sceneRect(Converter::pageRect(el));
                    if (a.rect.width() < 20 || a.rect.height() < 12)
                        a.rect.setSize(a.rect.size().expandedTo(QSizeF(120, 30)));
                    a.text = label;
                    a.layer = layer;
                    a.z = ++z;
                    doc.annotations << a;
                } else if (conv.skippedPictures()) {
                    res.warnings << QCoreApplication::translate("VisioImport", "%1: picture NetDraft cannot draw (damaged, or EMF+ only)")
                                        .arg(masterName.value(raw.attribute("Master"), raw.attribute("NameU")));
                }
                continue;
            }
            // One stencil per distinct look, carried in the drawing.
            const QByteArray key = vs.svg + QByteArray::number(vs.ports.size());
            QString stencilId = stencilOfSvg.value(key);
            if (stencilId.isEmpty()) {
                stencilId = libId + QStringLiteral("/s%1").arg(stencilOfSvg.size() + 1);
                stencilOfSvg.insert(key, stencilId);
                QJsonArray ports;
                for (const QPointF &p : std::as_const(vs.ports))
                    ports.append(QJsonArray{p.x(), p.y()});
                QString shapeName = masterName.value(raw.attribute("Master"));
                if (shapeName.isEmpty())
                    shapeName = raw.attribute("Name", raw.attribute("NameU", QStringLiteral("Shape"))).section('.', 0, 0);
                res.drawing.stencils << QJsonObject{
                    {"id", stencilId}, {"name", shapeName}, {"library", name},
                    {"size", QJsonArray{box.width() * kPx, box.height() * kPx}}, {"ports", ports},
                    {"svg", QString::fromUtf8(vs.svg)}, {"metadata", QJsonObject::fromVariantMap(vs.metadata)}};
            }
            Node n;
            n.id = Document::newId();
            n.stencilId = stencilId;
            n.label = label;
            const QRectF r = sceneRect(box);
            n.pos = r.topLeft();
            n.size = r.size();
            n.layer = layer;
            n.z = ++z;
            applyShapeData(shapeData(el), n.properties, &n.notes);
            doc.nodes << n;
            portsOfNode.insert(n.id, vs.ports);
            nodeOfShape.insert(raw.attribute("ID"), n.id);
            // Connectors may be glued to shapes inside a group.
            const QDomNodeList inner = raw.elementsByTagName("Shape");
            for (int i = 0; i < inner.size(); ++i)
                nodeOfShape.insert(inner.at(i).toElement().attribute("ID"), n.id);
        }

        // Connectors: glued at both ends → links; otherwise drawn as they are.
        QHash<QString, std::pair<QString, int>> beginOf, endOf;
        const QDomElement connects = pageDoc.documentElement().firstChildElement("Connects");
        for (QDomElement cn = connects.firstChildElement("Connect"); !cn.isNull(); cn = cn.nextSiblingElement("Connect")) {
            const QString node = nodeOfShape.value(cn.attribute("ToSheet"));
            if (node.isEmpty())
                continue;
            int port = -1;
            const QString toCell = cn.attribute("ToCell");
            if (toCell.startsWith(QLatin1String("Connections.X")))
                port = toCell.mid(13).toInt() - 1;
            else if (cn.attribute("ToPart").toInt() >= 100)
                port = cn.attribute("ToPart").toInt() - 100;
            if (port >= portsOfNode.value(node).size())
                port = -1;
            (cn.attribute("FromCell") == QLatin1String("BeginX") ? beginOf : endOf)
                .insert(cn.attribute("FromSheet"), std::pair{node, port});
        }
        for (const Connector &cr : std::as_const(connectors)) {
            const Cells c = cellsOf(cr.el);
            const auto a = beginOf.value(cr.id), b = endOf.value(cr.id);
            if (a.first.isEmpty() || b.first.isEmpty() || a.first == b.first) {
                // A free line or arrow: keep it as a drawing.
                VisioShape vs;
                QString why;
                QRectF box;
                if (conv.convertElement(cr.el, part, &vs, &why, &box)) {
                    const QString stencilId = libId + QStringLiteral("/s%1").arg(stencilOfSvg.size() + 1);
                    stencilOfSvg.insert(vs.svg + "line" + QByteArray::number(stencilOfSvg.size()), stencilId);
                    res.drawing.stencils << QJsonObject{{"id", stencilId}, {"name", QStringLiteral("Line")}, {"library", name},
                                                        {"size", QJsonArray{box.width() * kPx, box.height() * kPx}},
                                                        {"ports", QJsonArray{}}, {"svg", QString::fromUtf8(vs.svg)}};
                    Node n;
                    n.id = Document::newId();
                    n.stencilId = stencilId;
                    n.label = textOf(cr.el);
                    const QRectF r = sceneRect(box);
                    n.pos = r.topLeft();
                    n.size = r.size();
                    n.z = ++z;
                    doc.nodes << n;
                }
                continue;
            }
            Link l;
            l.id = Document::newId();
            l.fromNode = a.first;
            l.fromPort = a.second;
            l.toNode = b.first;
            l.toPort = b.second;
            l.label = textOf(cr.el);
            QList<QPointF> pts;
            for (const QPointF &p : Converter::polyline(cr.el))
                pts << toScene(p);
            bool square = true;
            for (int i = 1; i < pts.size(); ++i)
                if (std::abs(pts[i].x() - pts[i - 1].x()) > 0.5 && std::abs(pts[i].y() - pts[i - 1].y()) > 0.5)
                    square = false;
            // Right-angle connectors are routed again around the shapes, as in Visio;
            // other lines keep their bends.
            l.route = square ? QStringLiteral("orthogonal") : QStringLiteral("straight");
            if (!square && pts.size() > 2)
                l.waypoints = pts.mid(1, pts.size() - 2);
            if (std::optional<QColor> col = colour(conv.styleCell(cr.el, "LineColor", true)))
                l.style.color = col->name();
            const double weight = conv.styleCell(cr.el, "LineWeight", true).toDouble();
            if (weight > 0)
                l.style.width = std::clamp(weight * kPx, 1.0, 12.0);
            switch (conv.styleCell(cr.el, "LinePattern", true).toInt()) {
            case 2: l.style.dash = QStringLiteral("dash"); break;
            case 3: l.style.dash = QStringLiteral("dot"); break;
            case 4: l.style.dash = QStringLiteral("dashdot"); break;
            default: break;
            }
            if (conv.styleCell(cr.el, "BeginArrow", true).toInt() > 0) l.style.arrowStart = QStringLiteral("arrow");
            if (conv.styleCell(cr.el, "EndArrow", true).toInt() > 0) l.style.arrowEnd = QStringLiteral("arrow");
            const QString lm = text(c, "LayerMember").section(';', 0, 0);
            if (!lm.isEmpty() && lm.toInt() >= 0 && lm.toInt() < layerIds.size())
                l.layer = layerIds[lm.toInt()];
            applyShapeData(shapeData(cr.el), l.properties, &l.notes);
            doc.links << l;
        }
        boundGeometry(doc);
        res.drawing.pages << doc;
        if (!backPageAttr.isEmpty())
            backPages << std::pair{int(res.drawing.pages.size() - 1), backPageAttr};
    }
    if (tooMany)
        res.warnings << QCoreApplication::translate("VisioImport", "The drawing is too complex: some shapes were read without their master.");
    for (const auto &[index, visioId] : backPages)
        if (index >= 0 && index < res.drawing.pages.size())
            res.drawing.pages[index].backgroundPage = pageIdOf.value(visioId);
    if (res.drawing.pages.isEmpty())
        res.error = QCoreApplication::translate("VisioImport", "This drawing has no pages.");
    return res;
}

#ifndef NETD_HAVE_LIBVISIO
bool visioBinarySupported() { return false; }
#endif

VisioDrawingResult importVisioDrawingFile(const QString &path)
{
    if (QFileInfo(path).suffix().compare(QLatin1String("vsd"), Qt::CaseInsensitive) == 0) {
#ifdef NETD_HAVE_LIBVISIO
        return importVisioBinary(path);
#else
        VisioDrawingResult r;
        r.error = QCoreApplication::translate("VisioImport", "This NetDraft was built without support for .vsd files. "
                                                             "Save the drawing as .vsdx in Visio, then import it.");
        return r;
#endif
    }
    return importVisioDrawing(path);
}

VisioDrawingResult importVisioDrawing(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        VisioDrawingResult r;
        r.error = f.errorString();
        return r;
    }
    return importVisioDrawing(f.readAll(), QFileInfo(path).completeBaseName());
}

} // namespace netd
