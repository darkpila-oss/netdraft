// SPDX-License-Identifier: GPL-3.0-or-later
// File → Export / Import: other tools (draw.io, Visio, containerlab, GNS3,
// NetBox), all notes, all pages as pictures.
#include "app/MainWindow.h"
#include "stencils/VisioImport.h"
#include "canvas/DiagramScene.h"
#include "canvas/DiagramView.h"
#include "core/Csv.h"
#include "core/Exchange.h"
#include "core/McpEngine.h"
#include "stencils/StencilLibrary.h"

#include <QApplication>
#include <QBuffer>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QImage>
#include <QInputDialog>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QPainter>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStatusBar>
#include <QSvgGenerator>
#include <QSvgRenderer>
#include <QTimer>
#include <QUndoStack>
#include <algorithm>
#include <cmath>

namespace netd {

ShapeLookup MainWindow::shapeLookup() const
{
    return [](const QString &id) {
        ShapeInfo s;
        const Stencil *st = StencilLibrary::instance().find(id);
        if (!st)
            return s;
        s.name = st->name;
        s.group = st->category;
        s.svg = st->svg;
        s.ports = st->ports;
        if (st->renderer && st->renderer->isValid()) {
            // Twice the shape's size, for a sharp picture when zoomed in.
            const QSize px = (st->defaultSize * 2).toSize().expandedTo(QSize(64, 64));
            QImage img(px, QImage::Format_ARGB32);
            img.fill(Qt::transparent);
            QPainter p(&img);
            p.setRenderHint(QPainter::Antialiasing);
            st->renderer->render(&p, QRectF(QPointF(), px));
            p.end();
            QBuffer buf(&s.png);
            buf.open(QIODevice::WriteOnly);
            img.save(&buf, "PNG");
        }
        return s;
    };
}

QString MainWindow::exportBaseName() const
{
    if (!m_path.isEmpty())
        return QFileInfo(m_path).completeBaseName();
    return m_title.isEmpty() ? tr("network") : safeFileName(m_title);
}

static bool writeFile(QWidget *parent, const QString &title, const QString &path, const QByteArray &data)
{
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly) || f.write(data) != data.size() || !f.commit()) {
        QMessageBox::warning(parent, title, QObject::tr("Cannot write %1:\n%2").arg(path, f.errorString()));
        return false;
    }
    return true;
}

static QString withSuffix(QString path, const QString &suffix)
{
    if (QFileInfo(path).suffix().isEmpty())
        path += '.' + suffix;
    return path;
}

void MainWindow::buildExchangeMenu(QMenu *file, QAction *before)
{
    auto *exp = new QMenu(tr("E&xport"), file);
    auto add = [this](QMenu *m, const QString &text, auto fn, const QString &tip = {}) {
        QAction *a = m->addAction(text);
        a->setToolTip(tip);
        a->setStatusTip(tip);
        connect(a, &QAction::triggered, this, fn);
        return a;
    };
    QAction *img = add(exp, tr("Current Page as PNG / SVG…"), &MainWindow::exportImage);
    img->setShortcut(QKeySequence(tr("Ctrl+E")));
    add(exp, tr("All Pages as PNG / SVG…"), &MainWindow::exportAllImages,
        tr("One picture per page, in a folder"));
    QAction *pdf = add(exp, tr("PDF (All Pages)…"), &MainWindow::exportPdf);
    pdf->setShortcut(QKeySequence(tr("Ctrl+Shift+E")));
    exp->addSeparator();
    add(exp, tr("All Notes as Markdown…"), &MainWindow::exportNotesMarkdown,
        tr("Every note of every device and link in one document"));
    add(exp, tr("All Notes as Files…"), &MainWindow::exportNotesFolder,
        tr("One text file per note (e.g. one config per device), in a folder"));
    exp->addSeparator();
    add(exp, tr("draw.io / diagrams.net…"), &MainWindow::exportDrawioFile,
        tr("Opens in draw.io and diagrams.net; fields and notes come back if you import it again"));
    add(exp, tr("Visio (.vsdx)…"), &MainWindow::exportVsdxFile,
        tr("Devices as pictures with Shape Data, links as glued connectors"));
    exp->addSeparator();
    add(exp, tr("containerlab Topology…"), &MainWindow::exportContainerlabFile,
        tr("A .clab.yml lab with a node per device and a link per cable"));
    add(exp, tr("GNS3 Project…"), &MainWindow::exportGns3File, tr("A .gns3 project with the same topology"));
    add(exp, tr("NetBox Import (CSV)…"), &MainWindow::exportNetboxFiles,
        tr("CSV files for NetBox bulk import: sites, types, devices, interfaces, IPs, cables"));

    auto *imp = new QMenu(tr("&Import"), file);
    add(imp, tr("draw.io / diagrams.net…"), &MainWindow::importDrawioFile,
        tr("Open a .drawio file as a new NetDraft drawing"));
    add(imp, tr("Visio Drawing…"), &MainWindow::importVisioFile,
        visioBinarySupported() ? tr("Open a Visio drawing (.vsdx, or .vsd from older Visio) as a new NetDraft drawing")
                               : tr("Open a Visio drawing (.vsdx) as a new NetDraft drawing"));
    QAction *csv = imp->addAction(tr("Devices and Links from CSV…"));
    connect(csv, &QAction::triggered, this, &MainWindow::importFromCsv);

    file->insertMenu(before, imp);
    file->insertMenu(before, exp);
}

