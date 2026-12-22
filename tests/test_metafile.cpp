// SPDX-License-Identifier: GPL-3.0-or-later
// EMF/WMF pictures: small files written record by record, drawn and checked
// pixel by pixel, directly, as SVG, and inside a Visio stencil.
#include "stencils/Metafile.h"
#include "stencils/VisioImport.h"

#include "miniz.h"

#include <QElapsedTimer>
#include <QImage>
#include <QPainter>
#include <QRandomGenerator>
#include <QSvgRenderer>
#include <QTest>
#include <QtEndian>

#include <cstring>

using namespace netd;

namespace {

struct Writer {
    QByteArray d;
    void u16(quint16 v)
    {
        char b[2];
        qToLittleEndian(v, b);
        d.append(b, 2);
    }
    void u32(quint32 v)
    {
        char b[4];
        qToLittleEndian(v, b);
        d.append(b, 4);
    }
    void i16(qint16 v) { u16(quint16(v)); }
    void i32(qint32 v) { u32(quint32(v)); }
};

// --- EMF --------------------------------------------------------------------------

struct Emf {
    QList<QByteArray> records;
    void rec(quint32 type, const QList<qint32> &args)
    {
        Writer w;
        w.u32(type);
        w.u32(quint32(8 + 4 * args.size()));
        for (qint32 a : args)
            w.i32(a);
        records << w.d;
    }
    // 100 × 100 device pixels at 100 dpi: one inch.
    QByteArray bytes() const
    {
        Writer h;
        h.u32(1);
        h.u32(88);
        for (qint32 v : {0, 0, 99, 99})   // bounds
            h.i32(v);
        for (qint32 v : {0, 0, 2540, 2540})   // frame, 0.01 mm
            h.i32(v);
        h.u32(0x464D4520);   // " EMF"
        h.u32(0x10000);
        h.u32(0);            // bytes, filled below
        h.u32(quint32(records.size() + 2));
        h.u16(4);
        h.u16(0);
        h.u32(0);
        h.u32(0);
        h.u32(0);
        h.i32(1000);   // reference device: 1000 × 1000 px…
        h.i32(1000);
        h.i32(254);    // …on 254 × 254 mm
        h.i32(254);
        QByteArray out = h.d;
        for (const QByteArray &r : records)
            out += r;
        Writer eof;
        for (quint32 v : {14u, 20u, 0u, 0u, 20u})
            eof.u32(v);
        out += eof.d;
        qToLittleEndian(quint32(out.size()), out.data() + 48);
        return out;
    }
};

QByteArray simpleEmf()
{
    Emf e;
    e.rec(39, {1, 0, 0x0000FF, 0});              // CREATEBRUSHINDIRECT 1: solid red
    e.rec(37, {1});                              // SELECTOBJECT
    e.rec(37, {qint32(0x80000008u)});            // NULL_PEN
    e.rec(43, {0, 0, 50, 100});                  // RECTANGLE: left half
    e.rec(38, {2, 0, 4, 0, 0xFF0000});           // CREATEPEN 2: blue, 4 wide
    e.rec(37, {2});
    e.rec(27, {60, 10});                         // MOVETOEX
    e.rec(54, {90, 10});                         // LINETO
    return e.bytes();
}

// --- WMF --------------------------------------------------------------------------

struct Wmf {
    QList<QByteArray> records;
    void rec(quint16 fn, const QList<qint16> &args, const QByteArray &tail = {})
    {
        Writer w;
        w.u32(quint32(3 + args.size() + tail.size() / 2));
        w.u16(fn);
        for (qint16 a : args)
            w.i16(a);
        records << w.d + tail;
    }
    // Placeable header: 200 × 100 units, 1440 to the inch.
    QByteArray bytes() const
    {
        Writer w;
        w.u32(0x9AC6CDD7);
        w.u16(0);
        for (qint16 v : {0, 0, 200, 100})
            w.i16(v);
        w.u16(1440);
        w.u32(0);
        w.u16(0);
        w.u16(1);    // memory metafile
        w.u16(9);    // header words
        w.u16(0x300);
        w.u32(0);
        w.u16(4);
        w.u32(0);
        w.u16(0);
        QByteArray out = w.d;
        for (const QByteArray &r : records)
            out += r;
        Writer eof;
        eof.u32(3);
        eof.u16(0);
        return out + eof.d;
    }
};

// A 2 × 2 24-bit DIB: red, green on top; blue, white below.
QByteArray dib2x2(QRgb tl, QRgb tr, QRgb bl, QRgb br)
{
    Writer w;
    w.u32(40);
    w.i32(2);
    w.i32(2);
    w.u16(1);
    w.u16(24);
    for (int i = 0; i < 6; ++i)
        w.u32(0);
    auto px = [&w](QRgb c) {
        w.d.append(char(qBlue(c)));
        w.d.append(char(qGreen(c)));
        w.d.append(char(qRed(c)));
    };
    px(bl);   // bottom row first
    px(br);
    w.d.append(2, '\0');
    px(tl);
    px(tr);
    w.d.append(2, '\0');
    return w.d;
}

QList<qint16> colour(QRgb c) { return {qint16(qRed(c) | (qGreen(c) << 8)), qint16(qBlue(c))}; }

// rop, usage, srcH, srcW, ySrc, xSrc, destH, destW, yDest, xDest, DIB
void stretchDib(Wmf &w, quint32 rop, QRect dest, const QByteArray &dib)
{
    w.rec(0x0F43, {qint16(rop & 0xffff), qint16(rop >> 16), 0, 2, 2, 0, 0, qint16(dest.height()), qint16(dest.width()),
                   qint16(dest.y()), qint16(dest.x())},
          dib);
}

QByteArray simpleWmf()
{
    Wmf w;
    w.rec(0x020B, {0, 0});                                       // SETWINDOWORG
    w.rec(0x020C, {100, 200});                                   // SETWINDOWEXT (y, x)
    w.rec(0x02FC, QList<qint16>{0} + colour(qRgb(0, 255, 0)) + QList<qint16>{0});   // brush 0: green
    w.rec(0x012D, {0});
    w.rec(0x02FA, QList<qint16>{5, 0, 0} + colour(0));                      // pen 1: PS_NULL
    w.rec(0x012D, {1});
    w.rec(0x0418, {100, 100, 0, 0});                             // ELLIPSE (bottom, right, top, left)
    stretchDib(w, 0x00CC0020, QRect(100, 0, 100, 100),
               dib2x2(qRgb(255, 0, 0), qRgb(0, 255, 0), qRgb(0, 0, 255), qRgb(255, 255, 255)));
    return w.bytes();
}

QImage drawn(const QByteArray &data, QSize size, QColor background = Qt::white)
{
    QImage img(size, QImage::Format_ARGB32);
    img.fill(background);
    QPainter p(&img);
    metafile::draw(data, &p, QRectF(QPointF(0, 0), size));
    p.end();
    return img;
}

QImage rendered(const QByteArray &svg, QSize size)
{
    QSvgRenderer r(svg);
    QImage img(size, QImage::Format_ARGB32);
    img.fill(Qt::white);
    QPainter p(&img);
    r.render(&p);
    p.end();
    return img;
}

QByteArray zip(const QList<std::pair<const char *, QByteArray>> &files)
{
    mz_zip_archive z;
    mz_zip_zero_struct(&z);
    mz_zip_writer_init_heap(&z, 0, 0);
    for (const auto &[name, data] : files)
        mz_zip_writer_add_mem(&z, name, data.constData(), size_t(data.size()), MZ_DEFAULT_COMPRESSION);
    void *buf = nullptr;
    size_t size = 0;
    mz_zip_writer_finalize_heap_archive(&z, &buf, &size);
    QByteArray out(static_cast<const char *>(buf), qsizetype(size));
    mz_zip_writer_end(&z);
    mz_free(buf);
    return out;
}

QColor at(const QImage &img, int x, int y) { return QColor(img.pixel(x, y)); }

} // namespace

