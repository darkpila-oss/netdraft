// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/Document.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QSet>
#include <QSizeF>
#include <QStringList>
#include <functional>

// The Model Context Protocol tools of NetDraft, on a Drawing. The same engine
// serves the server inside the open app (changes go to the pages on screen,
// undoable) and the stand-alone server that works on .netd files.

namespace netd {

struct ShapeEntry {
    QString id;
    QString name;
    QString group;
    QString library;
    QStringList keywords;
    QSizeF size{64, 64};
    QStringList portNames;
};

struct McpHost {
    QString name = QStringLiteral("NetDraft");   // shown to the client
    // Shapes that can be placed.
    std::function<QList<ShapeEntry>()> shapes;
    // A shape id for free text: "router", "Catalyst 9300", "generic/switch"…
    std::function<QString(const QString &)> resolveShape;
    // The page to use when a tool doesn't say (the one on screen in the app).
    std::function<int()> currentPage;
    // PNG of a page (empty: not available).
    std::function<QByteArray(const Drawing &, int page)> renderPage;
    // Write an export: format, path, drawing. Returns an error text or empty.
    std::function<QString(const QString &format, const QString &path, const Drawing &)> exportTo;
    // Moves the labels and interface names of the links `linkIds` (all when
    // empty) of a page so they don't overlap; returns how many links changed.
    // Needs text measurements, so the GUI side provides it (null: not available).
    std::function<int(Document &page, const QStringList &linkIds)> arrangeLabels;
    // Size of the box that shows all the text of a text box or callout: on as
    // few lines as possible for width <= 0, else wrapped at that width. Also a
    // text measurement (null: boxes keep their size).
    std::function<QSizeF(const Annotation &a, qreal width)> textSize;
    // App only: selection and showing an item.
    std::function<QStringList()> selection;
    std::function<void(int page, const QStringList &ids)> select;
    // File mode only: open/save/new. Null in the app.
    std::function<QString(const QString &path, Drawing &out)> open;       // error or empty
    std::function<QString(const QString &path, const Drawing &in)> save;  // error or empty
    // App only: save the open file where it is, never elsewhere and without
    // dialogs. Returns an error or empty, and the message for the assistant in `done`.
    std::function<QString(QString *done)> saveOpenFile;
    std::function<QString()> filePath;
    std::function<void()> reset;                         // new drawing: forget the file
    // When set, export, open_file and save_file only reach files inside this
    // folder (relative paths are taken from it). Made if missing.
    QString fileRoot;
};

class McpEngine {
public:
    explicit McpEngine(McpHost host) : m_host(std::move(host)) {}

    // One JSON-RPC message in, the response out (empty object for notifications).
    // `drawing` is read and changed in place; changedPages lists pages whose
    // content changed, pagesAdded tells that pages were appended.
    struct Change {
        QSet<int> pages;
        bool structure = false;   // pages added, renamed or a file opened
        QString summary;          // "add_device SW1", for the status bar
    };
    // readOnly: the client may only look (tools that do not change the drawing
    // or write files, plus select); the others are not listed and are refused.
    QJsonObject handle(const QJsonObject &message, Drawing &drawing, Change *change, bool readOnly = false);

    QJsonArray tools(bool readOnly = false) const;
    static bool allowedReadOnly(const QJsonObject &tool);
    QJsonObject callTool(const QString &name, const QJsonObject &args, Drawing &d, Change *change);

    static QString protocolVersion(const QString &requested);

    // `path` inside `root` (relative paths start there; links including dangling
    // symlinks are resolved), or empty with an error text when it would land outside.
    static QString confinePath(const QString &root, const QString &path, QString *error, bool createRoot = true);

private:
    McpHost m_host;
};

} // namespace netd