void MainWindow::exportAllImages()
{
    const QString dir = QFileDialog::getExistingDirectory(this, tr("Export all pages to folder"));
    if (dir.isEmpty())
        return;
    QStringList formats{tr("PNG pictures"), tr("SVG drawings")};
    bool ok = false;
    const QString fmt = QInputDialog::getItem(this, tr("Export all pages"), tr("Format:"), formats, 0, false, &ok);
    if (!ok)
        return;
    const bool svg = fmt == formats[1];
    const QString base = exportBaseName();
    int count = 0;
    for (int i = 0; i < m_pages.size(); ++i) {
        DiagramScene *s = m_pages[i].scene;
        if (s->pageInfo().isBackground)
            continue;
        const QString name = s->pageInfo().pageName.isEmpty() ? tr("Page %1").arg(i + 1) : s->pageInfo().pageName;
        const QString path = dir + '/' + safeFileName(base + QStringLiteral(" - ") + name) + (svg ? ".svg" : ".png");
        const QSizeF size = s->printRect().size();
        if (svg) {
            QSvgGenerator gen;
            gen.setFileName(path);
            gen.setSize(size.toSize());
            gen.setViewBox(QRectF(QPointF(0, 0), size));
            gen.setTitle(name);
            QPainter p(&gen);
            s->renderPage(&p, QRectF(QPointF(0, 0), size));
        } else {
            const qreal scale = std::min(2.0, std::sqrt(100e6 / std::max(1.0, size.width() * size.height())));
            QImage img((size * scale).toSize().expandedTo(QSize(1, 1)), QImage::Format_ARGB32);
            if (img.isNull()) {
                QMessageBox::warning(this, tr("Export all pages"), tr("Cannot write %1").arg(path));
                return;
            }
            img.fill(Qt::white);
            QPainter p(&img);
            p.setRenderHint(QPainter::Antialiasing);
            s->renderPage(&p, QRectF(img.rect()));
            p.end();
            if (!img.save(path)) {
                QMessageBox::warning(this, tr("Export all pages"), tr("Cannot write %1").arg(path));
                return;
            }
        }
        ++count;
    }
    statusBar()->showMessage(tr("Exported %1 page(s) to %2").arg(count).arg(dir), 4000);
}

void MainWindow::exportNotesMarkdown()
{
    const Drawing d = drawing(false);
    QString path = QFileDialog::getSaveFileName(this, tr("Export all notes"), exportBaseName() + tr(" - notes.md"),
                                                tr("Markdown (*.md);;Text (*.txt)"));
    if (path.isEmpty())
        return;
    path = withSuffix(path, "md");
    if (writeFile(this, tr("Export all notes"), path, notesMarkdown(d).toUtf8()))
        statusBar()->showMessage(tr("Exported %1").arg(path), 4000);
}

void MainWindow::exportNotesFolder()
{
    const Drawing d = drawing(false);
    const QMap<QString, QByteArray> files = notesFiles(d);
    if (files.isEmpty()) {
        QMessageBox::information(this, tr("Export all notes"), tr("This drawing has no notes yet."));
        return;
    }
    const QString dir = QFileDialog::getExistingDirectory(this, tr("Export all notes to folder"));
    if (dir.isEmpty())
        return;
    for (auto it = files.cbegin(); it != files.cend(); ++it) {
        QString err;
        const QString path = McpEngine::confinePath(dir, it.key(), &err, false);
        if (path.isEmpty()) {
            QMessageBox box(QMessageBox::Warning, tr("Export all notes"), err, QMessageBox::Ok, this);
            box.setTextFormat(Qt::PlainText);
            box.exec();
            return;
        }
        QDir().mkpath(QFileInfo(path).absolutePath());
        if (!writeFile(this, tr("Export all notes"), path, it.value()))
            return;
    }
    statusBar()->showMessage(tr("Exported %1 note(s) to %2").arg(files.size()).arg(dir), 4000);
}

