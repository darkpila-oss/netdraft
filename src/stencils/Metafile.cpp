// SPDX-License-Identifier: GPL-3.0-or-later
//
// EMF and WMF player. Both formats are a list of GDI calls; this file keeps a
// GDI device context (map mode, window and viewport, world transform, pen,
// brush, font, colours, current point, path bracket, clip) and turns each call
// into QPainter drawing. Drawn on a QSvgGenerator, the picture becomes SVG.
//
// Coordinates: GDI draws in logical units, which the window/viewport mapping (and,
// in EMF, the world transform) turn into device units. The picture's frame, in
// device units, is then stretched onto the target rectangle:
//   EMF: device = the reference device of the header (pixels); frame = rclFrame.
//   WMF: there is no device, so device = the logical units of the first window
//        the file sets; frame = that window, else the placeable header's box.
// When neither says, a first pass measures what is drawn.
//
// References: [MS-EMF] and [MS-WMF], Microsoft Open Specifications.
#include "stencils/Metafile.h"

#include <QBuffer>
#include <QFont>
#include <QFontMetricsF>
#include <QImage>
#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QRegularExpression>
#include <QSvgGenerator>
#include <QtEndian>
#include <QtMath>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <functional>
#include <queue>
#include <vector>
#include <optional>

namespace netd::metafile {

namespace {

// --- reading ------------------------------------------------------------------------

// Bounds-checked little-endian reads in one record (or the whole file).
struct Bytes {
    const uchar *d = nullptr;
    qsizetype n = 0;

