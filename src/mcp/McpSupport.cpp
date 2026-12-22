// SPDX-License-Identifier: GPL-3.0-or-later
#include "mcp/McpSupport.h"
#include "canvas/AnnotationItem.h"
#include "canvas/DiagramScene.h"
#include "core/Csv.h"
#include "core/Exchange.h"
#include "stencils/StencilLibrary.h"

#include <QBuffer>
#include <QCoreApplication>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPainter>
#include <QPdfWriter>
#include <QSaveFile>
#include <QSvgGenerator>
#include <QSvgRenderer>
#include <QUndoStack>

#include <cstdio>
#include <iostream>
#include <string>

namespace netd {

static ShapeLookup libraryLookup()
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

McpHost baseMcpHost()
{
    McpHost h;
    h.shapes = [] {
        QList<ShapeEntry> out;
        for (const Stencil *s : StencilLibrary::instance().all()) {
            ShapeEntry e{s->fullId, s->name, s->category, s->library, s->keywords, s->defaultSize, s->portNames};
            for (const StencilLibraryInfo &lib : StencilLibrary::instance().libraries())
                if (lib.id == s->library) e.library = lib.name;
            out << e;
        }
        return out;
    };
    h.resolveShape = [](const QString &text) {
        const StencilLibrary &lib = StencilLibrary::instance();
        if (lib.find(text.trimmed())) return text.trimmed();
        return lib.stencilForType(text);
    };
    h.renderPage = [](const Drawing &d, int page) { return renderPagePng(d, page); };
    h.arrangeLabels = [](Document &page, const QStringList &linkIds) { return arrangePageLabels(page, linkIds); };
    h.textSize = [](const Annotation &a, qreal width) { return AnnotationItem::textBoxSize(a, width); };
    h.exportTo = [](const QString &format, const QString &path, const Drawing &d) {
        return exportDrawing(format, path, d);
    };
    return h;
}

// A page on an off-screen scene, for pictures.
struct OffscreenPage {
    QUndoStack undo;
    DiagramScene scene{&undo};
    explicit OffscreenPage(const Document &doc) { scene.loadDocument(doc); }
};

int arrangePageLabels(Document &page, const QStringList &linkIds)
{
    OffscreenPage p(page);
    const int moved = p.scene.arrangeLabels(linkIds);
    if (moved == 0)
        return 0;
    const Document laid = p.scene.toDocument();
    for (Link &l : page.links)
        for (const Link &n : laid.links)
            if (n.id == l.id) {
                l.labelT = n.labelT;
                l.labelSide = n.labelSide;
                l.fromIfAt = n.fromIfAt;
                l.toIfAt = n.toIfAt;
                break;
            }
    return moved;
}

QByteArray renderPagePng(const Drawing &d, int page)
{
    if (page < 0 || page >= d.pages.size())
        return {};
    OffscreenPage p(d.pages[page]);
    const QSizeF size = p.scene.printRect().size();
    if (size.isEmpty())
        return {};
    const qreal scale = std::min<qreal>(2.0, 1600.0 / std::max(size.width(), size.height()));
    QImage img((size * scale).toSize().expandedTo(QSize(1, 1)), QImage::Format_ARGB32);
    if (img.isNull())
        return {};
    img.fill(Qt::white);
    QPainter painter(&img);
    painter.setRenderHint(QPainter::Antialiasing);
    p.scene.renderPage(&painter, QRectF(img.rect()));
    painter.end();
    QByteArray png;
    QBuffer buf(&png);
    buf.open(QIODevice::WriteOnly);
    img.save(&buf, "PNG");
    return png;
}

static QString writeBytes(const QString &path, const QByteArray &data)
{
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly) || f.write(data) != data.size() || !f.commit())
        return QStringLiteral("Cannot write %1: %2").arg(path, f.errorString());
    return {};
}