void MainWindow::exportDrawioFile()
{
    QString path = QFileDialog::getSaveFileName(this, tr("Export for draw.io"), exportBaseName() + ".drawio",
                                                tr("draw.io diagram (*.drawio);;XML (*.xml)"));
    if (path.isEmpty())
        return;
    path = withSuffix(path, "drawio");
    if (writeFile(this, tr("Export for draw.io"), path, exportDrawio(drawing(false), shapeLookup())))
        statusBar()->showMessage(tr("Exported %1").arg(path), 4000);
}

void MainWindow::exportVsdxFile()
{
    QString path = QFileDialog::getSaveFileName(this, tr("Export for Visio"), exportBaseName() + ".vsdx",
                                                tr("Visio drawing (*.vsdx)"));
    if (path.isEmpty())
        return;
    path = withSuffix(path, "vsdx");
    QString err;
    const QByteArray data = exportVsdx(drawing(false), shapeLookup(), &err);
    if (data.isEmpty()) {
        QMessageBox::warning(this, tr("Export for Visio"), err);
        return;
    }
    if (writeFile(this, tr("Export for Visio"), path, data))
        statusBar()->showMessage(tr("Exported %1").arg(path), 4000);
}

void MainWindow::exportContainerlabFile()
{
    QString path = QFileDialog::getSaveFileName(this, tr("Export containerlab topology"),
                                                exportBaseName() + ".clab.yml", tr("containerlab topology (*.clab.yml *.yml *.yaml)"));
    if (path.isEmpty())
        return;
    path = withSuffix(path, "yml");
    QString lab = QFileInfo(path).fileName();
    lab = lab.left(lab.indexOf('.'));
    if (writeFile(this, tr("Export containerlab topology"), path,
                  exportContainerlab(drawing(false), shapeLookup(), lab).toUtf8()))
        statusBar()->showMessage(tr("Exported %1. Check kinds and images before deploying.").arg(path), 6000);
}

void MainWindow::exportGns3File()
{
    QString path = QFileDialog::getSaveFileName(this, tr("Export GNS3 project"), exportBaseName() + ".gns3",
                                                tr("GNS3 project (*.gns3)"));
    if (path.isEmpty())
        return;
    path = withSuffix(path, "gns3");
    if (writeFile(this, tr("Export GNS3 project"), path,
                  exportGns3(drawing(false), shapeLookup(), QFileInfo(path).completeBaseName())))
        statusBar()->showMessage(tr("Exported %1. Give the QEMU nodes an image in GNS3.").arg(path), 6000);
}

void MainWindow::exportNetboxFiles()
{
    bool ok = false;
    const QString site = QInputDialog::getText(this, tr("Export for NetBox"),
                                               tr("NetBox site for these devices (created if missing):"),
                                               QLineEdit::Normal, m_title.isEmpty() ? exportBaseName() : m_title, &ok);
    if (!ok)
        return;
    const QString dir = QFileDialog::getExistingDirectory(this, tr("Export for NetBox: choose a folder"));
    if (dir.isEmpty())
        return;
    const auto files = exportNetbox(drawing(false), shapeLookup(), site);
    QString readme = tr("NetBox import made by NetDraft.\n\n"
                        "Import the files in their order (1 to 8) with Import in each NetBox list:\n");
    for (const auto &[name, rows] : files) {
        // NetBox reads comma-separated UTF-8 with a header row.
        if (!writeFile(this, tr("Export for NetBox"), dir + '/' + name, writeCsv(rows, ',').toUtf8()))
            return;
        readme += QStringLiteral("  %1  (%2 rows)\n").arg(name).arg(rows.size() - 1);
    }
    readme += tr("\nSites, manufacturers, roles and device types that already exist in NetBox can be skipped. "
                 "Interfaces of device types with templates may already exist: remove those rows if NetBox "
                 "reports duplicates.\n");
    writeFile(this, tr("Export for NetBox"), dir + "/README.txt", readme.toUtf8());
    statusBar()->showMessage(tr("Exported %1 NetBox file(s) to %2").arg(files.size()).arg(dir), 6000);
}