class TestMetafile : public QObject {
    Q_OBJECT

private slots:
    void detectAndSize()
    {
        QCOMPARE(metafile::detect(simpleEmf()), metafile::Kind::Emf);
        QCOMPARE(metafile::detect(simpleWmf()), metafile::Kind::Wmf);
        QCOMPARE(metafile::detect("not a picture"), metafile::Kind::None);
        QCOMPARE(metafile::naturalSize(simpleEmf()), QSizeF(1, 1));
        QCOMPARE(metafile::naturalSize(simpleWmf()), QSizeF(200.0 / 1440, 100.0 / 1440));
    }

    void emf()
    {
        const QImage img = drawn(simpleEmf(), QSize(100, 100));
        QCOMPARE(at(img, 25, 50), QColor(Qt::red));
        QCOMPARE(at(img, 75, 50), QColor(Qt::white));
        QCOMPARE(at(img, 75, 10), QColor(Qt::blue));
        // Twice the size: the frame stretches onto the target.
        const QImage big = drawn(simpleEmf(), QSize(200, 200));
        QCOMPARE(at(big, 90, 100), QColor(Qt::red));
        QCOMPARE(at(big, 110, 100), QColor(Qt::white));
    }

    void emfMapMode()
    {
        // Logical units with y up: 1000 × 1000 onto the 100 × 100 px device.
        Emf e;
        e.rec(17, {8});                    // MM_ANISOTROPIC
        e.rec(9, {1000, -1000});           // window extent
        e.rec(10, {0, 1000});              // window origin
        e.rec(11, {100, 100});             // viewport extent
        e.rec(39, {1, 0, 0x0000FF, 0});
        e.rec(37, {1});
        e.rec(37, {qint32(0x80000008u)});
        e.rec(43, {0, 0, 1000, 500});      // the lower half
        const QImage img = drawn(e.bytes(), QSize(100, 100));
        QCOMPARE(at(img, 50, 75), QColor(Qt::red));
        QCOMPARE(at(img, 50, 25), QColor(Qt::white));
    }