QString exportDrawing(const QString &format, const QString &path, const Drawing &d, int page)
{
    if (path.isEmpty())
        return QStringLiteral("Give a path.");
    if (QFileInfo(path).isRelative())
        return QStringLiteral("Give an absolute path.");
    const QString f = format.toLower();
    if (f == QLatin1String("netd")) {
        QString err;
        return d.save(path, &err) ? QString() : err;
    }
    if (f == QLatin1String("drawio")) return writeBytes(path, exportDrawio(d, libraryLookup()));
    if (f == QLatin1String("vsdx")) {
        QString err;
        const QByteArray data = exportVsdx(d, libraryLookup(), &err);
        return data.isEmpty() ? err : writeBytes(path, data);
    }
    if (f == QLatin1String("containerlab"))
        return writeBytes(path, exportContainerlab(d, libraryLookup(), QFileInfo(path).fileName().section('.', 0, 0)).toUtf8());
    if (f == QLatin1String("gns3")) return writeBytes(path, exportGns3(d, libraryLookup(), QFileInfo(path).completeBaseName()));
    if (f == QLatin1String("notes")) return writeBytes(path, notesMarkdown(d).toUtf8());
    if (f == QLatin1String("netbox")) {
        if (!QDir().mkpath(path)) return QStringLiteral("Cannot create the folder %1").arg(path);
        for (const auto &[name, rows] : exportNetbox(d, libraryLookup(), d.title)) {
            const QString err = writeBytes(path + '/' + name, writeCsv(rows, ',').toUtf8());
            if (!err.isEmpty()) return err;
        }
        return {};
    }
    if (f == QLatin1String("png")) {
        const QByteArray png = renderPagePng(d, page);
        return png.isEmpty() ? QStringLiteral("The page cannot be drawn.") : writeBytes(path, png);
    }
    if (f == QLatin1String("svg")) {
        if (page < 0 || page >= d.pages.size()) return QStringLiteral("No such page.");
        OffscreenPage p(d.pages[page]);
        const QSizeF size = p.scene.printRect().size();
        QByteArray svg;
        QBuffer buf(&svg);
        buf.open(QIODevice::WriteOnly);
        QSvgGenerator gen;
        gen.setOutputDevice(&buf);
        gen.setSize(size.toSize());
        gen.setViewBox(QRectF(QPointF(), size));
        QPainter painter(&gen);
        p.scene.renderPage(&painter, QRectF(QPointF(), size));
        painter.end();
        return writeBytes(path, svg);
    }
    if (f == QLatin1String("pdf")) {
        QSaveFile file(path);
        if (!file.open(QIODevice::WriteOnly))
            return QStringLiteral("Cannot write %1: %2").arg(path, file.errorString());
        QPdfWriter writer(&file);
        writer.setResolution(150);
        writer.setCreator(QStringLiteral("NetDraft"));
        QPainter painter;
        bool first = true;
        for (const Document &doc : d.pages) {
            if (doc.isBackground) continue;
            OffscreenPage p(doc);
            const QSizeF size = p.scene.printRect().size();
            writer.setPageSize(QPageSize(size * 0.75, QPageSize::Point, QString(), QPageSize::ExactMatch));
            writer.setPageMargins(QMarginsF());
            if (first) {
                if (!painter.begin(&writer)) return QStringLiteral("Cannot write %1").arg(path);
                first = false;
            } else {
                writer.newPage();
            }
            const QRect target = painter.viewport();
            p.scene.renderPage(&painter, QRectF(target));
        }
        if ((!first && !painter.end()) || !file.commit())
            return QStringLiteral("Cannot write %1: %2").arg(path, file.errorString());
        return {};
    }
    return QStringLiteral("Unknown format %1").arg(format);
}

// --- stdio --------------------------------------------------------------------------

static void writeLine(const QJsonDocument &doc)
{
    const QByteArray out = doc.toJson(QJsonDocument::Compact) + '\n';
    std::fwrite(out.constData(), 1, size_t(out.size()), stdout);
    std::fflush(stdout);
}