QString MainWindow::stencilForDrawioStyle(const QString &text) const
{
    static const QRegularExpression own(QStringLiteral("netdraftStencil=([^;\\s]+)"));
    const auto m = own.match(text);
    if (m.hasMatch() && StencilLibrary::instance().find(m.captured(1)))
        return m.captured(1);
    static const QRegularExpression split(QStringLiteral("[^a-z0-9]+"));
    const QStringList tokens = text.toLower().split(split, Qt::SkipEmptyParts);
    static const QStringList network{"router", "routers", "switch", "switches", "firewall", "firewalls", "server",
                                     "servers", "cloud", "internet", "laptop", "pc", "desktop", "workstation",
                                     "computer", "wireless", "wifi", "accesspoint", "access", "nas", "storage",
                                     "printer", "phone", "gateway", "modem", "hub", "l3", "l2"};
    QString hit;
    for (const QString &t : tokens)
        if (network.contains(t)) {
            hit = t;
            break;
        }
    const bool picture = text.contains(QLatin1String("shape=image")) || text.contains(QLatin1String("mxgraph.cisco"))
        || text.contains(QLatin1String("mxgraph.network")) || text.contains(QLatin1String("mxgraph.aws"))
        || text.contains(QLatin1String("mxgraph.azure"));
    if (hit.isEmpty() && !picture)
        return {};
    if (hit == "access" || hit == "wireless" || hit == "wifi" || hit == "accesspoint") hit = "access point";
    if (hit == "computer" || hit == "workstation" || hit == "desktop" || hit == "phone" || hit == "printer") hit = "pc";
    if (hit == "nas" || hit == "storage") hit = "server";
    if (hit == "gateway" || hit == "modem" || hit == "l3") hit = "router";
    if (hit == "hub" || hit == "l2") hit = "switch";
    if (hit == "internet") hit = "cloud";
    return stencilForType(hit.isEmpty() ? QStringLiteral("server") : hit);
}

void MainWindow::importDrawioFile()
{
    if (!maybeSave())
        return;
    const QString path = QFileDialog::getOpenFileName(this, tr("Import draw.io diagram"), {},
                                                      tr("draw.io diagrams (*.drawio *.xml *.dio);;All files (*)"));
    if (!path.isEmpty())
        importDrawioPath(path);
}

bool MainWindow::importDrawioPath(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        QMessageBox::warning(this, tr("Import draw.io diagram"), f.errorString());
        return false;
    }
    QString err;
    Drawing d = importDrawio(f.readAll(), [this](const QString &s) { return stencilForDrawioStyle(s); }, &err);
    if (d.pages.isEmpty()) {
        QMessageBox::warning(this, tr("Import draw.io diagram"), tr("Cannot read %1:\n%2").arg(path, err));
        return false;
    }
    d.title = QFileInfo(path).completeBaseName();
    setDrawing(d);
    m_path.clear();   // saving asks for a .netd name
    m_title = d.title;
    updateTitle();
    QTimer::singleShot(0, m_view, &DiagramView::zoomToFit);
    int devices = 0, links = 0;
    for (const Document &p : d.pages) {
        devices += int(p.nodes.size());
        links += int(p.links.size());
    }
    statusBar()->showMessage(tr("Imported %1 page(s), %2 device(s), %3 link(s) from draw.io")
                                 .arg(d.pages.size()).arg(devices).arg(links), 6000);
    return true;
}

void MainWindow::importVisioFile()
{
    if (!maybeSave())
        return;
    const QString filter = visioBinarySupported() ? tr("Visio drawings (*.vsdx *.vsd);;All files (*)")
                                                  : tr("Visio drawings (*.vsdx);;All files (*)");
    const QString path = QFileDialog::getOpenFileName(this, tr("Import Visio drawing"), {}, filter);
    if (!path.isEmpty())
        importVisioPath(path);
}

bool MainWindow::importVisioPath(const QString &path)
{
    QApplication::setOverrideCursor(Qt::WaitCursor);
    VisioDrawingResult r = importVisioDrawingFile(path);
    QApplication::restoreOverrideCursor();
    if (r.drawing.pages.isEmpty()) {
        QMessageBox::warning(this, tr("Import Visio drawing"), tr("Cannot read %1:\n%2").arg(path, r.error));
        return false;
    }
    r.drawing.title = QFileInfo(path).completeBaseName();
    setDrawing(r.drawing);
    m_path.clear();   // saving asks for a .netd name
    m_title = r.drawing.title;
    updateTitle();
    QTimer::singleShot(0, m_view, &DiagramView::zoomToFit);
    int devices = 0, links = 0;
    for (const Document &p : r.drawing.pages) {
        devices += int(p.nodes.size());
        links += int(p.links.size());
    }
    statusBar()->showMessage(tr("Imported %1 page(s), %2 shape(s), %3 link(s) from Visio")
                                 .arg(r.drawing.pages.size()).arg(devices).arg(links), 6000);
    if (!r.warnings.isEmpty()) {
        QStringList shown = r.warnings.mid(0, 12);
        if (r.warnings.size() > shown.size())
            shown << tr("…and %1 more").arg(r.warnings.size() - shown.size());
        QMessageBox::information(this, tr("Import Visio drawing"),
                                 tr("Some parts of the drawing were not brought over:") + QStringLiteral("\n\n• ")
                                     + shown.join(QStringLiteral("\n• ")));
    }
    return true;
}

} // namespace netd
