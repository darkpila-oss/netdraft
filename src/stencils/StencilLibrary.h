// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QHash>
#include <QJsonObject>
#include <QList>
#include <QObject>
#include <QPointF>
#include <QSharedPointer>
#include <QSizeF>
#include <QStringList>
#include <QVariantMap>
#include <deque>

class QSvgRenderer;
class QImage;

namespace netd {

struct Stencil {
    QString fullId;              // "<library>/<stencil>"
    QString name;
    QString category;            // the group inside its library; empty = "General"
    QStringList keywords;
    QString description;
    QVariantMap metadata;        // free fields: Manufacturer, Model, Part number, U height…
    int order = 0;               // position inside the library
    QSizeF defaultSize{64, 64};
    QList<QPointF> ports;        // connection points, relative (0..1) to the bounds
    QStringList portNames;       // optional name per connection point: "1", "Gi1/0/1", "SFP+ 49"…
    QSharedPointer<QSvgRenderer> renderer;
    QByteArray svg;              // the SVG itself, to embed it in drawings
    QString library;             // library id
    QString file;                // user libraries: name of the SVG file, empty = "<stencil>.svg"
};

struct StencilLibraryInfo {
    QString id;
    QString name;
    QString dir;                 // folder; empty for shapes that came with a drawing
    bool user = false;           // in the user's library folder: can be changed
    bool embedded = false;       // only known from an open drawing
    QStringList groups;          // group order, including empty groups
};

// What can be edited about a shape from the Shapes panel.
struct StencilMeta {
    QString name;
    QString category;
    QStringList keywords;
    QString description;
    QVariantMap metadata;
};

// A group of the user's own choosing ("My groups" in the Shapes panel). It holds
// shapes from any library by id; the shapes stay where they are.
struct PersonalGroup {
    QString name;
    QStringList shapes;          // stencil full ids, in order
};

// Holds every loaded stencil library. A library is a folder (or Qt resource
// folder) with a library.json and one SVG per stencil. User libraries live in
// userLibrariesDir(); imported SVG/PNG files and Visio stencils are converted
// into this same format there.
class StencilLibrary : public QObject {
    Q_OBJECT
public:
    static StencilLibrary &instance();

    bool loadFolder(const QString &dir, QString *error = nullptr, bool user = false);
    void loadUserLibraries();
    static QString userLibrariesDir();

    const Stencil *find(const QString &fullId) const;
    // The best shape for a type text: an id, a shape name or keyword, or a
    // plain word such as router, switch, firewall, pc, access point, cloud.
    QString stencilForType(const QString &type) const;
    QList<const Stencil *> all() const;
    QList<StencilLibraryInfo> libraries() const { return m_libraries; }
    const StencilLibraryInfo *libraryInfo(const QString &id) const;
    bool isUserStencil(const QString &fullId) const;

    // Adds a shape to a user library (created when missing), writing the SVG and
    // library.json. Returns the new stencil id, or an empty string and *error.
    QString addToUserLibrary(const QString &libId, const QString &libName, const QString &name,
                             const QByteArray &svg, const QString &category = QString(),
                             const QList<QPointF> &ports = {}, QSizeF size = QSizeF(), QString *error = nullptr);
    QString addToUserLibrary(const QString &libId, const QString &libName, const Stencil &proto,
                             QString *error = nullptr);
    bool renameUserStencil(const QString &fullId, const QString &name, QString *error = nullptr);

    // Organising: name, group, keywords, description and metadata of a shape, and
    // the groups and shape order of a library. Your own libraries keep this in
    // their library.json; for the others it goes to an overrides file in your
    // data folder, so built-in and imported libraries can be organised too.
    bool updateStencil(const QString &fullId, const StencilMeta &meta, QString *error = nullptr);
    bool arrangeLibrary(const QString &libId, const QStringList &groups,
                        const QList<std::pair<QString, QString>> &shapes,   // fullId, group, in order
                        QString *error = nullptr);
    // Connection points drawn by hand on a shape (e.g. the ports of a switch).
    // Empty ports = the default four sides.
    bool setPorts(const QString &fullId, const QList<QPointF> &ports, const QStringList &names, QString *error = nullptr);
    static QList<QPointF> defaultPorts();
    QStringList groupsOf(const QString &libId) const;   // ordered, including empty and implicit groups
    QList<const Stencil *> stencilsOf(const QString &libId) const;   // in order
    void loadOverrides();
    static QString overridesPath();

    // Personal groups: kept in personalGroupsPath(), in the user's data folder.
    QList<PersonalGroup> personalGroups() const { return m_personal; }
    // Replaces every personal group (in this order). Empty names and repeated
    // shapes are dropped; groups with the same name are merged. Shapes that are
    // not loaded now (e.g. from a drawing that is closed) stay in their group.
    bool setPersonalGroups(const QList<PersonalGroup> &groups, QString *error = nullptr);
    // Adds shapes to a personal group, creating it when missing.
    bool addToPersonalGroup(const QString &group, const QStringList &fullIds, QString *error = nullptr);
    void loadPersonalGroups();
    static QString personalGroupsPath();
    static constexpr const char *kPersonalId = "@personal";   // the "library" of personal groups in the panel

    // Search: every word must match the name, group, keywords, description or
    // metadata; "field:value" matches that metadata field only (also group:, lib:).
    static bool matches(const Stencil &s, const QString &query, const QString &libraryName = {});
    bool removeUserStencil(const QString &fullId, QString *error = nullptr);

    // Shapes carried inside a drawing, so it opens the same on another computer.
    QJsonObject embedJson(const QString &fullId) const;
    bool isBuiltin(const QString &fullId) const;      // shipped with NetDraft
    void registerEmbedded(const QJsonObject &obj);   // no-op if the id is known

    // A raster picture wrapped in an SVG, so it can be a shape like any other.
    static QByteArray imageToSvg(const QImage &img);
    static QSizeF fitSize(QSizeF natural, qreal maxSide = 96, qreal minSide = 32);
    static QString slug(const QString &text);

    static constexpr const char *kMimeType = "application/x-netdraft-stencil";

signals:
    void changed();
    void portsChanged(const QString &fullId);

private:
    const Stencil *add(Stencil s);
    bool writeLibraryJson(const QString &libId, QString *error);
    bool persist(const QString &libId, QString *error);
    void applyOverride(Stencil &s) const;
    bool savePersonalGroups(QString *error);
    QList<PersonalGroup> m_personal;
    QJsonObject m_overrides;   // {"libraries": {id: {"groups": []}}, "stencils": {fullId: {...}}}

    std::deque<Stencil> m_store;          // stable addresses: items keep pointers
    QList<const Stencil *> m_order;
    QHash<QString, const Stencil *> m_index;
    QList<StencilLibraryInfo> m_libraries;
    int m_orderCounter = 0;
};

} // namespace netd