int runMcpStdio(const QStringList &args)
{
    // Bridge to the server inside the open app (for clients that only run commands).
    const int connectAt = int(args.indexOf(QStringLiteral("--connect")));
    if (connectAt >= 0) {
        QString url = args.value(connectAt + 1);
        if (url.isEmpty() || url.startsWith('-'))
            url = QStringLiteral("http://127.0.0.1:%1/mcp").arg(kDefaultMcpPort);
        const QUrl parsedUrl(url, QUrl::StrictMode);
        const QString scheme = parsedUrl.scheme().toLower();
        if (!parsedUrl.isValid() || (scheme != QLatin1String("http") && scheme != QLatin1String("https"))
            || parsedUrl.host().isEmpty()) {
            std::fprintf(stderr, "netdraft-mcp: invalid --connect URL: %s\n", qPrintable(url));
            return 2;
        }
        // Token of the app's network access: --token <t>, or NETDRAFT_TOKEN.
        const int tokenAt = int(args.indexOf(QStringLiteral("--token")));
        const QByteArray token = tokenAt >= 0 ? args.value(tokenAt + 1).toUtf8() : qgetenv("NETDRAFT_TOKEN");
        QNetworkAccessManager net;
        QByteArray session;
        std::string line;
        while (std::getline(std::cin, line)) {
            if (line.empty()) continue;
            auto send = [&] {
                QNetworkRequest req{parsedUrl};
                req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
                req.setTransferTimeout(60000);
                req.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
                req.setRawHeader("Accept", "application/json, text/event-stream");
                if (!session.isEmpty()) req.setRawHeader("Mcp-Session-Id", session);
                if (!token.isEmpty()) req.setRawHeader("Authorization", "Bearer " + token);
                QNetworkReply *r = net.post(req, QByteArray::fromStdString(line));
                QEventLoop loop;
                QObject::connect(r, &QNetworkReply::finished, &loop, &QEventLoop::quit);
                loop.exec();
                return r;
            };
            QNetworkReply *reply = send();
            // The app was restarted and forgot the session: go on without it.
            if (!session.isEmpty() && reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() == 404) {
                reply->deleteLater();
                session.clear();
                reply = send();
            }
            if (reply->hasRawHeader("Mcp-Session-Id")) session = reply->rawHeader("Mcp-Session-Id");
            const QByteArray body = reply->readAll().trimmed();
            const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            const bool rpc = !body.isEmpty() && (body.startsWith('[') || body.contains("\"jsonrpc\""));
            if (status >= 400 || (reply->error() != QNetworkReply::NoError && !rpc)) {
                // Tell the client, if it was waiting for an answer.
                QString why;
                if (status == 401)
                    why = QStringLiteral("NetDraft at %1 refused the token: copy it again from AI → Connect an AI "
                                         "Assistant and set the NETDRAFT_TOKEN environment variable.").arg(url);
                else if (status >= 400)
                    why = QStringLiteral("NetDraft at %1 answered %2: %3").arg(url).arg(status).arg(QString::fromUtf8(body));
                else
                    why = QStringLiteral("NetDraft is not reachable at %1. Open NetDraft and turn on AI → Let AI "
                                         "Assistants Use NetDraft; from another computer, also turn on the local "
                                         "network in AI → Connect an AI Assistant. (%2)")
                              .arg(url, reply->errorString());
                const QJsonObject msg = QJsonDocument::fromJson(QByteArray::fromStdString(line)).object();
                if (msg.contains("id"))
                    writeLine(QJsonDocument(QJsonObject{{"jsonrpc", "2.0"}, {"id", msg.value("id")},
                                                        {"error", QJsonObject{{"code", -32000}, {"message", why}}}}));
            } else if (!body.isEmpty()) {
                writeLine(QJsonDocument::fromJson(body));
            }
            reply->deleteLater();
        }
        return 0;
    }

    Drawing drawing;
    QString path;
    McpHost host = baseMcpHost();
    host.name = QStringLiteral("NetDraft (files)");
    host.currentPage = [] { return 0; };
    host.filePath = [&path] { return path; };
    host.reset = [&path] { path.clear(); };
    // --root <folder>: open, save and export only inside that folder.
    const int rootAt = int(args.indexOf(QStringLiteral("--root")));
    if (rootAt >= 0) {
        const QString root = args.value(rootAt + 1);
        if (root.isEmpty() || root.startsWith('-')) {
            std::fputs("netdraft-mcp: --root needs a folder\n", stderr);
            return 2;
        }
        host.fileRoot = QFileInfo(root).absoluteFilePath();
    }
    host.open = [&](const QString &p, Drawing &loaded) -> QString {
        QString err;
        Drawing d;
        const QString suffix = QFileInfo(p).suffix().toLower();
        if (suffix == QLatin1String("drawio") || suffix == QLatin1String("dio") || suffix == QLatin1String("xml")) {
            QFile f(p);
            if (!f.open(QIODevice::ReadOnly)) return f.errorString();
            d = importDrawio(f.readAll(), [](const QString &s) { return StencilLibrary::instance().stencilForType(s); }, &err);
            if (d.pages.isEmpty()) return err;
            path.clear();   // saved as .netd under a new name
        } else {
            d = Drawing::load(p, &err);
            if (!err.isEmpty()) return err;
            path = QFileInfo(p).absoluteFilePath();
        }
        for (const QJsonObject &o : d.stencils)
            StencilLibrary::instance().registerEmbedded(o);
        loaded = std::move(d);
        return {};
    };
    host.save = [&](const QString &p, const Drawing &current) -> QString {
        const QString target = p.isEmpty() ? path : p;
        if (target.isEmpty()) return QStringLiteral("No file yet: give a path ending in .netd.");
        // Shapes that are not built in travel inside the file.
        Drawing out = current;
        out.stencils.clear();
        QSet<QString> seen;
        for (const Document &doc : out.pages)
            for (const Node &n : doc.nodes)
                if (!n.stencilId.startsWith(QLatin1String("generic/")) && !seen.contains(n.stencilId)) {
                    seen.insert(n.stencilId);
                    const QJsonObject o = StencilLibrary::instance().embedJson(n.stencilId);
                    if (!o.isEmpty()) out.stencils << o;
                }
        QString err;
        if (!out.save(target, &err)) return err;
        path = QFileInfo(target).absoluteFilePath();
        return {};
    };
    McpEngine engine(host);
    const bool readOnly = args.contains(QStringLiteral("--read-only"));   // look, never change or save
    QString first;
    for (int i = 1; i < args.size() && first.isEmpty(); ++i) {
        if (args[i] == QLatin1String("--root")) { ++i; continue; }   // its value is not a drawing
        if (!args[i].startsWith('-')) first = args[i];
    }
    if (!first.isEmpty() && !host.fileRoot.isEmpty()) {
        QString err;
        const QString inside = McpEngine::confinePath(host.fileRoot, first, &err);
        if (inside.isEmpty()) {
            std::fprintf(stderr, "netdraft-mcp: %s\n", qPrintable(err));
            return 1;
        }
        first = inside;
    }
    if (!first.isEmpty()) {
        const QString err = host.open(first, drawing);
        if (!err.isEmpty()) {
            std::fprintf(stderr, "netdraft-mcp: %s\n", qPrintable(err));
            if (QFileInfo::exists(first)) return 1;
            path = QFileInfo(first).absoluteFilePath();   // a new file, created on save
        }
    }
    std::string line;
    while (std::getline(std::cin, line)) {
        if (line.empty()) continue;
        QJsonParseError perr;
        const QJsonDocument in = QJsonDocument::fromJson(QByteArray::fromStdString(line), &perr);
        if (perr.error != QJsonParseError::NoError) {
            writeLine(QJsonDocument(QJsonObject{{"jsonrpc", "2.0"}, {"id", QJsonValue::Null},
                                                {"error", QJsonObject{{"code", -32700}, {"message", perr.errorString()}}}}));
            continue;
        }
        McpEngine::Change change;
        if (in.isArray()) {
            QJsonArray out;
            for (const QJsonValue &v : in.array()) {
                const QJsonObject r = engine.handle(v.toObject(), drawing, &change, readOnly);
                if (!r.isEmpty()) out.append(r);
            }
            if (!out.isEmpty()) writeLine(QJsonDocument(out));
        } else {
            const QJsonObject r = engine.handle(in.object(), drawing, &change, readOnly);
            if (!r.isEmpty()) writeLine(QJsonDocument(r));
        }
        if (!change.pages.isEmpty() && !change.summary.isEmpty())
            std::fprintf(stderr, "netdraft-mcp: %s\n", qPrintable(change.summary));
    }
    return 0;
}

} // namespace netd