    void emfWorldTransformAndPath()
    {
        Emf e;
        e.rec(39, {1, 0, 0x00FF00, 0});            // green
        e.rec(37, {1});
        e.rec(37, {qint32(0x80000008u)});
        // World transform: move everything 50 px right (eDx is a float).
        float dx = 50;
        qint32 dxBits;
        std::memcpy(&dxBits, &dx, 4);
        float one = 1;
        qint32 oneBits;
        std::memcpy(&oneBits, &one, 4);
        e.rec(35, {oneBits, 0, 0, oneBits, dxBits, 0});
        e.rec(59, {});                             // BEGINPATH
        e.rec(27, {0, 0});
        e.rec(54, {40, 0});
        e.rec(54, {40, 40});
        e.rec(54, {0, 40});
        e.rec(61, {});                             // CLOSEFIGURE
        e.rec(60, {});                             // ENDPATH
        e.rec(62, {0, 0, 0, 0});                   // FILLPATH
        const QImage img = drawn(e.bytes(), QSize(100, 100));
        QCOMPARE(at(img, 70, 20), QColor(Qt::green));
        QCOMPARE(at(img, 20, 20), QColor(Qt::white));
    }

    void wmf()
    {
        const QImage img = drawn(simpleWmf(), QSize(200, 100));
        QCOMPARE(at(img, 50, 50), QColor(Qt::green));     // the ellipse
        QCOMPARE(at(img, 3, 3), QColor(Qt::white));       // outside it
        QCOMPARE(at(img, 125, 25), QColor(Qt::red));      // the bitmap, top left
        QCOMPARE(at(img, 175, 25), QColor(Qt::green));
        QCOMPARE(at(img, 125, 75), QColor(Qt::blue));
        QCOMPARE(at(img, 175, 75), QColor(Qt::white));
    }