    bool has(qsizetype off, qsizetype len) const { return off >= 0 && len >= 0 && off <= n && len <= n - off; }
    quint8 u8(qsizetype o) const { return has(o, 1) ? d[o] : 0; }
    quint16 u16(qsizetype o) const { return has(o, 2) ? qFromLittleEndian<quint16>(d + o) : 0; }
    qint16 i16(qsizetype o) const { return qint16(u16(o)); }
    quint32 u32(qsizetype o) const { return has(o, 4) ? qFromLittleEndian<quint32>(d + o) : 0; }
    qint32 i32(qsizetype o) const { return qint32(u32(o)); }
    float f32(qsizetype o) const
    {
        const quint32 v = u32(o);
        float f;
        std::memcpy(&f, &v, 4);
        return std::isfinite(f) ? f : 0.f;
    }
    Bytes sub(qsizetype off, qsizetype len) const
    {
        if (!has(off, len))
            return {};
        return Bytes{d + off, len};
    }
    QByteArray bytes(qsizetype off, qsizetype len) const
    {
        return has(off, len) ? QByteArray(reinterpret_cast<const char *>(d + off), len) : QByteArray();
    }
};

QColor colorRef(quint32 v) { return QColor(int(v & 0xff), int((v >> 8) & 0xff), int((v >> 16) & 0xff)); }

constexpr quint32 kPlaceableKey = 0x9AC6CDD7;
constexpr int kMaxClip = 10000;   // path elements; drawings have a few dozen

// Windows-1252, the code page of almost every ANSI string in these files.
QString ansi(const QByteArray &b)
{
    static const char16_t high[32] = {0x20AC, 0xFFFD, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021,
                                      0x02C6, 0x2030, 0x0160, 0x2039, 0x0152, 0xFFFD, 0x017D, 0xFFFD,
                                      0xFFFD, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014,
                                      0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0xFFFD, 0x017E, 0x0178};
    QString s;
    s.reserve(b.size());
    for (const char ch : b) {
        const uchar c = uchar(ch);
        if (c == 0)
            break;
        s += (c >= 0x80 && c < 0xA0) ? QChar(high[c - 0x80]) : QChar(c);
    }
    return s;
}

// A DIB (BITMAPINFO + bits) as an image. `bmiSize` includes the colour table;
// 0 = work it out from the header.
enum class Alpha { Drop, Straight, Premultiplied };

QImage dibImage(const Bytes &bmi, qsizetype bmiSize, const Bytes &bits, Alpha alpha = Alpha::Drop)
{
    const quint32 hdr = bmi.u32(0);
    if (hdr < 12 || !bmi.has(0, hdr))
        return {};
    qint32 w, h;
    quint16 bpp;
    quint32 compression = 0, clrUsed = 0;
    if (hdr == 12) {   // BITMAPCOREHEADER
        w = bmi.u16(4);
        h = bmi.i16(6);
        bpp = bmi.u16(10);
    } else {
        w = bmi.i32(4);
        h = bmi.i32(8);
        bpp = bmi.u16(14);
        compression = bmi.u32(16);
        clrUsed = bmi.u32(32);
    }
    // 64-bit: std::abs(INT32_MIN) overflows. The pixel ceiling keeps a few KB of
    // RLE from asking for gigabytes of image.
    const qint64 absH = std::abs(qint64(h));
    if (w <= 0 || h == 0 || w > 20000 || absH > 20000 || qint64(w) * absH > 40'000'000)
        return {};
    // JPEG or PNG inside the DIB.
    if (compression == 4 || compression == 5)
        return QImage::fromData(QByteArray(reinterpret_cast<const char *>(bits.d), bits.n));
    if (bmiSize <= 0) {
        qsizetype colours = clrUsed ? clrUsed : (bpp <= 8 ? (1 << bpp) : 0);
        bmiSize = hdr + colours * (hdr == 12 ? 3 : 4);
        if (compression == 3 && hdr == 40)   // BI_BITFIELDS: three masks
            bmiSize += 12;
    }
    bmiSize = std::min(bmiSize, bmi.n);
    // 32-bit pixels with alpha (AlphaBlend): Qt's BMP reader would drop it.
    if (alpha != Alpha::Drop && bpp == 32 && compression == 0) {
        const qsizetype stride = qsizetype(w) * 4, rows = absH;
        if (!bits.has(0, stride * rows))
            return {};
        QImage img(w, int(rows), alpha == Alpha::Straight ? QImage::Format_ARGB32 : QImage::Format_ARGB32_Premultiplied);
        if (img.isNull())   // no memory for it
            return {};
        for (qsizetype y = 0; y < rows; ++y)
            std::memcpy(img.scanLine(int(h > 0 ? rows - 1 - y : y)), bits.d + y * stride, size_t(stride));
        return img;
    }
    // Otherwise a .bmp file in memory, for Qt's reader (all depths, RLE, bitfields).
    QByteArray file;
    file.reserve(14 + bmiSize + bits.n);
    file += "BM";
    auto put32 = [&file](quint32 v) {
        char b[4];
        qToLittleEndian(v, b);
        file.append(b, 4);
    };
    put32(quint32(14 + bmiSize + bits.n));
    put32(0);
    put32(quint32(14 + bmiSize));
    file.append(reinterpret_cast<const char *>(bmi.d), bmiSize);
    file.append(reinterpret_cast<const char *>(bits.d), bits.n);
    QImage img = QImage::fromData(file, "BMP");
    if (!img.isNull() && img.format() == QImage::Format_Indexed8 && img.colorCount() == 0)
        img = {};
    return img;
}

// A packed DIB (header, colour table, bits in one block), as WMF stores them.
QImage packedDib(const Bytes &bmi)
{
    const quint32 hdr = bmi.u32(0);
    if (hdr < 12)
        return {};
    const quint16 bpp = hdr == 12 ? bmi.u16(10) : bmi.u16(14);
    const quint32 used = hdr == 12 ? 0 : bmi.u32(32);
    const quint32 comp = hdr == 12 ? 0 : bmi.u32(16);
    qsizetype head = hdr + qsizetype(used ? used : (bpp <= 8 ? (1u << bpp) : 0)) * (hdr == 12 ? 3 : 4);
    if (comp == 3 && hdr == 40)
        head += 12;
    return dibImage(bmi, head, bmi.sub(head, bmi.n - head));
}

QColor averageColour(const QImage &img)
{
    if (img.isNull())
        return QColor(Qt::gray);
    const QImage small = img.convertToFormat(QImage::Format_ARGB32).scaled(1, 1, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    return small.isNull() ? QColor(Qt::gray) : small.pixelColor(0, 0);
}

// --- device context -----------------------------------------------------------------

struct Pen {
    bool none = false;
    QColor color = Qt::black;
    double width = 0;                 // logical units; 0 = one device pixel
    bool cosmetic = true;             // width in device pixels (cosmetic pens)
    Qt::PenStyle style = Qt::SolidLine;
    Qt::PenCapStyle cap = Qt::RoundCap;
    Qt::PenJoinStyle join = Qt::RoundJoin;
    QList<qreal> dashes;
};

struct Brush {
    bool none = false;
    QColor color = Qt::white;
    int hatch = -1;                   // HS_* when hatched
};

struct Font {
    QString family = QStringLiteral("Arial");
    double height = 0;                // logical; < 0 = character height, > 0 = cell height
    double width = 0;
    double escapement = 0;            // tenths of a degree, counterclockwise
    int weight = 400;
    bool italic = false, underline = false, strikeOut = false;
    int charset = 0;
};

struct Object {
    enum Type { Free, PenObj, BrushObj, FontObj, Other } type = Free;
    Pen pen;
    Brush brush;
    Font font;
};

struct DC {
    int mapMode = 1;                  // MM_TEXT
    QPointF winOrg, vpOrg;
    QSizeF winExt{1, 1}, vpExt{1, 1};
    QTransform world;                 // EMF world → page
    Pen pen;
    Brush brush;
    Font font;
    QColor textColor = Qt::black, bkColor = Qt::white;
    bool bkOpaque = true;
    quint32 textAlign = 0;
    Qt::FillRule fillRule = Qt::OddEvenFill;
    QPointF cur;
    bool arcClockwise = false;
    int rop2 = 13;                    // R2_COPYPEN
    bool clipped = false;
    QPainterPath clip;                // target coordinates
};

class Player {
public:
    Player(QPainter *painter, Kind kind) : m_p(painter), m_kind(kind)
    {
        if (m_p)
            m_base = m_p->transform();
    }

    // Measuring pass: record the bounds (device units) instead of drawing.
    void setMeasuring(bool on) { m_measure = on; }
    QRectF measured() const { return m_bounds; }
    int drawn() const { return m_drawn; }

    // Device units → target.
    void setFrame(const QRectF &frame, const QRectF &target)
    {
        const double sx = frame.width() != 0 ? target.width() / frame.width() : 1;
        const double sy = frame.height() != 0 ? target.height() / frame.height() : 1;
        m_toTarget = QTransform(sx, 0, 0, sy, target.left() - frame.left() * sx, target.top() - frame.top() * sy);
    }
    void setHairline(double deviceUnits) { m_hairline = deviceUnits; }
    void setDevice(double pxPerMmX, double pxPerMmY) { m_pxPerMm = QPointF(pxPerMmX, pxPerMmY); }
    // WMF: device = logical units of the first window.
    void setWmfDevice(const QPointF &org, const QSizeF &ext)
    {
        m_wmfOrg = org;
        m_wmfExt = ext;
    }

    void playEmf(const Bytes &file);
    void playWmf(const Bytes &file, qsizetype start);

private:
    // ---- mapping ----
    QTransform pageToDevice() const
    {
        const DC &dc = m_dc;
        double sx = 1, sy = 1;
        switch (dc.mapMode) {
        case 2: sx = 0.1 * m_pxPerMm.x(); sy = -0.1 * m_pxPerMm.y(); break;       // LOMETRIC
        case 3: sx = 0.01 * m_pxPerMm.x(); sy = -0.01 * m_pxPerMm.y(); break;     // HIMETRIC
        case 4: sx = 0.254 * m_pxPerMm.x(); sy = -0.254 * m_pxPerMm.y(); break;   // LOENGLISH
        case 5: sx = 0.0254 * m_pxPerMm.x(); sy = -0.0254 * m_pxPerMm.y(); break; // HIENGLISH
        case 6: sx = 25.4 / 1440 * m_pxPerMm.x(); sy = -25.4 / 1440 * m_pxPerMm.y(); break; // TWIPS
        case 7:
        case 8: {
            // WMF: the device is the first window, so the viewport is too.
            const QSizeF vp = m_kind == Kind::Wmf ? m_wmfExt : dc.vpExt;
            sx = dc.winExt.width() != 0 ? vp.width() / dc.winExt.width() : 1;
            sy = dc.winExt.height() != 0 ? vp.height() / dc.winExt.height() : 1;
            if (dc.mapMode == 7) {   // isotropic: same scale on both axes
                const double s = std::min(std::abs(sx), std::abs(sy));
                sx = std::copysign(s, sx);
                sy = std::copysign(s, sy);
            }
            break;
        }
        default: break;
        }
        const QPointF vpOrg = m_kind == Kind::Wmf ? m_wmfOrg : dc.vpOrg;
        return QTransform(sx, 0, 0, sy, vpOrg.x() - dc.winOrg.x() * sx, vpOrg.y() - dc.winOrg.y() * sy);
    }
    QTransform toDevice() const { return m_dc.world * pageToDevice(); }
    QTransform toTarget() const { return toDevice() * m_toTarget; }

    // ---- painting ----
    bool visible() const { return m_dc.rop2 != 11; }   // R2_NOP draws nothing

    QPen qpen(const Pen &pn) const
    {
        if (pn.none || pn.style == Qt::NoPen)
            return Qt::NoPen;
        double w = pn.width;
        const QTransform d = toDevice();
        const double scale = std::sqrt(std::abs(d.determinant()));
        if (pn.cosmetic || w <= 0)
            w = (pn.cosmetic && w > 1 ? w : 1) * m_hairline / (scale > 0 ? scale : 1);
        QColor c = pn.color;
        if (m_dc.rop2 == 1) c = Qt::black;
        else if (m_dc.rop2 == 16) c = Qt::white;
        QPen out(c, w, pn.style, pn.cap, pn.join);
        if (!pn.dashes.isEmpty())
            out.setDashPattern(pn.dashes);
        return out;
    }
    QBrush qbrush(const Brush &b) const
    {
        if (b.none)
            return Qt::NoBrush;
        if (b.hatch >= 0) {
            // SVG Tiny has no patterns: a tint of the hatch colour stands in.
            QColor base = m_dc.bkOpaque ? m_dc.bkColor : QColor(Qt::white);
            const double k = 0.35;
            QColor c(int(base.red() * (1 - k) + b.color.red() * k), int(base.green() * (1 - k) + b.color.green() * k),
                     int(base.blue() * (1 - k) + b.color.blue() * k));
            return c;
        }
        return b.color;
    }

    void applyClip()
    {
        if (!m_p || m_measure)
            return;
        m_p->setTransform(m_base);
        if (m_dc.clipped)
            m_p->setClipPath(m_dc.clip);
        else
            m_p->setClipping(false);
    }

    void note(const QRectF &deviceRect)
    {
        ++m_drawn;
        if (m_measure)
            m_bounds = m_bounds.isNull() ? deviceRect : m_bounds.united(deviceRect);
    }

    // A path in logical units, filled and/or outlined with the current objects.
    void paint(const QPainterPath &path, bool fill, bool stroke)
    {
        if (path.isEmpty() || !visible())
            return;
        const Pen &pn = m_dc.pen;
        const bool doFill = fill && !m_dc.brush.none;
        const bool doStroke = stroke && !pn.none && pn.style != Qt::NoPen;
        if (!doFill && !doStroke)
            return;
        if (m_measure) {
            note(toDevice().map(path).boundingRect());
            return;
        }
        ++m_drawn;
        m_p->setTransform(toTarget() * m_base);
        QPainterPath p = path;
        p.setFillRule(m_dc.fillRule);
        m_p->setPen(doStroke ? qpen(pn) : QPen(Qt::NoPen));
        m_p->setBrush(doFill ? qbrush(m_dc.brush) : QBrush(Qt::NoBrush));
        m_p->drawPath(p);
    }

    void fillWith(const QPainterPath &path, const QBrush &brush)
    {
        if (path.isEmpty() || brush.style() == Qt::NoBrush)
            return;
        if (m_measure) {
            note(toDevice().map(path).boundingRect());
            return;
        }
        ++m_drawn;
        m_p->setTransform(toTarget() * m_base);
        m_p->setPen(Qt::NoPen);
        m_p->setBrush(brush);
        m_p->drawPath(path);
    }

    // An image into a logical rectangle (negative sizes mirror it).
    void image(const QImage &img, const QRectF &dest, QRectF src = {})
    {
        if (img.isNull() || dest.width() == 0 || dest.height() == 0)
            return;
        if (src.isNull() || src.width() <= 0 || src.height() <= 0)
            src = QRectF(QPointF(0, 0), img.size());
        if (m_measure) {
            note(toDevice().mapRect(dest.normalized()));
            return;
        }
        ++m_drawn;
        QImage part = img;
        const QRect s = src.toAlignedRect().intersected(img.rect());
        if (s.isEmpty())
            return;
        if (s != img.rect())
            part = img.copy(s);
        const QTransform place = QTransform(dest.width() / part.width(), 0, 0, dest.height() / part.height(), dest.left(), dest.top());
        m_p->setTransform(place * toTarget() * m_base);
        m_p->drawImage(QPointF(0, 0), part);
    }

    void text(QPointF ref, const QString &s, const QList<double> &dx, quint32 options, const QRectF &optRect);

    // ---- objects ----
    void select(quint32 index);
    void stockObject(quint32 id);
    void addObject(const Object &o)   // WMF: the first free slot
    {
        if (!m_free.empty()) {
            m_objects[m_free.top()] = o;
            m_free.pop();
        } else if (m_objects.size() < 65536) {   // records name objects with 16 bits
            m_objects << o;
        }
    }
    void freeObject(int i)   // WMF
    {
        if (i >= m_objects.size() || m_objects[i].type == Object::Free)
            return;
        m_objects[i] = Object();
        m_free.push(i);
    }
    // A few bytes can describe a huge picture, and a file can repeat it in every
    // record: pictures stop after a generous number of pixels.
    template <typename Decode>
    QImage decoded(Decode decode)
    {
        if (m_pixels > 400'000'000)
            return {};
        const QImage img = decode();
        m_pixels += std::max<qint64>(10'000, qint64(img.width()) * img.height());
        return img;
    }
    void setObject(quint32 index, const Object &o)   // EMF: the index the file gives
    {
        if (index > 65535)
            return;
        if (m_objects.size() <= qsizetype(index))
            m_objects.resize(index + 1);
        m_objects[index] = o;
    }

    // ---- shapes ----
    QPainterPath arcPath(const QRectF &box, QPointF start, QPointF end, int kind) const;
    void addPoly(QPainterPath &path, const QList<QPointF> &pts, bool close) const
    {
        if (pts.isEmpty())
            return;
        path.moveTo(pts.first());
        for (int i = 1; i < pts.size(); ++i)
            path.lineTo(pts[i]);
        if (close)
            path.closeSubpath();
    }
    void beziersTo(QPainterPath &path, const QList<QPointF> &pts, int from) const
    {
        for (int i = from; i + 2 < pts.size(); i += 3)
            path.cubicTo(pts[i], pts[i + 1], pts[i + 2]);
    }
    QPainterPath &pathOrScratch()
    {
        if (m_inPath)
            return m_path;
        m_scratch = QPainterPath();
        return m_scratch;
    }
    // Draws `path` unless a path bracket is open (it is then already in m_path).
    void done(const QPainterPath &path, bool fill, bool stroke)
    {
        if (!m_inPath)
            paint(path, fill, stroke);
    }
    void continueAt(QPainterPath &path, QPointF p)
    {
        if (path.elementCount() == 0 || !m_inPath)
            path.moveTo(p);
        else if (path.currentPosition() != p)
            path.lineTo(p);
    }

    void bitmap(quint32 rop, const QImage &img, const QRectF &dest, const QRectF &src);
    void patBlt(quint32 rop, const QRectF &dest);
    QPainterPath region(const Bytes &rgn) const;   // RGNDATA, in its own units
    void clipRect(const QRectF &logical, bool exclude);
    void saveDC()
    {
        // Real files nest a few levels; millions of SaveDC records would only eat memory.
        if (m_stack.size() < 1024)
            m_stack << m_dc;
    }
    void restoreDC(int rel)
    {
        qint64 n = rel < 0 ? -qint64(rel) : qint64(m_stack.size()) - rel;   // -INT32_MIN overflows an int
        if (n <= 0 || n > m_stack.size())
            n = 1;
        if (m_stack.isEmpty())
            return;
        for (qint64 i = 1; i < n && m_stack.size() > 1; ++i)
            m_stack.removeLast();
        m_dc = m_stack.takeLast();
        applyClip();
    }

    void emfRecord(quint32 type, const Bytes &r);
    void wmfRecord(quint16 fn, const Bytes &r, qsizetype words);

    QPainter *m_p;
    Kind m_kind;
    QTransform m_base, m_toTarget;
    QPointF m_pxPerMm{96 / 25.4, 96 / 25.4};
    QPointF m_wmfOrg;
    QSizeF m_wmfExt{1, 1};
    double m_hairline = 1;
    DC m_dc;
    QList<DC> m_stack;
    QList<Object> m_objects;
    std::priority_queue<int, std::vector<int>, std::greater<int>> m_free;   // WMF: slots of deleted objects
    qint64 m_pixels = 0;
    bool m_inPath = false;
    QPainterPath m_path, m_scratch;
    bool m_measure = false;
    QRectF m_bounds;
    int m_drawn = 0;
    // A mask drawn with SRCAND, waiting for the picture that goes with it.
    QImage m_mask;
    quint32 m_maskRop = 0;
    QRectF m_maskRect, m_maskSrc;

public:
    void flushMask();   // a pending mask that got no picture: drawn on its own
private:
};

// --- objects --------------------------------------------------------------------------

void Player::stockObject(quint32 id)
{
    switch (id) {
    case 0: m_dc.brush = Brush{false, QColor(Qt::white)}; break;
    case 1: m_dc.brush = Brush{false, QColor(0xc0, 0xc0, 0xc0)}; break;
    case 2: m_dc.brush = Brush{false, QColor(0x80, 0x80, 0x80)}; break;
    case 3: m_dc.brush = Brush{false, QColor(0x40, 0x40, 0x40)}; break;
    case 4: m_dc.brush = Brush{false, QColor(Qt::black)}; break;
    case 5: m_dc.brush = Brush{true}; break;
    case 6: m_dc.pen = Pen(); m_dc.pen.color = Qt::white; break;
    case 7: m_dc.pen = Pen(); break;
    case 8: m_dc.pen = Pen(); m_dc.pen.none = true; break;
    case 10: case 11: case 12: case 13: case 14: case 16: case 17:
        m_dc.font = Font();
        if (id == 10 || id == 11 || id == 16)
            m_dc.font.family = QStringLiteral("Courier New");
        break;
    default: break;
    }
}

void Player::select(quint32 index)
{
    if (index & 0x80000000u) {
        stockObject(index & 0x7fffffffu);
        return;
    }
    if (qsizetype(index) >= m_objects.size())
        return;
    const Object &o = m_objects[index];
    switch (o.type) {
    case Object::PenObj: m_dc.pen = o.pen; break;
    case Object::BrushObj: m_dc.brush = o.brush; break;
    case Object::FontObj: m_dc.font = o.font; break;
    default: break;
    }
}

Pen makePen(quint32 style, double width, QColor color, bool ext)
{
    Pen p;
    p.color = color;
    p.width = width;
    const quint32 kind = style & 0x0f;
    p.cosmetic = !ext || !(style & 0x00010000u);   // PS_GEOMETRIC
    if (!ext && width > 1)
        p.cosmetic = false;   // CreatePen widths are logical units
    switch (kind) {
    case 1: p.style = Qt::DashLine; break;
    case 2: p.style = Qt::DotLine; break;
    case 3: p.style = Qt::DashDotLine; break;
    case 4: p.style = Qt::DashDotDotLine; break;
    case 5: p.none = true; break;
    default: p.style = Qt::SolidLine; break;
    }
    if (ext) {
        switch (style & 0x0f00) {
        case 0x0100: p.cap = Qt::SquareCap; break;
        case 0x0200: p.cap = Qt::FlatCap; break;
        default: p.cap = Qt::RoundCap; break;
        }
        switch (style & 0xf000) {
        case 0x1000: p.join = Qt::BevelJoin; break;
        case 0x2000: p.join = Qt::MiterJoin; break;
        default: p.join = Qt::RoundJoin; break;
        }
    }
    return p;
}

Brush makeBrush(quint32 style, QColor color, quint32 hatch)
{
    Brush b;
    b.color = color;
    if (style == 1)
        b.none = true;
    else if (style == 2)
        b.hatch = int(hatch);
    return b;
}

Font makeFont(const Bytes &lf, bool wide)
{
    Font f;
    f.height = lf.i32(0);
    f.width = lf.i32(4);
    f.escapement = lf.i32(8);
    f.weight = lf.i32(16);
    f.italic = lf.u8(20);
    f.underline = lf.u8(21);
    f.strikeOut = lf.u8(22);
    f.charset = lf.u8(23);
    QString face;
    if (wide) {
        for (int i = 0; i < 32; ++i) {
            const quint16 c = lf.u16(28 + 2 * i);
            if (!c)
                break;
            face += QChar(c);
        }
    } else {
        face = ansi(lf.bytes(28, std::min<qsizetype>(32, lf.n - 28)));
    }
    if (!face.trimmed().isEmpty())
        f.family = face.trimmed();
    return f;
}

// --- shapes ----------------------------------------------------------------------------

// kind: 0 arc, 1 chord, 2 pie.
QPainterPath Player::arcPath(const QRectF &boxIn, QPointF start, QPointF end, int kind) const
{
    const QRectF box = boxIn.normalized();
    QPainterPath path;
    if (box.width() <= 0 || box.height() <= 0)
        return path;
    const QPointF c = box.center();
    const double rx = box.width() / 2, ry = box.height() / 2;
    auto angle = [&](QPointF p) { return qRadiansToDegrees(std::atan2(-(p.y() - c.y()) / ry, (p.x() - c.x()) / rx)); };
    const double a0 = angle(start), a1 = angle(end);
    double ccw = std::fmod(a1 - a0, 360.0);
    if (ccw <= 1e-9)
        ccw += 360;
    // GDI draws counterclockwise as seen on the device unless told otherwise;
    // a mapping that flips y turns that around in logical units.
    const bool flipped = toTarget().determinant() < 0;
    const bool clockwise = m_dc.arcClockwise != flipped;
    const double sweep = clockwise ? ccw - 360 : ccw;
    if (kind == 2)
        path.moveTo(c);
    else
        path.arcMoveTo(box, a0);
    path.arcTo(box, a0, sweep == 0 ? 360 : sweep);
    if (kind != 0)
        path.closeSubpath();
    return path;
}

void Player::clipRect(const QRectF &logical, bool exclude)
{
    if (m_dc.clip.elementCount() > kMaxClip)
        return;
    QPainterPath r;
    r.addPolygon(toTarget().map(QPolygonF(logical.normalized())));
    r.closeSubpath();
    if (!m_dc.clipped) {
        if (exclude) {
            QPainterPath all;
            all.addRect(QRectF(-1e6, -1e6, 2e6, 2e6));
            m_dc.clip = all.subtracted(r);
        } else {
            m_dc.clip = r;
        }
        m_dc.clipped = true;
    } else {
        m_dc.clip = exclude ? m_dc.clip.subtracted(r) : m_dc.clip.intersected(r);
    }
    applyClip();
}

QPainterPath Player::region(const Bytes &rgn) const
{
    QPainterPath out;
    const quint32 hdr = rgn.u32(0), count = rgn.u32(8);
    if (hdr < 32)
        return out;
    if (count > 2000) {   // too many pieces to merge in a reasonable time: their frame
        out.addRect(QRectF(QPointF(rgn.i32(16), rgn.i32(20)), QPointF(rgn.i32(24), rgn.i32(28))));
        return out;
    }
    for (quint32 i = 0; i < count; ++i) {
        const qsizetype o = hdr + 16 * qsizetype(i);
        if (!rgn.has(o, 16))
            break;
        out.addRect(QRectF(QPointF(rgn.i32(o), rgn.i32(o + 4)), QPointF(rgn.i32(o + 8), rgn.i32(o + 12))));
    }
    return out.simplified();
}

// --- text ------------------------------------------------------------------------------

void Player::text(QPointF ref, const QString &s, const QList<double> &dx, quint32 options, const QRectF &optRect)
{
    const DC &dc = m_dc;
    if (options & 0x0002 && !optRect.isNull()) {   // ETO_OPAQUE: background box
        QPainterPath r;
        r.addRect(optRect.normalized());
        fillWith(r, dc.bkColor);
    }
    if (s.isEmpty() || !visible())
        return;
    if (dc.textAlign & 1)   // TA_UPDATECP
        ref = dc.cur;

    const Font &f = dc.font;
    double em = std::abs(f.height);
    if (em == 0)
        em = 12;
    else if (f.height > 0)
        em *= 0.87;   // cell height → character height, roughly
    // Laid out at 100 px, then scaled to the logical size.
    QFont font(f.family);
    font.setPixelSize(100);
    const double fontScale = em / 100;
    if (f.weight > 0)
        font.setWeight(QFont::Weight(std::clamp(f.weight, 1, 1000)));
    font.setItalic(f.italic);
    font.setUnderline(f.underline);
    font.setStrikeOut(f.strikeOut);
    const QFontMetricsF fm(font);

    double natural = fm.horizontalAdvance(s) * fontScale, width = natural;
    if (!dx.isEmpty()) {
        width = 0;
        for (double d : dx)
            width += d;
        width = std::abs(width);
    }
    const double stretch = natural > 0 && width > 0 ? std::clamp(width / natural, 0.5, 2.0) : 1.0;
    width = natural * stretch;

    double x0 = 0;
    switch (dc.textAlign & 6) {
    case 6: x0 = -width / 2; break;   // TA_CENTER
    case 2: x0 = -width; break;       // TA_RIGHT
    default: break;
    }
    double y0 = fm.ascent() * fontScale;   // TA_TOP
    if ((dc.textAlign & 24) == 24)
        y0 = 0;                            // TA_BASELINE
    else if (dc.textAlign & 8)
        y0 = -fm.descent() * fontScale;    // TA_BOTTOM

    // Text stays upright whatever the mapping: build its own frame at the
    // reference point, along the logical x axis.
    const QTransform T = toTarget();
    const QPointF o = T.map(ref);
    const QPointF ux = T.map(ref + QPointF(1, 0)) - o, uy = T.map(ref + QPointF(0, 1)) - o;
    const double sx = std::hypot(ux.x(), ux.y()), sy = std::hypot(uy.x(), uy.y());
    if (sx <= 0 || sy <= 0)
        return;
    double angle = qRadiansToDegrees(std::atan2(ux.y(), ux.x()));
    angle -= f.escapement / 10.0;
    QTransform frame;
    frame.translate(o.x(), o.y());
    frame.rotate(angle);
    frame.scale(sx, sy);

    const QRectF box(x0, y0 - fm.ascent() * fontScale, width, (fm.ascent() + fm.descent()) * fontScale);
    if (m_measure) {
        ++m_drawn;
        const QRectF t = (frame * m_toTarget.inverted()).mapRect(box);
        m_bounds = m_bounds.isNull() ? t : m_bounds.united(t);
        return;
    }
    ++m_drawn;
    if (dc.bkOpaque && !(options & 0x0002)) {
        m_p->setTransform(frame * m_base);
        m_p->fillRect(box, dc.bkColor);
    }
    QTransform glyphs = QTransform::fromScale(stretch * fontScale, fontScale);
    glyphs.translate(x0 / (stretch * fontScale), y0 / fontScale);
    m_p->setTransform(glyphs * frame * m_base);
    m_p->setFont(font);
    m_p->setPen(dc.textColor);
    m_p->setBrush(Qt::NoBrush);
    m_p->drawText(QPointF(0, 0), s);
}

// --- bitmaps ---------------------------------------------------------------------------

void Player::patBlt(quint32 rop, const QRectF &dest)
{
    QPainterPath r;
    r.addRect(dest.normalized());
    switch (rop) {
    case 0x00F00021: fillWith(r, qbrush(m_dc.brush)); break;   // PATCOPY
    case 0x00000042: fillWith(r, QColor(Qt::black)); break;    // BLACKNESS
    case 0x00FF0062: fillWith(r, QColor(Qt::white)); break;    // WHITENESS
    default: break;                                            // needs the destination: skipped
    }
}

// Pixels of `img` where `test` holds become transparent.
template <typename F>
QImage clearWhere(const QImage &in, F test)
{
    QImage img = in.convertToFormat(QImage::Format_ARGB32);
    for (int y = 0; y < img.height(); ++y) {
        QRgb *line = reinterpret_cast<QRgb *>(img.scanLine(y));
        for (int x = 0; x < img.width(); ++x)
            if (test(x, y, line[x]))
                line[x] = 0;
    }
    return img;
}

constexpr quint32 kSrcAnd = 0x008800C6, kSrcPaint = 0x00EE0086, kSrcInvert = 0x00660046;

void Player::flushMask()
{
    if (m_mask.isNull())
        return;
    // A lone SRCAND only darkens (white changes nothing); a lone SRCPAINT only
    // lightens (black changes nothing).
    const bool andMask = m_maskRop == kSrcAnd;
    const QImage img = clearWhere(m_mask, [andMask](int, int, QRgb c) { return andMask ? qGray(c) > 250 : qGray(c) < 5; });
    m_mask = {};
    image(img, m_maskRect, m_maskSrc);
}

void Player::bitmap(quint32 rop, const QImage &imgIn, const QRectF &dest, const QRectF &src)
{
    if (imgIn.isNull()) {
        patBlt(rop, dest);
        return;
    }
    QImage img = imgIn;
    const bool masking = rop == kSrcAnd || rop == kSrcPaint || rop == kSrcInvert;
    // Transparent pictures in old metafiles take two calls on the same place: a
    // mask, then the picture (SRCAND then SRCPAINT/SRCINVERT, or SRCPAINT then
    // SRCAND).
    if (masking && !m_mask.isNull() && m_maskRop != rop && QLineF(m_maskRect.topLeft(), dest.topLeft()).length() < 1e-6
        && QLineF(m_maskRect.bottomRight(), dest.bottomRight()).length() < 1e-6) {
        QImage mask = m_mask;
        const QRect ms = m_maskSrc.isNull() ? mask.rect() : m_maskSrc.toAlignedRect().intersected(mask.rect());
        if (!ms.isEmpty() && ms != mask.rect())
            mask = mask.copy(ms);
        QImage pic = img;
        const QRect ps = src.isNull() ? pic.rect() : src.toAlignedRect().intersected(pic.rect());
        if (!ps.isEmpty() && ps != pic.rect())
            pic = pic.copy(ps);
        mask = mask.convertToFormat(QImage::Format_ARGB32).scaled(pic.size());
        if (mask.isNull()) {   // no memory for it
            m_mask = {};
            return;
        }
        // An AND mask is white where the page shows; an OR mask (first) is black there.
        const bool whiteShows = m_maskRop == kSrcAnd;
        m_mask = {};
        image(clearWhere(pic, [&mask, whiteShows](int x, int y, QRgb) { return (qGray(mask.pixel(x, y)) > 127) == whiteShows; }),
              dest);
        return;
    }
    flushMask();
    switch (rop) {
    case kSrcAnd:
    case kSrcPaint:
        m_mask = img;
        m_maskRop = rop;
        m_maskRect = dest;
        m_maskSrc = src;
        return;
    case 0x00330008:   // NOTSRCCOPY
        img.invertPixels();
        break;
    default:
        break;
    }
    image(img, dest, src);
}

// --- EMF -------------------------------------------------------------------------------

QList<QPointF> points32(const Bytes &r, qsizetype off, quint32 n)
{
    QList<QPointF> pts;
    if (!r.has(off, qsizetype(n) * 8))
        return pts;
    pts.reserve(n);
    for (quint32 i = 0; i < n; ++i)
        pts << QPointF(r.i32(off + 8 * i), r.i32(off + 8 * i + 4));
    return pts;
}

QList<QPointF> points16(const Bytes &r, qsizetype off, quint32 n)
{
    QList<QPointF> pts;
    if (!r.has(off, qsizetype(n) * 4))
        return pts;
    pts.reserve(n);
    for (quint32 i = 0; i < n; ++i)
        pts << QPointF(r.i16(off + 4 * i), r.i16(off + 4 * i + 2));
    return pts;
}

QRectF rectL(const Bytes &r, qsizetype off)
{
    return QRectF(QPointF(r.i32(off), r.i32(off + 4)), QPointF(r.i32(off + 8), r.i32(off + 12)));
}

QTransform xform(const Bytes &r, qsizetype off)
{
    return QTransform(r.f32(off), r.f32(off + 4), r.f32(off + 8), r.f32(off + 12), r.f32(off + 16), r.f32(off + 20));
}

void Player::playEmf(const Bytes &file)
{
    qsizetype off = 0;
    int guard = 0;
    while (file.has(off, 8) && ++guard < 2000000) {
        const quint32 type = file.u32(off), size = file.u32(off + 4);
        if (size < 8 || size % 4 || !file.has(off, size))
            break;
        if (type == 14)   // EOF
            break;
        emfRecord(type, file.sub(off, size));
        off += size;
    }
}

void Player::emfRecord(quint32 type, const Bytes &r)
{
    DC &dc = m_dc;
    switch (type) {
    // ---- polygons and lines (32-bit points: 2-6; 16-bit: 85-89) ----
    case 2: case 3: case 4: case 5: case 6:
    case 85: case 86: case 87: case 88: case 89: {
        const bool small = type >= 85;
        const quint32 n = r.u32(24);
        const QList<QPointF> pts = small ? points16(r, 28, n) : points32(r, 28, n);
        if (pts.isEmpty())
            break;
        const quint32 t = small ? type - 83 : type;   // as the 32-bit type
        QPainterPath &path = pathOrScratch();
        switch (t) {
        case 2:   // POLYBEZIER
            continueAt(path, pts.first());
            beziersTo(path, pts, 1);
            done(path, false, true);
            break;
        case 3:   // POLYGON
            addPoly(path, pts, true);
            done(path, true, true);
            break;
        case 4:   // POLYLINE
            addPoly(path, pts, false);
            done(path, false, true);
            break;
        case 5: {   // POLYBEZIERTO
            continueAt(path, dc.cur);
            beziersTo(path, pts, 0);
            dc.cur = pts.size() >= 3 ? pts[(pts.size() / 3) * 3 - 1] : dc.cur;
            done(path, false, true);
            break;
        }
        case 6:   // POLYLINETO
            continueAt(path, dc.cur);
            for (const QPointF &p : pts)
                path.lineTo(p);
            dc.cur = pts.last();
            done(path, false, true);
            break;
        }
        break;
    }
    case 7: case 8: case 90: case 91: {   // POLYPOLYLINE, POLYPOLYGON (+16)
        const bool small = type >= 90;
        const bool polygon = type == 8 || type == 91;
        const quint32 nPolys = r.u32(24), total = r.u32(28);
        if (nPolys == 0 || nPolys > 1000000 || !r.has(32, qsizetype(nPolys) * 4))
            break;
        const qsizetype ptsOff = 32 + qsizetype(nPolys) * 4;
        const QList<QPointF> pts = small ? points16(r, ptsOff, total) : points32(r, ptsOff, total);
        QPainterPath &path = pathOrScratch();
        qsizetype at = 0;
        for (quint32 i = 0; i < nPolys; ++i) {
            const quint32 cnt = r.u32(32 + 4 * i);
            if (at + cnt > pts.size())
                break;
            addPoly(path, pts.mid(at, cnt), polygon);
            at += cnt;
        }
        done(path, polygon, true);
        break;
    }
    case 56: case 92: {   // POLYDRAW (+16)
        const bool small = type == 92;
        const quint32 n = r.u32(24);
        const QList<QPointF> pts = small ? points16(r, 28, n) : points32(r, 28, n);
        const qsizetype typesOff = 28 + qsizetype(n) * (small ? 4 : 8);
        QPainterPath &path = pathOrScratch();
        continueAt(path, dc.cur);
        for (qsizetype i = 0; i < pts.size(); ++i) {
            const quint8 t = r.u8(typesOff + i);
            if ((t & 6) == 6)
                path.moveTo(pts[i]);
            else if ((t & 6) == 4 && i + 2 < pts.size()) {
                path.cubicTo(pts[i], pts[i + 1], pts[i + 2]);
                i += 2;
            } else
                path.lineTo(pts[i]);
            if (t & 1)
                path.closeSubpath();
            dc.cur = pts[i];
        }
        done(path, false, true);
        break;
    }
    // ---- mapping ----
    case 9: dc.winExt = QSizeF(r.i32(8), r.i32(12)); break;
    case 10: dc.winOrg = QPointF(r.i32(8), r.i32(12)); break;
    case 11: dc.vpExt = QSizeF(r.i32(8), r.i32(12)); break;
    case 12: dc.vpOrg = QPointF(r.i32(8), r.i32(12)); break;
    case 31: case 32: {   // SCALEVIEWPORTEXTEX, SCALEWINDOWEXTEX
        const qint32 xn = r.i32(8), xd = r.i32(12), yn = r.i32(16), yd = r.i32(20);
        if (!xd || !yd)
            break;
        QSizeF &e = type == 31 ? dc.vpExt : dc.winExt;
        e = QSizeF(e.width() * xn / xd, e.height() * yn / yd);
        break;
    }
    case 17: dc.mapMode = int(r.u32(8)); break;
    case 35: dc.world = xform(r, 8); break;
    case 36: {
        const QTransform x = xform(r, 8);
        switch (r.u32(32)) {
        case 1: dc.world = QTransform(); break;
        case 2: dc.world = x * dc.world; break;
        case 3: dc.world = dc.world * x; break;
        case 4: dc.world = x; break;
        default: break;
        }
        break;
    }
    // ---- state ----
    case 18: dc.bkOpaque = r.u32(8) == 2; break;
    case 19: dc.fillRule = r.u32(8) == 2 ? Qt::WindingFill : Qt::OddEvenFill; break;
    case 20: dc.rop2 = int(r.u32(8)); break;
    case 22: dc.textAlign = r.u32(8); break;
    case 24: dc.textColor = colorRef(r.u32(8)); break;
    case 25: dc.bkColor = colorRef(r.u32(8)); break;
    case 27: dc.cur = QPointF(r.i32(8), r.i32(12)); if (m_inPath) m_path.moveTo(dc.cur); break;
    case 33: saveDC(); break;
    case 34: restoreDC(r.i32(8)); break;
    case 57: dc.arcClockwise = r.u32(8) == 2; break;
    // ---- objects ----
    case 37: select(r.u32(8)); break;
    case 40: {
        const quint32 i = r.u32(8);
        if (qsizetype(i) < m_objects.size())
            m_objects[i] = Object();
        break;
    }
    case 38: {   // CREATEPEN
        Object o;
        o.type = Object::PenObj;
        o.pen = makePen(r.u32(12), r.i32(16), colorRef(r.u32(24)), false);
        setObject(r.u32(8), o);
        break;
    }
    case 95: {   // EXTCREATEPEN
        Object o;
        o.type = Object::PenObj;
        const quint32 style = r.u32(28);
        o.pen = makePen(style, r.u32(32), colorRef(r.u32(40)), true);
        if (r.u32(36) == 1)   // BS_NULL
            o.pen.none = true;
        if ((style & 0x0f) == 7) {   // PS_USERSTYLE
            const quint32 n = std::min<quint32>(r.u32(48), 16);
            const double w = std::max(1.0, double(r.u32(32)));
            for (quint32 i = 0; i < n; ++i)
                o.pen.dashes << std::max(0.01, r.u32(52 + 4 * i) / w);
            if (o.pen.dashes.size() % 2)
                o.pen.dashes << o.pen.dashes.last();
            o.pen.style = Qt::CustomDashLine;
        }
        setObject(r.u32(8), o);
        break;
    }
    case 39: {   // CREATEBRUSHINDIRECT
        Object o;
        o.type = Object::BrushObj;
        o.brush = makeBrush(r.u32(12), colorRef(r.u32(16)), r.u32(20));
        setObject(r.u32(8), o);
        break;
    }
    case 93: case 94: {   // CREATEMONOBRUSH, CREATEDIBPATTERNBRUSHPT: their average colour
        Object o;
        o.type = Object::BrushObj;
        const QImage img = decoded([&] { return dibImage(r.sub(r.u32(16), r.u32(20)), r.u32(20), r.sub(r.u32(24), r.u32(28))); });
        o.brush.color = averageColour(img);
        setObject(r.u32(8), o);
        break;
    }
    case 82: {   // EXTCREATEFONTINDIRECTW
        Object o;
        o.type = Object::FontObj;
        o.font = makeFont(r.sub(12, r.n - 12), true);
        setObject(r.u32(8), o);
        break;
    }
    case 49: {   // CREATEPALETTE: takes a slot
        Object o;
        o.type = Object::Other;
        setObject(r.u32(8), o);
        break;
    }
    // ---- shapes ----
    case 42: case 43: case 44: {   // ELLIPSE, RECTANGLE, ROUNDRECT
        const QRectF box = rectL(r, 8).normalized();
        QPainterPath &path = pathOrScratch();
        if (type == 42)
            path.addEllipse(box);
        else if (type == 43)
            path.addRect(box);
        else
            path.addRoundedRect(box, r.i32(24) / 2.0, r.i32(28) / 2.0);
        done(path, true, true);
        break;
    }
    case 45: case 46: case 47: case 55: {   // ARC, CHORD, PIE, ARCTO
        const QRectF box = rectL(r, 8);
        const QPointF s(r.i32(24), r.i32(28)), e(r.i32(32), r.i32(36));
        const int kind = type == 46 ? 1 : type == 47 ? 2 : 0;
        const QPainterPath arc = arcPath(box, s, e, kind);
        QPainterPath &path = pathOrScratch();
        if (type == 55) {
            continueAt(path, dc.cur);
            path.connectPath(arc);
            dc.cur = path.currentPosition();
        } else {
            path.addPath(arc);
        }
        done(path, kind != 0, true);
        break;
    }
    case 41: {   // ANGLEARC
        const QPointF c(r.i32(8), r.i32(12));
        const double rad = r.u32(16), a0 = r.f32(20), sweep = r.f32(24);
        const QRectF box(c.x() - rad, c.y() - rad, 2 * rad, 2 * rad);
        QPainterPath &path = pathOrScratch();
        continueAt(path, dc.cur);
        QPainterPath arc;
        arc.arcMoveTo(box, a0);
        arc.arcTo(box, a0, sweep);
        path.connectPath(arc);
        dc.cur = path.currentPosition();
        done(path, false, true);
        break;
    }
    case 54: {   // LINETO
        const QPointF p(r.i32(8), r.i32(12));
        QPainterPath &path = pathOrScratch();
        continueAt(path, dc.cur);
        path.lineTo(p);
        dc.cur = p;
        done(path, false, true);
        break;
    }
    case 15: {   // SETPIXELV
        QPainterPath px;
        px.addRect(QRectF(r.i32(8), r.i32(12), 1, 1));
        fillWith(px, colorRef(r.u32(16)));
        break;
    }
    // ---- paths ----
    case 59: m_inPath = true; m_path = QPainterPath(); m_path.moveTo(dc.cur); break;
    case 60: m_inPath = false; break;
    case 61: if (m_inPath) m_path.closeSubpath(); break;
    case 68: m_inPath = false; m_path = QPainterPath(); break;
    case 62: case 63: case 64: {   // FILLPATH, STROKEANDFILLPATH, STROKEPATH
        m_inPath = false;
        paint(m_path, type != 64, type != 62);
        m_path = QPainterPath();
        break;
    }
    case 67: {   // SELECTCLIPPATH
        const quint32 mode = r.u32(8);
        QPainterPath p = toTarget().map(m_path);
        p.setFillRule(dc.fillRule);
        if (mode == 5 || !dc.clipped)
            dc.clip = p;
        else if (dc.clip.elementCount() + p.elementCount() > kMaxClip)
            ;   // too complex to combine: the clip stays as it is
        else if (mode == 1)
            dc.clip = dc.clip.intersected(p);
        else if (mode == 2)
            dc.clip = dc.clip.united(p);
        else if (mode == 4)
            dc.clip = dc.clip.subtracted(p);
        dc.clipped = true;
        m_inPath = false;
        m_path = QPainterPath();
        applyClip();
        break;
    }
    // ---- clipping ----
    case 29: clipRect(rectL(r, 8), true); break;
    case 30: clipRect(rectL(r, 8), false); break;
    case 75: {   // EXTSELECTCLIPRGN, in device units
        const quint32 cb = r.u32(8), mode = r.u32(12);
        if (cb == 0 || (mode == 5 && cb < 32)) {
            if (mode == 5) {
                dc.clipped = false;
                dc.clip = QPainterPath();
                applyClip();
            }
            break;
        }
        const QPainterPath rgn = m_toTarget.map(region(r.sub(16, cb)));
        if (mode == 5 || !dc.clipped)
            dc.clip = rgn;
        else if (dc.clip.elementCount() + rgn.elementCount() > kMaxClip)
            ;
        else if (mode == 1)
            dc.clip = dc.clip.intersected(rgn);
        else if (mode == 2)
            dc.clip = dc.clip.united(rgn);
        else if (mode == 4)
            dc.clip = dc.clip.subtracted(rgn);
        dc.clipped = true;
        applyClip();
        break;
    }
    case 26: {   // OFFSETCLIPRGN
        if (dc.clipped) {
            const QPointF d = toTarget().map(QPointF(r.i32(8), r.i32(12))) - toTarget().map(QPointF(0, 0));
            dc.clip.translate(d);
            applyClip();
        }
        break;
    }
    case 71: {   // FILLRGN
        const quint32 cb = r.u32(24), ih = r.u32(28);
        const Brush saved = dc.brush;
        select(ih);
        fillWith(region(r.sub(32, cb)), qbrush(dc.brush));
        dc.brush = saved;
        break;
    }
    case 74:   // PAINTRGN
        fillWith(region(r.sub(28, r.u32(24))), qbrush(dc.brush));
        break;
    // ---- text ----
    case 83: case 84: {   // EXTTEXTOUTA, EXTTEXTOUTW
        const QPointF ref(r.i32(36), r.i32(40));
        const quint32 n = r.u32(44), offStr = r.u32(48), options = r.u32(52), offDx = r.u32(72);
        if (n > 100000 || (options & 0x10)   // ETO_GLYPH_INDEX: glyphs of a font we do not have
            || !r.has(offStr, qsizetype(n) * (type == 84 ? 2 : 1)))
            break;
        QString s;
        if (type == 84) {
            for (quint32 i = 0; i < n; ++i)
                s += QChar(r.u16(qsizetype(offStr) + 2 * qsizetype(i)));   // 64-bit: no wrap-around
        } else {
            s = ansi(r.bytes(offStr, n));
        }
        QList<double> dx;
        if (offDx && r.has(offDx, qsizetype(n) * 4)) {
            const int step = (options & 0x2000) ? 8 : 4;   // ETO_PDY: x and y
            for (quint32 i = 0; i < n && r.has(qsizetype(offDx) + qsizetype(i) * step, 4); ++i)
                dx << r.i32(qsizetype(offDx) + qsizetype(i) * step);
        }
        text(ref, s, dx, options, (options & 6) ? rectL(r, 56) : QRectF());
        break;
    }
    // ---- bitmaps ----
    case 76: case 77: case 114: case 116: {   // BITBLT, STRETCHBLT, ALPHABLEND, TRANSPARENTBLT
        const QRectF dest(r.i32(24), r.i32(28), r.i32(32), r.i32(36));
        const quint32 rop = r.u32(40);
        const quint32 offBmi = r.u32(84), cbBmi = r.u32(88), offBits = r.u32(92), cbBits = r.u32(96);
        QRectF src(r.i32(44), r.i32(48), dest.width(), dest.height());
        if (type != 76)
            src.setSize(QSizeF(r.i32(100), r.i32(104)));
        if (!cbBmi) {
            if (type == 76 || type == 77)
                patBlt(rop, dest);
            break;
        }
        QImage img = decoded([&] {
            return dibImage(r.sub(offBmi, cbBmi), cbBmi, r.sub(offBits, cbBits),
                            type == 114 && ((rop >> 24) & 1) ? Alpha::Premultiplied : Alpha::Drop);
        });
        if (type == 116) {   // transparent colour → alpha
            img = img.convertToFormat(QImage::Format_ARGB32);
            const QRgb key = colorRef(rop).rgb() & 0xffffff;
            for (int y = 0; y < img.height(); ++y) {
                QRgb *line = reinterpret_cast<QRgb *>(img.scanLine(y));
                for (int x = 0; x < img.width(); ++x)
                    if ((line[x] & 0xffffff) == key)
                        line[x] = 0;
            }
            image(img, dest, src);
        } else if (type == 114) {
            const int constAlpha = (rop >> 16) & 0xff;
            if (constAlpha < 255 && !img.isNull()) {
                img = img.convertToFormat(QImage::Format_ARGB32_Premultiplied);
                QImage faded(img.size(), QImage::Format_ARGB32_Premultiplied);
                faded.fill(Qt::transparent);
                QPainter fp(&faded);
                fp.setOpacity(constAlpha / 255.0);
                fp.drawImage(0, 0, img);
                fp.end();
                img = faded;
            }
            image(img, dest, src);
        } else {
            bitmap(rop, img, dest, src);
        }
        break;
    }
    case 81: {   // STRETCHDIBITS
        const QRectF dest(r.i32(24), r.i32(28), r.i32(72), r.i32(76));
        const QImage img = decoded([&] { return dibImage(r.sub(r.u32(48), r.u32(52)), r.u32(52), r.sub(r.u32(56), r.u32(60))); });
        QRectF src(r.i32(32), r.i32(36), r.i32(40), r.i32(44));
        if (!img.isNull())   // the source rectangle counts from the bottom of the DIB
            src.moveTop(img.height() - src.top() - src.height());
        bitmap(r.u32(68), img, dest, src);
        break;
    }
    case 80: {   // SETDIBITSTODEVICE
        const QImage img = decoded([&] { return dibImage(r.sub(r.u32(48), r.u32(52)), r.u32(52), r.sub(r.u32(56), r.u32(60))); });
        const QRectF dest(r.i32(24), r.i32(28), r.i32(40), r.i32(44));
        image(img, dest);
        break;
    }
    case 118: {   // GRADIENTFILL
        const quint32 nVer = r.u32(24), nTri = r.u32(28), mode = r.u32(32);
        if (nVer > 100000 || nTri > 100000
            || !r.has(36, 16 * qsizetype(nVer) + (mode == 2 ? 12 : 8) * qsizetype(nTri)))
            break;
        struct V { QPointF p; QColor c; };
        QList<V> v;
        for (quint32 i = 0; i < nVer; ++i) {
            const qsizetype o = 36 + 16 * qsizetype(i);
            v << V{QPointF(r.i32(o), r.i32(o + 4)), QColor(r.u16(o + 8) >> 8, r.u16(o + 10) >> 8, r.u16(o + 12) >> 8)};
        }
        const qsizetype go = 36 + 16 * qsizetype(nVer);
        for (quint32 i = 0; i < nTri; ++i) {
            if (mode == 2) {   // triangles: their average colour
                const quint32 a = r.u32(go + 12 * i), b = r.u32(go + 12 * i + 4), c = r.u32(go + 12 * i + 8);
                if (a >= nVer || b >= nVer || c >= nVer)
                    continue;
                QPainterPath t;
                t.addPolygon(QPolygonF{v[a].p, v[b].p, v[c].p});
                t.closeSubpath();
                fillWith(t, QColor((v[a].c.red() + v[b].c.red() + v[c].c.red()) / 3,
                                   (v[a].c.green() + v[b].c.green() + v[c].c.green()) / 3,
                                   (v[a].c.blue() + v[b].c.blue() + v[c].c.blue()) / 3));
            } else {
                const quint32 a = r.u32(go + 8 * i), b = r.u32(go + 8 * i + 4);
                if (a >= nVer || b >= nVer)
                    continue;
                const QRectF box = QRectF(v[a].p, v[b].p).normalized();
                QLinearGradient g(v[a].p, mode == 0 ? QPointF(v[b].p.x(), v[a].p.y()) : QPointF(v[a].p.x(), v[b].p.y()));
                g.setColorAt(0, v[a].c);
                g.setColorAt(1, v[b].c);
                QPainterPath rp;
                rp.addRect(box);
                fillWith(rp, g);
            }
        }
        break;
    }
    default:
        break;   // comments (EMF+), palettes, colour management…
    }
}

// --- WMF -------------------------------------------------------------------------------

QList<QPointF> wpoints(const Bytes &r, qsizetype off, int n)
{
    QList<QPointF> pts;
    if (n <= 0 || !r.has(off, qsizetype(n) * 4))
        return pts;
    for (int i = 0; i < n; ++i)
        pts << QPointF(r.i16(off + 4 * i), r.i16(off + 4 * i + 2));
    return pts;
}

// left, top, right, bottom stored as bottom, right, top, left.
QRectF wrect(const Bytes &r, qsizetype off)
{
    return QRectF(QPointF(r.i16(off + 6), r.i16(off + 4)), QPointF(r.i16(off + 2), r.i16(off)));
}

void Player::playWmf(const Bytes &file, qsizetype start)
{
    const qsizetype headerWords = file.u16(start + 2);
    qsizetype off = start + std::max<qsizetype>(9, headerWords) * 2;
    int guard = 0;
    while (file.has(off, 6) && ++guard < 2000000) {
        const quint32 words = file.u32(off);
        const quint16 fn = file.u16(off + 4);
        if (words < 3 || !file.has(off, qsizetype(words) * 2))
            break;
        if (fn == 0)
            break;
        wmfRecord(fn, file.sub(off + 6, qsizetype(words) * 2 - 6), words);
        off += qsizetype(words) * 2;
    }
}

void Player::wmfRecord(quint16 fn, const Bytes &r, qsizetype words)
{
    DC &dc = m_dc;
    switch (fn) {
    case 0x0103: dc.mapMode = r.u16(0); break;
    case 0x0102: dc.bkOpaque = r.u16(0) == 2; break;
    case 0x0201: dc.bkColor = colorRef(r.u32(0)); break;
    case 0x0209: dc.textColor = colorRef(r.u32(0)); break;
    case 0x0106: dc.fillRule = r.u16(0) == 2 ? Qt::WindingFill : Qt::OddEvenFill; break;
    case 0x012E: dc.textAlign = r.u16(0); break;
    case 0x0104: dc.rop2 = r.u16(0); break;
    case 0x020B: dc.winOrg = QPointF(r.i16(2), r.i16(0)); break;
    case 0x020C: dc.winExt = QSizeF(r.i16(2), r.i16(0)); break;
    case 0x020D: dc.vpOrg = QPointF(r.i16(2), r.i16(0)); break;
    case 0x020E: dc.vpExt = QSizeF(r.i16(2), r.i16(0)); break;
    case 0x020F: dc.winOrg += QPointF(r.i16(2), r.i16(0)); break;
    case 0x0211: dc.vpOrg += QPointF(r.i16(2), r.i16(0)); break;
    case 0x0410: case 0x0412: {   // SCALEWINDOWEXT, SCALEVIEWPORTEXT: yDenom, yNum, xDenom, xNum
        const qint16 yd = r.i16(0), yn = r.i16(2), xd = r.i16(4), xn = r.i16(6);
        if (!xd || !yd)
            break;
        QSizeF &e = fn == 0x0410 ? dc.winExt : dc.vpExt;
        e = QSizeF(e.width() * xn / xd, e.height() * yn / yd);
        break;
    }
    case 0x001E: saveDC(); break;
    case 0x0127: restoreDC(r.i16(0)); break;
    case 0x012D: select(r.u16(0)); break;
    case 0x01F0: {
        freeObject(r.u16(0));
        break;
    }
    case 0x02FA: {   // CREATEPENINDIRECT
        Object o;
        o.type = Object::PenObj;
        const quint16 style = r.u16(0);
        o.pen = makePen(style, r.i16(2), colorRef(r.u32(6)), false);
        switch (style & 0x0f00) {
        case 0x0100: o.pen.cap = Qt::SquareCap; break;
        case 0x0200: o.pen.cap = Qt::FlatCap; break;
        default: break;
        }
        switch (style & 0xf000) {
        case 0x1000: o.pen.join = Qt::BevelJoin; break;
        case 0x2000: o.pen.join = Qt::MiterJoin; break;
        default: break;
        }
        addObject(o);
        break;
    }
    case 0x02FC: {   // CREATEBRUSHINDIRECT
        Object o;
        o.type = Object::BrushObj;
        o.brush = makeBrush(r.u16(0), colorRef(r.u32(2)), r.u16(6));
        addObject(o);
        break;
    }
    case 0x0142: {   // DIBCREATEPATTERNBRUSH
        Object o;
        o.type = Object::BrushObj;
        o.brush.color = averageColour(decoded([&] { return packedDib(r.sub(4, r.n - 4)); }));
        addObject(o);
        break;
    }
    case 0x01F9: {   // CREATEPATTERNBRUSH (old bitmap): grey
        Object o;
        o.type = Object::BrushObj;
        o.brush.color = QColor(Qt::gray);
        addObject(o);
        break;
    }
    case 0x02FB: {   // CREATEFONTINDIRECT
        Object o;
        o.type = Object::FontObj;
        // The 16-bit LOGFONT, widened to the 32-bit layout makeFont reads.
        QByteArray lf(28, '\0');
        auto put = [&lf](int at, qint32 v) { qToLittleEndian(v, lf.data() + at); };
        put(0, r.i16(0));
        put(4, r.i16(2));
        put(8, r.i16(4));
        put(12, r.i16(6));
        put(16, r.i16(8));
        for (int i = 0; i < 8; ++i)
            lf[20 + i] = char(r.u8(10 + i));
        lf += r.bytes(18, std::max<qsizetype>(0, std::min<qsizetype>(32, r.n - 18)));
        const Bytes b{reinterpret_cast<const uchar *>(lf.constData()), lf.size()};
        o.font = makeFont(b, false);
        addObject(o);
        break;
    }
    case 0x00F7: case 0x06FF: {   // CREATEPALETTE, CREATEREGION: take a slot
        Object o;
        o.type = Object::Other;
        addObject(o);
        break;
    }
    case 0x0214: dc.cur = QPointF(r.i16(2), r.i16(0)); break;   // MOVETO
    case 0x0213: {   // LINETO
        const QPointF p(r.i16(2), r.i16(0));
        QPainterPath path;
        path.moveTo(dc.cur);
        path.lineTo(p);
        dc.cur = p;
        paint(path, false, true);
        break;
    }
    case 0x0324: case 0x0325: {   // POLYGON, POLYLINE
        const QList<QPointF> pts = wpoints(r, 2, r.i16(0));
        QPainterPath path;
        addPoly(path, pts, fn == 0x0324);
        paint(path, fn == 0x0324, true);
        break;
    }
    case 0x0538: {   // POLYPOLYGON
        const int n = r.u16(0);
        QPainterPath path;
        qsizetype at = 2 + 2 * qsizetype(n);
        for (int i = 0; i < n; ++i) {
            const int cnt = r.u16(2 + 2 * i);
            addPoly(path, wpoints(r, at, cnt), true);
            at += qsizetype(cnt) * 4;
        }
        paint(path, true, true);
        break;
    }
    case 0x041B: case 0x0418: {   // RECTANGLE, ELLIPSE
        QPainterPath path;
        if (fn == 0x041B)
            path.addRect(wrect(r, 0).normalized());
        else
            path.addEllipse(wrect(r, 0).normalized());
        paint(path, true, true);
        break;
    }
    case 0x061C: {   // ROUNDRECT: height, width, rect
        QPainterPath path;
        path.addRoundedRect(wrect(r, 4).normalized(), r.i16(2) / 2.0, r.i16(0) / 2.0);
        paint(path, true, true);
        break;
    }
    case 0x0817: case 0x081A: case 0x0830: {   // ARC, PIE, CHORD
        const QPointF e(r.i16(2), r.i16(0)), s(r.i16(6), r.i16(4));
        const int kind = fn == 0x0830 ? 1 : fn == 0x081A ? 2 : 0;
        paint(arcPath(wrect(r, 8), s, e, kind), kind != 0, true);
        break;
    }
    case 0x041F: {   // SETPIXEL
        QPainterPath px;
        px.addRect(QRectF(r.i16(6), r.i16(4), 1, 1));
        fillWith(px, colorRef(r.u32(0)));
        break;
    }
    case 0x0521: {   // TEXTOUT: count, string, y, x
        const int n = r.i16(0);
        if (n <= 0)
            break;
        const qsizetype pad = (n + 1) & ~1;
        text(QPointF(r.i16(2 + pad + 2), r.i16(2 + pad)), ansi(r.bytes(2, n)), {}, 0, {});
        break;
    }
    case 0x0A32: {   // EXTTEXTOUT: y, x, count, options, [rect], string, [dx]
        const QPointF ref(r.i16(2), r.i16(0));
        const int n = r.i16(4);
        const quint16 options = r.u16(6);
        qsizetype at = 8;
        QRectF box;
        if (options & 6) {
            box = QRectF(QPointF(r.i16(at), r.i16(at + 2)), QPointF(r.i16(at + 4), r.i16(at + 6)));
            at += 8;
        }
        if (n <= 0)
            break;
        const QString s = ansi(r.bytes(at, n));
        at += (n + 1) & ~1;
        QList<double> dx;
        if (r.has(at, qsizetype(n) * 2))
            for (int i = 0; i < n; ++i)
                dx << r.i16(at + 2 * i);
        text(ref, s, dx, options, box);
        break;
    }
    case 0x0416: clipRect(wrect(r, 0), false); break;   // INTERSECTCLIPRECT
    case 0x0415: clipRect(wrect(r, 0), true); break;    // EXCLUDECLIPRECT
    case 0x012C:   // SELECTCLIPREGION: only "no clip" is understood
        if (r.u16(0) == 0) {
            dc.clipped = false;
            applyClip();
        }
        break;
    case 0x061D: {   // PATBLT: rop, height, width, y, x
        patBlt(r.u32(0), QRectF(r.i16(10), r.i16(8), r.i16(6), r.i16(4)));
        break;
    }
    case 0x0F43: {   // STRETCHDIB: rop, usage, srcH, srcW, ySrc, xSrc, destH, destW, yDest, xDest, DIB
        const QRectF dest(r.i16(20), r.i16(18), r.i16(16), r.i16(14));
        const QImage img = decoded([&] { return packedDib(r.sub(22, r.n - 22)); });
        QRectF src(r.i16(12), r.i16(10), r.i16(8), r.i16(6));
        if (!img.isNull())
            src.moveTop(img.height() - src.top() - src.height());
        bitmap(r.u32(0), img, dest, src);
        break;
    }
    case 0x0B41: case 0x0940: {   // DIBSTRETCHBLT, DIBBITBLT
        const bool stretch = fn == 0x0B41;
        const qsizetype params = stretch ? 10 : 8;   // words after the record header, with a bitmap
        const bool hasBitmap = words > 3 + params + 1;
        const quint32 rop = r.u32(0);
        QRectF dest, src;
        qsizetype dib;
        if (stretch) {
            // rop, srcH, srcW, ySrc, xSrc, [reserved], destH, destW, yDest, xDest
            const qsizetype k = hasBitmap ? 12 : 14;
            dest = QRectF(r.i16(k + 6), r.i16(k + 4), r.i16(k + 2), r.i16(k));
            src = QRectF(r.i16(10), r.i16(8), r.i16(6), r.i16(4));
            dib = 20;
        } else {
            // rop, ySrc, xSrc, [reserved], height, width, yDest, xDest
            const qsizetype k = hasBitmap ? 8 : 10;
            dest = QRectF(r.i16(k + 6), r.i16(k + 4), r.i16(k + 2), r.i16(k));
            src = QRectF(r.i16(6), r.i16(4), dest.width(), dest.height());
            dib = 16;
        }
        if (!hasBitmap) {
            patBlt(rop, dest);
            break;
        }
        const QImage img = decoded([&] { return packedDib(r.sub(dib, r.n - dib)); });
        bitmap(rop, img, dest, src);
        break;
    }
    case 0x0D33: {   // SETDIBTODEVICE: usage, scans, start, ySrc, xSrc, h, w, yDest, xDest, DIB
        const QRectF dest(r.i16(16), r.i16(14), r.i16(12), r.i16(10));
        image(decoded([&] { return packedDib(r.sub(18, r.n - 18)); }), dest);
        break;
    }
    default:
        break;   // escapes, palettes, regions…
    }
}

// --- the file as a whole --------------------------------------------------------------

struct Header {
    Kind kind = Kind::None;
    QRectF frame;          // device units; null = unknown
    QSizeF inches;         // natural size; empty = unknown
    QPointF pxPerMm{96 / 25.4, 96 / 25.4};
    double hairline = 1;   // device units
    qsizetype wmfStart = 0;
    QPointF wmfOrg;
    QSizeF wmfExt{1, 1};
};

Header readHeader(const Bytes &b)
{
    Header h;
    if (b.n >= 88 && b.u32(0) == 1 && b.u32(40) == 0x464D4520) {   // " EMF"
        h.kind = Kind::Emf;
        const QRectF bounds(QPointF(b.i32(8), b.i32(12)), QPointF(b.i32(16) + 1, b.i32(20) + 1));
        const QRectF frameMm(QPointF(b.i32(24) / 100.0, b.i32(28) / 100.0), QPointF(b.i32(32) / 100.0, b.i32(36) / 100.0));
        const double devW = b.i32(72), devH = b.i32(76), mmW = b.i32(80), mmH = b.i32(84);
        if (devW > 0 && devH > 0 && mmW > 0 && mmH > 0)
            h.pxPerMm = QPointF(devW / mmW, devH / mmH);
        if (frameMm.width() > 0 && frameMm.height() > 0) {
            h.frame = QRectF(frameMm.left() * h.pxPerMm.x(), frameMm.top() * h.pxPerMm.y(),
                             frameMm.width() * h.pxPerMm.x(), frameMm.height() * h.pxPerMm.y());
            h.inches = frameMm.size() / 25.4;
        } else if (bounds.width() > 1 && bounds.height() > 1) {
            h.frame = bounds;
            h.inches = QSizeF(bounds.width() / h.pxPerMm.x(), bounds.height() / h.pxPerMm.y()) / 25.4;
        }
        // Thin lines: one pixel of a 96 dpi screen.
        h.hairline = std::max(1.0, h.pxPerMm.x() * 25.4 / 96);
        return h;
    }
    qsizetype start = 0;
    QRectF placeable;
    double inch = 0;
    if (b.u32(0) == kPlaceableKey && b.n >= 22 + 18) {
        placeable = QRectF(QPointF(b.i16(6), b.i16(8)), QPointF(b.i16(10), b.i16(12)));
        inch = b.u16(14);
        start = 22;
    }
    const quint16 type = b.u16(start), hdrWords = b.u16(start + 2);
    if ((type != 1 && type != 2) || hdrWords != 9 || b.n < start + 18)
        return h;
    h.kind = Kind::Wmf;
    h.wmfStart = start;
    // The first window the file sets, before it draws anything.
    bool haveOrg = false, haveExt = false;
    QPointF org;
    QSizeF ext;
    qsizetype off = start + 18;
    for (int guard = 0; b.has(off, 6) && guard < 100000; ++guard) {
        const quint32 words = b.u32(off);
        const quint16 fn = b.u16(off + 4);
        if (words < 3 || fn == 0 || !b.has(off, qsizetype(words) * 2))
            break;
        if (fn == 0x020B && !haveExt) {
            org = QPointF(b.i16(off + 8), b.i16(off + 6));
            haveOrg = true;
        } else if (fn == 0x020C) {
            ext = QSizeF(b.i16(off + 8), b.i16(off + 6));
            haveExt = ext.width() != 0 && ext.height() != 0;
            if (haveExt)
                break;
        } else if ((fn & 0xff) >= 0x13 && fn != 0x0103 && fn != 0x0102 && fn != 0x0201 && fn != 0x0209 && fn != 0x0106
                   && fn != 0x012E && fn != 0x0104 && fn != 0x020D && fn != 0x020E && fn != 0x012D && fn != 0x01F0
                   && fn != 0x02FA && fn != 0x02FC && fn != 0x02FB && fn != 0x00F7 && fn != 0x0142 && fn != 0x01F9
                   && fn != 0x06FF && fn != 0x0234 && fn != 0x0035 && fn != 0x0626 && fn != 0x0107 && fn != 0x0127
                   && fn != 0x020F && fn != 0x0211 && fn != 0x0410 && fn != 0x0412) {
            break;   // a drawing record: the window is what it is
        }
        off += qsizetype(words) * 2;
    }
    Q_UNUSED(haveOrg);
    if (haveExt) {
        h.wmfOrg = org;
        h.wmfExt = ext;
        h.frame = QRectF(org, ext);
    } else if (!placeable.isNull()) {
        h.wmfOrg = placeable.topLeft();
        h.wmfExt = placeable.size();
        h.frame = placeable;
    }
    if (inch > 0 && !placeable.isNull())
        h.inches = QSizeF(std::abs(placeable.width()), std::abs(placeable.height())) / inch;
    if (!h.frame.isNull())
        h.hairline = std::max(std::abs(h.frame.width()), std::abs(h.frame.height())) / 400;
    return h;
}

bool play(const Bytes &b, const Header &h, QPainter *painter, const QRectF &target)
{
    QRectF frame = h.frame;
    double hairline = h.hairline;
    if (frame.isNull() || frame.width() == 0 || frame.height() == 0) {
        Player m(nullptr, h.kind);
        m.setMeasuring(true);
        m.setDevice(h.pxPerMm.x(), h.pxPerMm.y());
        m.setWmfDevice(h.wmfOrg, h.wmfExt);
        if (h.kind == Kind::Emf)
            m.playEmf(b);
        else
            m.playWmf(b, h.wmfStart);
        frame = m.measured();
        if (frame.isNull() || frame.width() <= 0 || frame.height() <= 0)
            return false;
        hairline = std::max(frame.width(), frame.height()) / 400;
    }
    painter->save();
    Player p(painter, h.kind);
    p.setDevice(h.pxPerMm.x(), h.pxPerMm.y());
    p.setWmfDevice(h.wmfOrg, h.wmfExt);
    p.setFrame(frame, target);
    p.setHairline(hairline);
    if (h.kind == Kind::Emf)
        p.playEmf(b);
    else
        p.playWmf(b, h.wmfStart);
    p.flushMask();
    painter->restore();
    return p.drawn() > 0;
}

Bytes bytesOf(const QByteArray &data)
{
    return Bytes{reinterpret_cast<const uchar *>(data.constData()), data.size()};
}

// QSvgGenerator's output without its root, title and description, ids prefixed.
QString svgBody(const QByteArray &doc, const QString &prefix)
{
    QString s = QString::fromUtf8(doc);
    const qsizetype root = s.indexOf(QLatin1String("<svg"));
    if (root < 0)
        return {};
    const qsizetype open = s.indexOf(QLatin1Char('>'), root);
    const qsizetype close = s.lastIndexOf(QLatin1String("</svg>"));
    if (open < 0 || close < open)
        return {};
    s = s.mid(open + 1, close - open - 1);
    static const QRegularExpression title(QStringLiteral("<title>[^<]*</title>\\s*|<desc>[^<]*</desc>\\s*"));
    s.remove(title);
    static const QRegularExpression ids(QStringLiteral("(id=\"|url\\(#|xlink:href=\"#)([A-Za-z_][\\w.-]*)"));
    s.replace(ids, QStringLiteral("\\1") + prefix + QStringLiteral("\\2"));
    // Groups repeat the font on every state change; only <text> needs it.
    static const QRegularExpression groupFont(QStringLiteral("\n(font-family=\"[^\"]*\" )?font-size=\"[^\"]*\" "
                                                             "font-weight=\"[^\"]*\" font-style=\"[^\"]*\" ?\n"));
    s.replace(groupFont, QStringLiteral("\n"));
    static const QRegularExpression emptyGroup(QStringLiteral("<g [^>]*>\\s*</g>\\s*"));
    s.remove(emptyGroup);
    return s.trimmed();
}

QTransform parseSvgTransform(const QString &t)
{
    QTransform total;
    static const QRegularExpression op(QStringLiteral("(matrix|translate|scale|rotate)\\s*\\(([^)]*)\\)"));
    auto it = op.globalMatch(t);
    while (it.hasNext()) {
        const auto m = it.next();
        QList<double> a;
        for (const QString &v : m.captured(2).split(QRegularExpression(QStringLiteral("[\\s,]+")), Qt::SkipEmptyParts))
            a << v.toDouble();
        QTransform x;
        const QString name = m.captured(1);
        if (name == QLatin1String("matrix") && a.size() == 6)
            x = QTransform(a[0], a[1], a[2], a[3], a[4], a[5]);
        else if (name == QLatin1String("translate") && !a.isEmpty())
            x = QTransform::fromTranslate(a[0], a.value(1, 0));
        else if (name == QLatin1String("scale") && !a.isEmpty())
            x = QTransform::fromScale(a[0], a.value(1, a[0]));
        else if (name == QLatin1String("rotate") && !a.isEmpty()) {
            if (a.size() == 3)
                x = QTransform::fromTranslate(-a[1], -a[2]) * QTransform().rotate(a[0]) * QTransform::fromTranslate(a[1], a[2]);
            else
                x.rotate(a[0]);
        }
        total = x * total;   // the rightmost operation applies first
    }
    return total;
}

QString attribute(const QString &tag, const QString &name)
{
    const QRegularExpression re(QStringLiteral("\\s%1\\s*=\\s*\"([^\"]*)\"").arg(QRegularExpression::escape(name)));
    const auto m = re.match(tag);
    return m.hasMatch() ? m.captured(1) : QString();
}

} // namespace

// --- public ------------------------------------------------------------------------------

Kind detect(const QByteArray &data) { return readHeader(bytesOf(data)).kind; }

QSizeF naturalSize(const QByteArray &data) { return readHeader(bytesOf(data)).inches; }

QImage bmpImage(const QByteArray &data)
{
    const Bytes b = bytesOf(data);
    if (b.n < 54 || b.d[0] != 'B' || b.d[1] != 'M')
        return {};
    const quint32 offBits = b.u32(10);
    const Bytes bmi = b.sub(14, qsizetype(offBits) - 14);
    if (bmi.u32(0) < 40 || bmi.u16(14) != 32 || bmi.u32(16) != 0 || !b.has(offBits, 1))
        return QImage::fromData(data, "BMP");
    const QImage img = dibImage(bmi, bmi.n, b.sub(offBits, b.n - offBits), Alpha::Straight);
    // Most 32-bit BMPs leave the fourth byte at 0: those have no alpha.
    bool hasAlpha = false;
    for (int y = 0; y < img.height() && !hasAlpha; ++y) {
        const QRgb *line = reinterpret_cast<const QRgb *>(img.constScanLine(y));
        for (int x = 0; x < img.width(); ++x)
            if (qAlpha(line[x])) {
                hasAlpha = true;
                break;
            }
    }
    return hasAlpha ? img : QImage::fromData(data, "BMP");
}

bool draw(const QByteArray &data, QPainter *painter, const QRectF &target)
{
    const Bytes b = bytesOf(data);
    const Header h = readHeader(b);
    if (h.kind == Kind::None || !painter)
        return false;
    return play(b, h, painter, target);
}

QString svgElements(const QByteArray &data, const QRectF &target, const QTransform &m, const QString &idPrefix)
{
    QBuffer buf;
    buf.open(QIODevice::WriteOnly);
    QSvgGenerator gen;
    gen.setOutputDevice(&buf);
    gen.setSize(QSize(1000, 1000));
    gen.setViewBox(QRectF(0, 0, 1000, 1000));
    QPainter p;
    if (!p.begin(&gen))
        return {};
    p.setTransform(m);
    const bool ok = draw(data, &p, target);
    p.end();
    if (!ok)
        return {};
    return svgBody(buf.data(), idPrefix);
}

QByteArray toSvg(const QByteArray &data, QSizeF size)
{
    if (size.isEmpty()) {
        const QSizeF in = naturalSize(data);
        size = in.isEmpty() ? QSizeF(96, 96) : in * 96;
    }
    const QString body = svgElements(data, QRectF(QPointF(0, 0), size));
    if (body.isEmpty())
        return {};
    return QStringLiteral("<svg xmlns=\"http://www.w3.org/2000/svg\" xmlns:xlink=\"http://www.w3.org/1999/xlink\" "
                          "width=\"%1\" height=\"%2\" viewBox=\"0 0 %1 %2\">\n%3\n</svg>\n")
        .arg(size.width())
        .arg(size.height())
        .arg(body)
        .toUtf8();
}

QString inlineMetafileImages(const QString &svg, int *unsupported)
{
    QString out;
    qsizetype pos = 0;
    int n = 0;
    for (;;) {
        qsizetype at = svg.indexOf(QLatin1String("data:image/"), pos);
        if (at < 0)
            break;
        const QStringView kind = QStringView(svg).mid(at + 11, 3);
        const bool bmp = kind == QLatin1String("bmp");
        if (kind != QLatin1String("emf") && kind != QLatin1String("wmf") && !bmp) {
            out += QStringView(svg).mid(pos, at + 11 - pos);
            pos = at + 11;
            continue;
        }
        // The <image …/> element around it.
        const qsizetype start = svg.lastIndexOf(QLatin1Char('<'), at);
        qsizetype end = svg.indexOf(QLatin1Char('>'), at);
        if (start < pos || end < 0)
            break;
        ++end;
        const QString tag = svg.mid(start, end - start);
        out += QStringView(svg).mid(pos, start - pos);
        pos = end;
        if (!tag.startsWith(QLatin1String("<image")) && !tag.startsWith(QLatin1String("<svg:image"))) {
            out += tag;
            continue;
        }
        // Both inside this tag: a tag without them must not borrow the next one's.
        qsizetype b64 = svg.indexOf(QLatin1String("base64,"), at);
        if (b64 >= end) b64 = -1;
        qsizetype quote = b64 > 0 ? svg.indexOf(QLatin1Char(svg.at(at - 1) == QLatin1Char('\'') ? '\'' : '"'), b64) : -1;
        if (quote >= end) quote = -1;
        QString elements;
        if (bmp && b64 > 0 && quote > b64) {
            // Qt's SVG renderer drops the alpha of 32-bit BMPs: PNG keeps it.
            const QImage img = bmpImage(QByteArray::fromBase64(svg.mid(b64 + 7, quote - b64 - 7).toLatin1()));
            QByteArray png;
            QBuffer buf(&png);
            buf.open(QIODevice::WriteOnly);
            if (!img.isNull() && img.save(&buf, "PNG")) {
                out += QStringView(tag).left(at - start);
                out += QStringLiteral("data:image/png;base64,") + QString::fromLatin1(png.toBase64());
                out += QStringView(svg).mid(quote, end - quote);
            } else {
                out += tag;
            }
            continue;
        }
        if (b64 > 0 && quote > b64) {
            const QByteArray data = QByteArray::fromBase64(svg.mid(b64 + 7, quote - b64 - 7).toLatin1());
            const QRectF r(attribute(tag, QStringLiteral("x")).toDouble(), attribute(tag, QStringLiteral("y")).toDouble(),
                           attribute(tag, QStringLiteral("width")).toDouble(), attribute(tag, QStringLiteral("height")).toDouble());
            elements = svgElements(data, r, parseSvgTransform(attribute(tag, QStringLiteral("transform"))),
                                   QStringLiteral("mf%1_").arg(++n));
        }
        if (elements.isEmpty()) {
            if (unsupported)
                ++*unsupported;
            continue;
        }
        out += QStringLiteral("<g>") + elements + QStringLiteral("</g>");
    }
    out += QStringView(svg).mid(pos);
    return out;
}

} // namespace netd::metafile