    void wmfMaskedBitmap()
    {
        // SRCAND with a mask (white = see-through), then SRCPAINT with the picture.
        Wmf w;
        w.rec(0x020B, {0, 0});
        w.rec(0x020C, {100, 100});
        const QRgb white = qRgb(255, 255, 255), black = qRgb(0, 0, 0), red = qRgb(255, 0, 0);
        stretchDib(w, 0x008800C6, QRect(0, 0, 100, 100), dib2x2(white, white, black, black));
        stretchDib(w, 0x00EE0086, QRect(0, 0, 100, 100), dib2x2(red, red, red, red));
        const QImage img = drawn(w.bytes(), QSize(100, 100), Qt::gray);
        QCOMPARE(at(img, 50, 25), QColor(Qt::gray));   // the page shows through
        QCOMPARE(at(img, 50, 75), QColor(Qt::red));
    }

    void svg()
    {
        const QByteArray svg = metafile::toSvg(simpleEmf(), QSizeF(100, 100));
        QVERIFY(svg.startsWith("<svg"));
        QVERIFY(QSvgRenderer(svg).isValid());
        const QImage img = rendered(svg, QSize(100, 100));
        QCOMPARE(at(img, 25, 50), QColor(Qt::red));
        QCOMPARE(at(img, 75, 50), QColor(Qt::white));

        const QImage w = rendered(metafile::toSvg(simpleWmf(), QSizeF(200, 100)), QSize(200, 100));
        QCOMPARE(at(w, 50, 50), QColor(Qt::green));
        QCOMPARE(at(w, 125, 75), QColor(Qt::blue));
    }

    void inlineImages()
    {
        // As librevenge writes a .vss picture: an <image> with the EMF inside.
        const QString in = QStringLiteral("<svg xmlns=\"http://www.w3.org/2000/svg\" xmlns:xlink=\"http://www.w3.org/1999/xlink\" "
                                          "width=\"200\" height=\"100\" viewBox=\"0 0 200 100\">"
                                          "<image x=\"100\" y=\"0\" width=\"100\" height=\"100\" "
                                          "xlink:href=\"data:image/emf;base64,%1\" />"
                                          "<image x=\"0\" y=\"0\" width=\"10\" height=\"10\" "
                                          "xlink:href=\"data:image/wmf;base64,AAAA\" /></svg>")
                               .arg(QString::fromLatin1(simpleEmf().toBase64()));
        int unsupported = 0;
        const QString out = metafile::inlineMetafileImages(in, &unsupported);
        QCOMPARE(unsupported, 1);   // the broken WMF, left out
        QVERIFY(!out.contains("data:image/emf"));
        QVERIFY(!out.contains("data:image/wmf"));
        const QImage img = rendered(out.toUtf8(), QSize(200, 100));
        QCOMPARE(at(img, 125, 50), QColor(Qt::red));
        QCOMPARE(at(img, 50, 50), QColor(Qt::white));
        QCOMPARE(at(img, 175, 50), QColor(Qt::white));
    }

    void visioStencilWithEmf()
    {
        // A .vssx master whose picture is an EMF: it must come out as a shape.
        const QByteArray master =
            "<?xml version='1.0' encoding='utf-8'?><MasterContents xmlns='http://schemas.microsoft.com/office/visio/2012/main' "
            "xmlns:r='http://schemas.openxmlformats.org/officeDocument/2006/relationships'><Shapes>"
            "<Shape ID='1' Type='Foreign'><Cell N='PinX' V='0.5'/><Cell N='PinY' V='0.5'/><Cell N='Width' V='1'/>"
            "<Cell N='Height' V='1'/><Cell N='ImgWidth' V='1'/><Cell N='ImgHeight' V='1'/>"
            "<ForeignData ForeignType='EnhMetaFile'><Rel r:id='rId1'/></ForeignData></Shape></Shapes></MasterContents>";
        const QByteArray file = zip(
            {{"visio/masters/masters.xml",
              "<?xml version='1.0'?><Masters xmlns:r='http://schemas.openxmlformats.org/officeDocument/2006/relationships'>"
              "<Master ID='1' NameU='Switch'><Rel r:id='rId1'/></Master></Masters>"},
             {"visio/masters/_rels/masters.xml.rels",
              "<?xml version='1.0'?><Relationships xmlns='http://schemas.openxmlformats.org/package/2006/relationships'>"
              "<Relationship Id='rId1' Target='master1.xml'/></Relationships>"},
             {"visio/masters/master1.xml", master},
             {"visio/masters/_rels/master1.xml.rels",
              "<?xml version='1.0'?><Relationships xmlns='http://schemas.openxmlformats.org/package/2006/relationships'>"
              "<Relationship Id='rId1' Target='../media/image1.emf'/></Relationships>"},
             {"visio/media/image1.emf", simpleEmf()}});
        const VisioImportResult r = importVisioStencilData(file);
        QVERIFY2(r.error.isEmpty(), qPrintable(r.error));
        QCOMPARE(r.skipped.size(), 0);
        QCOMPARE(r.shapes.size(), 1);
        QVERIFY(QSvgRenderer(r.shapes[0].svg).isValid());
        const QImage img = rendered(r.shapes[0].svg, QSize(96, 96));
        QCOMPARE(at(img, 20, 48), QColor(Qt::red));
        QCOMPARE(at(img, 76, 48), QColor(Qt::white));
    }

    void damagedFiles()
    {
        // Cut or scrambled files must neither crash nor hang.
        QRandomGenerator rng(1234);
        const QList<QByteArray> good = {simpleEmf(), simpleWmf()};
        for (int i = 0; i < 400; ++i) {
            QByteArray d = good[i % 2];
            if (i % 3 == 0)
                d.truncate(rng.bounded(int(d.size())));
            const int flips = 1 + rng.bounded(8);
            for (int k = 0; k < flips && !d.isEmpty(); ++k)
                d[rng.bounded(int(d.size()))] = char(rng.bounded(256));
            drawn(d, QSize(32, 32));
            metafile::svgElements(d, QRectF(0, 0, 32, 32));
        }
        QVERIFY(!metafile::draw(QByteArray(), nullptr, QRectF()));
        QVERIFY(metafile::toSvg("junk").isEmpty());
    }

    // R-015: small files made to keep NetDraft busy for minutes.
    void manyObjects()
    {
        Wmf w;
        for (int i = 0; i < 150000; ++i)
            w.rec(0x02FC, QList<qint16>{0} + QList<qint16>{0, 0, 0});   // CREATEBRUSHINDIRECT, never deleted
        QElapsedTimer t;
        t.start();
        drawn(w.bytes(), QSize(20, 20));
        QVERIFY2(t.elapsed() < 5000, qPrintable(QString::number(t.elapsed())));
    }

    void deletedSlotsAreUsedAgain()
    {
        Wmf w;
        w.rec(0x020B, {0, 0});
        w.rec(0x020C, {100, 200});
        w.rec(0x02FC, QList<qint16>{0, 0xFF, 0, 0});        // 0: red
        w.rec(0x02FC, QList<qint16>{0, 0xFF, 0, 0});        // 1: red
        w.rec(0x01F0, {0});                                 // delete 0 (twice: the second does nothing)
        w.rec(0x01F0, {0});
        w.rec(0x02FC, QList<qint16>{0, 0, 0xFF, 0});        // takes slot 0: blue (00BBGGRR)
        w.rec(0x012D, {0});
        w.rec(0x041B, {100, 200, 0, 0});                    // RECTANGLE
        const QColor c = at(drawn(w.bytes(), QSize(200, 100)), 100, 50);
        QVERIFY2(c.blue() > 200 && c.red() < 60, qPrintable(c.name()));
    }

    void textLongerThanItsRecord()
    {
        Emf e;
        // EXTTEXTOUTW that declares 90000 characters and has none.
        e.rec(84, {0, 0, 99, 99, 1, 0, 0, 10, 10, 90000, 76, 0, 0, 0, 99, 99, 0});
        // GRADIENTFILL that declares 90000 points and triangles.
        e.rec(118, {0, 0, 99, 99, 90000, 90000, 2});
        drawn(e.bytes(), QSize(50, 50));
        metafile::toSvg(e.bytes());
    }
};

QTEST_MAIN(TestMetafile)
#include "test_metafile.moc"
