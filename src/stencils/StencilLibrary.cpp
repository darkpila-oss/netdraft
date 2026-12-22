// SPDX-License-Identifier: GPL-3.0-or-later
#include <QCoreApplication>
#include "stencils/StencilLibrary.h"
#include "core/Layout.h"

#include <QBuffer>
#include <algorithm>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QSvgRenderer>

namespace netd {

namespace {
// Names and groups of the built-in library (resources/stencils/generic/library.json),
// so that the translation tools find them. Keep in step with library.json.
[[maybe_unused]] const char *const kBuiltinStrings[] = {
    QT_TRANSLATE_NOOP("Stencils", "Generic network"),
    QT_TRANSLATE_NOOP("Stencils", "Network"),
    QT_TRANSLATE_NOOP("Stencils", "Security"),
    QT_TRANSLATE_NOOP("Stencils", "Wireless"),
    QT_TRANSLATE_NOOP("Stencils", "Servers"),
    QT_TRANSLATE_NOOP("Stencils", "Storage and data center"),
    QT_TRANSLATE_NOOP("Stencils", "Endpoints"),
    QT_TRANSLATE_NOOP("Stencils", "Voice and video"),
    QT_TRANSLATE_NOOP("Stencils", "Cloud and services"),
    QT_TRANSLATE_NOOP("Stencils", "IoT and industrial"),
    QT_TRANSLATE_NOOP("Stencils", "Places"),
    QT_TRANSLATE_NOOP("Stencils", "Router"),
    QT_TRANSLATE_NOOP("Stencils", "Switch"),
    QT_TRANSLATE_NOOP("Stencils", "Layer 3 switch"),
    QT_TRANSLATE_NOOP("Stencils", "Core switch"),
    QT_TRANSLATE_NOOP("Stencils", "Hub"),
    QT_TRANSLATE_NOOP("Stencils", "Bridge"),
    QT_TRANSLATE_NOOP("Stencils", "Modem"),
    QT_TRANSLATE_NOOP("Stencils", "Fibre ONT"),
    QT_TRANSLATE_NOOP("Stencils", "4G/5G router"),
    QT_TRANSLATE_NOOP("Stencils", "Load balancer"),
    QT_TRANSLATE_NOOP("Stencils", "SD-WAN edge"),
    QT_TRANSLATE_NOOP("Stencils", "WAN optimizer"),
    QT_TRANSLATE_NOOP("Stencils", "Patch panel"),
    QT_TRANSLATE_NOOP("Stencils", "Media converter"),
    QT_TRANSLATE_NOOP("Stencils", "PoE injector"),
    QT_TRANSLATE_NOOP("Stencils", "Network tap"),
    QT_TRANSLATE_NOOP("Stencils", "Internet"),
    QT_TRANSLATE_NOOP("Stencils", "Cloud / Internet"),
    QT_TRANSLATE_NOOP("Stencils", "WAN / MPLS"),
    QT_TRANSLATE_NOOP("Stencils", "Firewall"),
    QT_TRANSLATE_NOOP("Stencils", "Next-gen firewall"),
    QT_TRANSLATE_NOOP("Stencils", "IDS / IPS"),
    QT_TRANSLATE_NOOP("Stencils", "Proxy"),
    QT_TRANSLATE_NOOP("Stencils", "Web application firewall"),
    QT_TRANSLATE_NOOP("Stencils", "VPN gateway"),
    QT_TRANSLATE_NOOP("Stencils", "Lock / encryption"),
    QT_TRANSLATE_NOOP("Stencils", "Key"),
    QT_TRANSLATE_NOOP("Stencils", "Certificate"),
    QT_TRANSLATE_NOOP("Stencils", "Security / protection"),
    QT_TRANSLATE_NOOP("Stencils", "SIEM / log server"),
    QT_TRANSLATE_NOOP("Stencils", "Network access control"),
    QT_TRANSLATE_NOOP("Stencils", "Hardware security module"),
    QT_TRANSLATE_NOOP("Stencils", "DDoS protection"),
    QT_TRANSLATE_NOOP("Stencils", "Access point"),
    QT_TRANSLATE_NOOP("Stencils", "Wireless controller"),
    QT_TRANSLATE_NOOP("Stencils", "Wireless router"),
    QT_TRANSLATE_NOOP("Stencils", "Outdoor access point"),
    QT_TRANSLATE_NOOP("Stencils", "Wireless bridge"),
    QT_TRANSLATE_NOOP("Stencils", "Antenna"),
    QT_TRANSLATE_NOOP("Stencils", "Cell tower"),
    QT_TRANSLATE_NOOP("Stencils", "Satellite"),
    QT_TRANSLATE_NOOP("Stencils", "Satellite dish"),
    QT_TRANSLATE_NOOP("Stencils", "Mesh Wi-Fi node"),
    QT_TRANSLATE_NOOP("Stencils", "Server"),
    QT_TRANSLATE_NOOP("Stencils", "Rack server"),
    QT_TRANSLATE_NOOP("Stencils", "Blade server"),
    QT_TRANSLATE_NOOP("Stencils", "Mainframe"),
    QT_TRANSLATE_NOOP("Stencils", "Database"),
    QT_TRANSLATE_NOOP("Stencils", "Database server"),
    QT_TRANSLATE_NOOP("Stencils", "Web server"),
    QT_TRANSLATE_NOOP("Stencils", "Mail server"),
    QT_TRANSLATE_NOOP("Stencils", "DNS server"),
    QT_TRANSLATE_NOOP("Stencils", "DHCP server"),
    QT_TRANSLATE_NOOP("Stencils", "File server"),
    QT_TRANSLATE_NOOP("Stencils", "Directory server"),
    QT_TRANSLATE_NOOP("Stencils", "Authentication server"),
    QT_TRANSLATE_NOOP("Stencils", "Application server"),
    QT_TRANSLATE_NOOP("Stencils", "Backup server"),
    QT_TRANSLATE_NOOP("Stencils", "Print server"),
    QT_TRANSLATE_NOOP("Stencils", "Monitoring server"),
    QT_TRANSLATE_NOOP("Stencils", "Time server (NTP)"),
    QT_TRANSLATE_NOOP("Stencils", "Virtualization host"),
    QT_TRANSLATE_NOOP("Stencils", "Virtual machine"),
    QT_TRANSLATE_NOOP("Stencils", "Container"),
    QT_TRANSLATE_NOOP("Stencils", "Container cluster"),
    QT_TRANSLATE_NOOP("Stencils", "Storage / NAS"),
    QT_TRANSLATE_NOOP("Stencils", "SAN storage array"),
    QT_TRANSLATE_NOOP("Stencils", "SAN switch"),
    QT_TRANSLATE_NOOP("Stencils", "Tape library"),
    QT_TRANSLATE_NOOP("Stencils", "Hard disk"),
    QT_TRANSLATE_NOOP("Stencils", "Rack cabinet"),
    QT_TRANSLATE_NOOP("Stencils", "UPS"),
    QT_TRANSLATE_NOOP("Stencils", "PDU"),
    QT_TRANSLATE_NOOP("Stencils", "KVM console"),
    QT_TRANSLATE_NOOP("Stencils", "Cooling unit"),
    QT_TRANSLATE_NOOP("Stencils", "PC"),
    QT_TRANSLATE_NOOP("Stencils", "Laptop"),
    QT_TRANSLATE_NOOP("Stencils", "Workstation"),
    QT_TRANSLATE_NOOP("Stencils", "Thin client"),
    QT_TRANSLATE_NOOP("Stencils", "Tablet"),
    QT_TRANSLATE_NOOP("Stencils", "Smartphone"),
    QT_TRANSLATE_NOOP("Stencils", "User"),
    QT_TRANSLATE_NOOP("Stencils", "User group"),
    QT_TRANSLATE_NOOP("Stencils", "Administrator"),
    QT_TRANSLATE_NOOP("Stencils", "Printer"),
    QT_TRANSLATE_NOOP("Stencils", "Multifunction printer"),
    QT_TRANSLATE_NOOP("Stencils", "Scanner"),
    QT_TRANSLATE_NOOP("Stencils", "Display / TV"),
    QT_TRANSLATE_NOOP("Stencils", "Projector"),
    QT_TRANSLATE_NOOP("Stencils", "IP camera"),
    QT_TRANSLATE_NOOP("Stencils", "Video recorder (NVR)"),
    QT_TRANSLATE_NOOP("Stencils", "POS terminal"),
    QT_TRANSLATE_NOOP("Stencils", "IP phone"),
    QT_TRANSLATE_NOOP("Stencils", "IP PBX"),
    QT_TRANSLATE_NOOP("Stencils", "VoIP gateway"),
    QT_TRANSLATE_NOOP("Stencils", "Fax"),
    QT_TRANSLATE_NOOP("Stencils", "Conference phone"),
    QT_TRANSLATE_NOOP("Stencils", "Video conference"),
    QT_TRANSLATE_NOOP("Stencils", "Headset"),
    QT_TRANSLATE_NOOP("Stencils", "Public cloud"),
    QT_TRANSLATE_NOOP("Stencils", "Private cloud"),
    QT_TRANSLATE_NOOP("Stencils", "Hybrid cloud"),
    QT_TRANSLATE_NOOP("Stencils", "SaaS application"),
    QT_TRANSLATE_NOOP("Stencils", "API"),
    QT_TRANSLATE_NOOP("Stencils", "CDN"),
    QT_TRANSLATE_NOOP("Stencils", "Object storage"),
    QT_TRANSLATE_NOOP("Stencils", "Serverless function"),
    QT_TRANSLATE_NOOP("Stencils", "Message queue"),
    QT_TRANSLATE_NOOP("Stencils", "Web application"),
    QT_TRANSLATE_NOOP("Stencils", "Mobile app"),
    QT_TRANSLATE_NOOP("Stencils", "Email"),
    QT_TRANSLATE_NOOP("Stencils", "Managed database"),
    QT_TRANSLATE_NOOP("Stencils", "IoT gateway"),
    QT_TRANSLATE_NOOP("Stencils", "Sensor"),
    QT_TRANSLATE_NOOP("Stencils", "Thermostat"),
    QT_TRANSLATE_NOOP("Stencils", "Smart light"),
    QT_TRANSLATE_NOOP("Stencils", "PLC"),
    QT_TRANSLATE_NOOP("Stencils", "HMI panel"),
    QT_TRANSLATE_NOOP("Stencils", "Industrial robot"),
    QT_TRANSLATE_NOOP("Stencils", "Access control reader"),
    QT_TRANSLATE_NOOP("Stencils", "Alarm"),
    QT_TRANSLATE_NOOP("Stencils", "Smoke detector"),
    QT_TRANSLATE_NOOP("Stencils", "Smart speaker"),
    QT_TRANSLATE_NOOP("Stencils", "Building"),
    QT_TRANSLATE_NOOP("Stencils", "Branch office"),
    QT_TRANSLATE_NOOP("Stencils", "Home"),
    QT_TRANSLATE_NOOP("Stencils", "Data center"),
    QT_TRANSLATE_NOOP("Stencils", "Factory"),
    QT_TRANSLATE_NOOP("Stencils", "Location")};

// Built-in libraries show their names in the user's language; user libraries stay as written.
QString builtinText(bool user, const QString &t)
{
    return user || t.isEmpty() ? t : QCoreApplication::translate("Stencils", t.toUtf8().constData());
}

} // namespace

StencilLibrary &StencilLibrary::instance()
{
    static StencilLibrary lib;
    return lib;
}

static QList<QPointF> parsePorts(const QJsonArray &arr)
{
    QList<QPointF> out;
    for (const QJsonValue &p : arr) {
        const QJsonArray xy = p.toArray();
        if (xy.size() == 2)
            out.append({xy[0].toDouble(), xy[1].toDouble()});
    }
    return out;
}

static QJsonArray portsJson(const QList<QPointF> &ports)
{
    QJsonArray a;
    for (const QPointF &p : ports)
        a.append(QJsonArray{p.x(), p.y()});
    return a;
}

static const QList<QPointF> kDefaultPorts{{0.5, 0.0}, {1.0, 0.5}, {0.5, 1.0}, {0.0, 0.5}};

const Stencil *StencilLibrary::add(Stencil s)
{
    if (!s.renderer || !s.renderer->isValid())
        return nullptr;
    if (const Stencil *old = m_index.value(s.fullId)) {
        m_order.removeOne(old);
        m_index.remove(s.fullId);
    }
    applyOverride(s);
    m_store.push_back(std::move(s));
    const Stencil *p = &m_store.back();
    m_index.insert(p->fullId, p);
    m_order.append(p);
    return p;
}

// A library or shape id that is safe as (part of) a file name: no folders,
// no "..", nothing a file system treats specially.
static bool safeIdPart(const QString &id)
{
    static const QRegularExpression ok(QStringLiteral("^[\\p{L}\\p{N}_+-][\\p{L}\\p{N} ._+-]{0,127}$"));
    return ok.match(id).hasMatch() && !id.contains(QLatin1String("..")) && !id.endsWith('.') && !id.endsWith(' ');
}

// `name` inside `dir` (after following links), or empty.
static QString fileInside(const QString &dir, const QString &name)
{
    if (name.isEmpty() || name.contains('/') || name.contains('\\') || name.contains(':') || name == QLatin1String("..")
        || name == QLatin1String("."))
        return {};
    const QString base = QFileInfo(dir).canonicalFilePath();
    const QString path = QDir(dir).filePath(name);
    const QString real = QFileInfo(path).exists() ? QFileInfo(path).canonicalFilePath() : QFileInfo(path).absoluteFilePath();
    if (base.isEmpty() || !real.startsWith(base + '/'))
        return {};
    return path;
}

bool StencilLibrary::loadFolder(const QString &dirPath, QString *error, bool user)
{
    const QDir dir(dirPath);
    QFile f(dir.filePath("library.json"));
    if (!f.open(QIODevice::ReadOnly)) {
        if (error) *error = f.errorString();
        return false;
    }
    QJsonParseError pe;
    const QJsonObject lib = QJsonDocument::fromJson(f.readAll(), &pe).object();
    if (pe.error != QJsonParseError::NoError) {
        if (error) *error = pe.errorString();
        return false;
    }
    const QString libId = lib.value("id").toString();
    if (libId.isEmpty() || !safeIdPart(libId)) {
        if (error) *error = QStringLiteral("library.json has no valid id");
        return false;
    }
    const QList<QPointF> defaultPorts = lib.contains("defaultPorts") ? parsePorts(lib.value("defaultPorts").toArray())
                                                                     : kDefaultPorts;
    StencilLibraryInfo info{libId, builtinText(user, lib.value("name").toString(libId)), dir.absolutePath(), user, false, {}};
    for (const QJsonValue &g : lib.value("groups").toArray())
        info.groups << builtinText(user, g.toString());
    if (!user) {
        const QJsonArray og = m_overrides.value("libraries").toObject().value(libId).toObject().value("groups").toArray();
        if (!og.isEmpty()) {
            info.groups.clear();
            for (const QJsonValue &g : og) info.groups << g.toString();
        }
    }
    m_libraries.erase(std::remove_if(m_libraries.begin(), m_libraries.end(),
                                     [&](const StencilLibraryInfo &l) { return l.id == libId; }),
                      m_libraries.end());
    m_libraries.append(info);

    for (const QJsonValue &v : lib.value("stencils").toArray()) {
        const QJsonObject o = v.toObject();
        // Ids and files stay inside the library folder.
        const QString file = dir.path().startsWith(QLatin1String(":/")) ? dir.filePath(o.value("file").toString())
                                                                       : fileInside(dir.path(), o.value("file").toString());
        if (!safeIdPart(o.value("id").toString()) || file.isEmpty())
            continue;
        Stencil s;
        s.fullId = libId + '/' + o.value("id").toString();
        s.library = libId;
        if (user)
            s.file = o.value("file").toString();
        s.name = builtinText(user, o.value("name").toString());
        s.category = builtinText(user, o.value("category").toString());
        for (const QJsonValue &k : o.value("keywords").toArray())
            s.keywords << k.toString();
        if (s.name != o.value("name").toString())
            s.keywords << o.value("name").toString(); // the English name still finds it
        const QJsonArray size = o.value("size").toArray();
        if (size.size() == 2)
            s.defaultSize = {size[0].toDouble(), size[1].toDouble()};
        s.ports = o.contains("ports") ? parsePorts(o.value("ports").toArray()) : defaultPorts;
        s.description = o.value("description").toString();
        s.metadata = o.value("metadata").toObject().toVariantMap();
        for (const QJsonValue &n : o.value("portNames").toArray())
            s.portNames << n.toString();
        s.order = ++m_orderCounter;
        QFile svg(file);
        if (!svg.open(QIODevice::ReadOnly))
            continue;
        s.svg = svg.readAll();
        s.renderer.reset(new QSvgRenderer(s.svg));
        add(std::move(s));
    }
    emit changed();
    return true;
}

QString StencilLibrary::userLibrariesDir()
{
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + QStringLiteral("/libraries");
}

void StencilLibrary::loadUserLibraries()
{
    const QDir root(userLibrariesDir());
    for (const QString &sub : root.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name))
        if (QFile::exists(root.filePath(sub + QStringLiteral("/library.json"))))
            loadFolder(root.filePath(sub), nullptr, true);
    loadPersonalGroups();
    loadOverrides();
}

// --- Personal groups ------------------------------------------------------------------

QString StencilLibrary::personalGroupsPath()
{
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + QStringLiteral("/personal-groups.json");
}

void StencilLibrary::loadPersonalGroups()
{
    m_personal.clear();
    QFile f(personalGroupsPath());
    if (f.open(QIODevice::ReadOnly)) {
        for (const QJsonValue &v : QJsonDocument::fromJson(f.readAll()).object().value("groups").toArray()) {
            const QJsonObject o = v.toObject();
            PersonalGroup g{o.value("name").toString().trimmed(), {}};
            for (const QJsonValue &id : o.value("shapes").toArray())
                if (!g.shapes.contains(id.toString()))
                    g.shapes << id.toString();
            if (!g.name.isEmpty())
                m_personal << g;
        }
    }
    emit changed();
}

bool StencilLibrary::savePersonalGroups(QString *error)
{
    QJsonArray groups;
    for (const PersonalGroup &g : std::as_const(m_personal))
        groups << QJsonObject{{"name", g.name}, {"shapes", QJsonArray::fromStringList(g.shapes)}};
    QDir().mkpath(QFileInfo(personalGroupsPath()).absolutePath());
    QSaveFile f(personalGroupsPath());
    if (!f.open(QIODevice::WriteOnly)) {
        if (error) *error = f.errorString();
        return false;
    }
    f.write(QJsonDocument(QJsonObject{{"version", 1}, {"groups", groups}}).toJson());
    if (!f.commit()) {
        if (error) *error = f.errorString();
        return false;
    }
    return true;
}

bool StencilLibrary::setPersonalGroups(const QList<PersonalGroup> &groups, QString *error)
{
    const QList<PersonalGroup> old = m_personal;
    QList<PersonalGroup> result;
    for (const PersonalGroup &in : groups) {
        const QString name = in.name.trimmed();
        if (name.isEmpty())
            continue;
        auto it = std::find_if(result.begin(), result.end(), [&](const PersonalGroup &g) { return g.name == name; });
        if (it == result.end()) {
            result << PersonalGroup{name, {}};
            it = result.end() - 1;
        }
        for (const QString &id : in.shapes)
            if (!id.isEmpty() && !it->shapes.contains(id))
                it->shapes << id;
    }
    // Shapes of the group that are not loaded right now were not shown, so the
    // caller could not keep them: they stay at the end of their group.
    for (const PersonalGroup &o : old)
        for (PersonalGroup &g : result)
            if (g.name == o.name)
                for (const QString &id : o.shapes)
                    if (!find(id) && !g.shapes.contains(id))
                        g.shapes << id;
    m_personal = result;
    const bool ok = savePersonalGroups(error);
    emit changed();
    return ok;
}

bool StencilLibrary::addToPersonalGroup(const QString &group, const QStringList &fullIds, QString *error)
{
    QList<PersonalGroup> groups = m_personal;
    auto it = std::find_if(groups.begin(), groups.end(), [&](const PersonalGroup &g) { return g.name == group.trimmed(); });
    if (it == groups.end())
        groups << PersonalGroup{group.trimmed(), fullIds};
    else
        it->shapes << fullIds;
    return setPersonalGroups(groups, error);
}

const Stencil *StencilLibrary::find(const QString &fullId) const
{
    return m_index.value(fullId);
}

QList<const Stencil *> StencilLibrary::all() const
{
    return m_order;
}

const StencilLibraryInfo *StencilLibrary::libraryInfo(const QString &id) const
{
    for (const StencilLibraryInfo &l : m_libraries)
        if (l.id == id)
            return &l;
    return nullptr;
}

bool StencilLibrary::isUserStencil(const QString &fullId) const
{
    const Stencil *s = find(fullId);
    const StencilLibraryInfo *l = s ? libraryInfo(s->library) : nullptr;
    return l && l->user;
}

bool StencilLibrary::isBuiltin(const QString &fullId) const
{
    const Stencil *s = find(fullId);
    const StencilLibraryInfo *l = s ? libraryInfo(s->library) : nullptr;
    return l && l->dir.startsWith(QLatin1Char(':'));
}

QString StencilLibrary::slug(const QString &text)
{
    QString s = text.toLower().normalized(QString::NormalizationForm_KD);
    s.remove(QRegularExpression(QStringLiteral("[^a-z0-9 _-]")));
    s = s.simplified().replace(' ', '-');
    // Windows keeps these names for devices, with any extension.
    static const QRegularExpression device(QStringLiteral("^(con|prn|aux|nul|com[0-9]|lpt[0-9])$"));
    if (device.match(s).hasMatch())
        s.prepend(QStringLiteral("shape-"));
    return s.isEmpty() ? QStringLiteral("shape") : s.left(48);
}

QSizeF StencilLibrary::fitSize(QSizeF natural, qreal maxSide, qreal minSide)
{
    if (natural.isEmpty())
        return {64, 64};
    const qreal longSide = std::max(natural.width(), natural.height());
    qreal k = 1;
    if (longSide > maxSide) k = maxSide / longSide;
    else if (longSide < minSide) k = minSide / longSide;
    return QSizeF(std::round(natural.width() * k), std::round(natural.height() * k));
}

QByteArray StencilLibrary::imageToSvg(const QImage &img)
{
    QByteArray png;
    QBuffer buf(&png);
    buf.open(QIODevice::WriteOnly);
    img.save(&buf, "PNG");
    return QStringLiteral("<svg xmlns=\"http://www.w3.org/2000/svg\" xmlns:xlink=\"http://www.w3.org/1999/xlink\" "
                          "width=\"%1\" height=\"%2\" viewBox=\"0 0 %1 %2\">"
                          "<image width=\"%1\" height=\"%2\" xlink:href=\"data:image/png;base64,%3\"/></svg>")
        .arg(img.width())
        .arg(img.height())
        .arg(QString::fromLatin1(png.toBase64()))
        .toUtf8();
}

bool StencilLibrary::writeLibraryJson(const QString &libId, QString *error)
{
    const StencilLibraryInfo *info = libraryInfo(libId);
    if (!info || !info->user) {
        if (error) *error = QCoreApplication::translate("StencilLibrary", "Not a user library");
        return false;
    }
    QJsonArray stencils;
    for (const Stencil *s : stencilsOf(libId)) {
        const QString id = s->fullId.section('/', 1);
        QJsonObject o{{"id", id}, {"name", s->name}, {"file", s->file.isEmpty() ? id + QStringLiteral(".svg") : s->file},
                      {"size", QJsonArray{s->defaultSize.width(), s->defaultSize.height()}},
                      {"ports", portsJson(s->ports)}};
        if (!s->category.isEmpty()) o.insert("category", s->category);
        if (!s->keywords.isEmpty()) o.insert("keywords", QJsonArray::fromStringList(s->keywords));
        if (!s->description.isEmpty()) o.insert("description", s->description);
        if (!s->metadata.isEmpty()) o.insert("metadata", QJsonObject::fromVariantMap(s->metadata));
        if (std::any_of(s->portNames.cbegin(), s->portNames.cend(), [](const QString &n) { return !n.isEmpty(); }))
            o.insert("portNames", QJsonArray::fromStringList(s->portNames));
        stencils.append(o);
    }
    QSaveFile f(QDir(info->dir).filePath("library.json"));
    if (!f.open(QIODevice::WriteOnly)) {
        if (error) *error = f.errorString();
        return false;
    }
    QJsonObject root{{"id", libId}, {"name", info->name}, {"stencils", stencils}};
    if (!info->groups.isEmpty())
        root.insert("groups", QJsonArray::fromStringList(info->groups));
    f.write(QJsonDocument(root).toJson());
    if (!f.commit()) {
        if (error) *error = f.errorString();
        return false;
    }
    return true;
}

QString StencilLibrary::addToUserLibrary(const QString &libId, const QString &libName, const QString &name,
                                         const QByteArray &svg, const QString &category, const QList<QPointF> &ports,
                                         QSizeF size, QString *error)
{
    Stencil proto;
    proto.name = name;
    proto.svg = svg;
    proto.category = category;
    proto.ports = ports;
    proto.defaultSize = size;
    return addToUserLibrary(libId, libName, proto, error);
}

QString StencilLibrary::addToUserLibrary(const QString &libId, const QString &libName, const Stencil &proto,
                                         QString *error)
{
    if (!safeIdPart(libId)) {
        if (error) *error = QCoreApplication::translate("StencilLibrary", "Not a user library");
        return {};
    }
    auto renderer = QSharedPointer<QSvgRenderer>::create(proto.svg);
    if (!renderer->isValid()) {
        if (error) *error = QCoreApplication::translate("StencilLibrary", "Not a valid SVG image");
        return {};
    }
    const QString dir = userLibrariesDir() + '/' + libId;
    if (!libraryInfo(libId) && QFile::exists(dir + QStringLiteral("/library.json")))
        loadFolder(dir, nullptr, true);   // keep what is already there
    if (!libraryInfo(libId)) {
        if (!QDir().mkpath(dir)) {
            if (error) *error = QCoreApplication::translate("StencilLibrary", "Cannot create %1").arg(dir);
            return {};
        }
        m_libraries.append(StencilLibraryInfo{libId, libName.isEmpty() ? libId : libName, dir, true, false, {}});
    }
    const StencilLibraryInfo *info = libraryInfo(libId);
    if (!info->user) {
        if (error) *error = QCoreApplication::translate("StencilLibrary", "Not a user library");
        return {};
    }
    QString id = slug(proto.name);
    auto taken = [&] {   // also a file that another shape uses under its own name
        const QString file = id + QStringLiteral(".svg");
        for (const Stencil *s : stencilsOf(libId))
            if (s->file.compare(file, Qt::CaseInsensitive) == 0)
                return true;
        return find(libId + '/' + id) != nullptr;
    };
    for (int n = 2; taken(); ++n)
        id = slug(proto.name) + '-' + QString::number(n);
    QSaveFile f(QDir(info->dir).filePath(id + QStringLiteral(".svg")));
    if (!f.open(QIODevice::WriteOnly) || f.write(proto.svg) != proto.svg.size() || !f.commit()) {
        if (error) *error = f.errorString();
        return {};
    }
    Stencil s = proto;
    s.fullId = libId + '/' + id;
    s.library = libId;
    s.file.clear();
    s.defaultSize = proto.defaultSize.isEmpty() ? fitSize(renderer->viewBoxF().size()) : proto.defaultSize;
    s.ports = proto.ports.isEmpty() ? kDefaultPorts : proto.ports;
    s.renderer = renderer;
    s.order = ++m_orderCounter;
    add(s);
    if (!writeLibraryJson(libId, error))
        return {};
    emit changed();
    return s.fullId;
}

bool StencilLibrary::renameUserStencil(const QString &fullId, const QString &name, QString *error)
{
    if (!isUserStencil(fullId)) {
        if (error) *error = QCoreApplication::translate("StencilLibrary", "Only your own shapes can be renamed");
        return false;
    }
    const_cast<Stencil *>(find(fullId))->name = name;
    const bool ok = persist(find(fullId)->library, error);
    emit changed();
    return ok;
}

bool StencilLibrary::removeUserStencil(const QString &fullId, QString *error)
{
    if (!isUserStencil(fullId)) {
        if (error) *error = QCoreApplication::translate("StencilLibrary", "Only your own shapes can be removed");
        return false;
    }
    const Stencil *s = find(fullId);
    const QString libId = s->library;
    const QString file = fileInside(libraryInfo(libId)->dir,
                                    s->file.isEmpty() ? fullId.section('/', 1) + QStringLiteral(".svg") : s->file);
    bool shared = false;   // two shapes of a library may be drawn by the same file
    for (const Stencil *other : stencilsOf(libId))
        shared |= other != s && !s->file.isEmpty() && other->file == s->file;
    if (!file.isEmpty() && !shared)
        QFile::remove(file);
    // The Stencil stays in the store: shapes already on a page keep drawing.
    m_order.removeOne(s);
    m_index.remove(fullId);
    bool ok = writeLibraryJson(libId, error);
    // It is gone for good: take it out of the personal groups too.
    bool inGroups = false;
    for (PersonalGroup &g : m_personal)
        inGroups |= g.shapes.removeAll(fullId) > 0;
    if (inGroups)
        ok = savePersonalGroups(ok ? error : nullptr) && ok;
    emit changed();
    return ok;
}

QJsonObject StencilLibrary::embedJson(const QString &fullId) const
{
    const Stencil *s = find(fullId);
    if (!s)
        return {};
    const StencilLibraryInfo *l = libraryInfo(s->library);
    return QJsonObject{{"id", s->fullId}, {"name", s->name}, {"category", s->category},
                       {"library", l ? l->name : s->library},
                       {"size", QJsonArray{s->defaultSize.width(), s->defaultSize.height()}},
                       {"ports", portsJson(s->ports)}, {"svg", QString::fromUtf8(s->svg)},
                       {"description", s->description}, {"metadata", QJsonObject::fromVariantMap(s->metadata)},
                       {"portNames", QJsonArray::fromStringList(s->portNames)}};
}

void StencilLibrary::registerEmbedded(const QJsonObject &o)
{
    const QString id = o.value("id").toString();
    if (id.isEmpty() || find(id) || id.count('/') != 1 || !safeIdPart(id.section('/', 0, 0))
        || !safeIdPart(id.section('/', 1)))
        return;
    Stencil s;
    s.fullId = id;
    s.library = id.section('/', 0, 0);
    // A drawing never adds shapes to a library of this computer (built in or the
    // user's own): they would become "your" shapes, to rename, remove or save.
    if (const StencilLibraryInfo *l = libraryInfo(s.library); l && !l->embedded)
        s.library += QStringLiteral("@drawing");
    s.name = o.value("name").toString(id);
    s.category = o.value("category").toString();
    const QJsonArray size = o.value("size").toArray();
    if (size.size() == 2)
        s.defaultSize = {std::clamp(size[0].toDouble(64), 1.0, 1e5), std::clamp(size[1].toDouble(64), 1.0, 1e5)};
    s.ports = parsePorts(o.value("ports").toArray());
    if (s.ports.isEmpty())
        s.ports = kDefaultPorts;
    s.svg = o.value("svg").toString().toUtf8();
    s.description = o.value("description").toString();
    s.metadata = o.value("metadata").toObject().toVariantMap();
    for (const QJsonValue &n : o.value("portNames").toArray())
        s.portNames << n.toString();
    s.order = ++m_orderCounter;
    s.renderer.reset(new QSvgRenderer(s.svg));
    if (!libraryInfo(s.library))
        m_libraries.append(StencilLibraryInfo{s.library, o.value("library").toString(s.library), {}, false, true, {}});
    if (add(std::move(s)))
        emit changed();
}

// --- Organising -----------------------------------------------------------------------

QString StencilLibrary::overridesPath()
{
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + QStringLiteral("/stencil-overrides.json");
}

void StencilLibrary::loadOverrides()
{
    QFile f(overridesPath());
    m_overrides = f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.readAll()).object() : QJsonObject();
    for (Stencil &s : m_store)
        if (!isUserStencil(s.fullId))
            applyOverride(s);
    const QJsonObject libs = m_overrides.value("libraries").toObject();
    for (StencilLibraryInfo &l : m_libraries)
        if (!l.user && libs.contains(l.id)) {
            l.groups.clear();
            for (const QJsonValue &g : libs.value(l.id).toObject().value("groups").toArray())
                l.groups << g.toString();
        }
    emit changed();
}

void StencilLibrary::applyOverride(Stencil &s) const
{
    const QJsonObject o = m_overrides.value("stencils").toObject().value(s.fullId).toObject();
    if (o.isEmpty())
        return;
    if (o.contains("name")) s.name = o.value("name").toString();
    if (o.contains("category")) s.category = o.value("category").toString();
    if (o.contains("keywords")) {
        s.keywords.clear();
        for (const QJsonValue &k : o.value("keywords").toArray()) s.keywords << k.toString();
    }
    if (o.contains("description")) s.description = o.value("description").toString();
    if (o.contains("metadata")) s.metadata = o.value("metadata").toObject().toVariantMap();
    if (o.contains("order")) s.order = o.value("order").toInt();
    if (o.contains("ports")) {
        const QList<QPointF> ps = parsePorts(o.value("ports").toArray());
        if (!ps.isEmpty()) s.ports = ps;
    }
    if (o.contains("portNames")) {
        s.portNames.clear();
        for (const QJsonValue &n : o.value("portNames").toArray()) s.portNames << n.toString();
    }
}

bool StencilLibrary::persist(const QString &libId, QString *error)
{
    const StencilLibraryInfo *info = libraryInfo(libId);
    if (!info)
        return false;
    if (info->user)
        return writeLibraryJson(libId, error);
    // Built-in, embedded or read-only: remember the changes in the overrides file.
    QJsonObject stencils = m_overrides.value("stencils").toObject();
    for (const Stencil *s : stencilsOf(libId))
        stencils.insert(s->fullId, QJsonObject{{"name", s->name}, {"category", s->category},
                                               {"keywords", QJsonArray::fromStringList(s->keywords)},
                                               {"description", s->description},
                                               {"metadata", QJsonObject::fromVariantMap(s->metadata)},
                                               {"order", s->order}, {"ports", portsJson(s->ports)},
                                               {"portNames", QJsonArray::fromStringList(s->portNames)}});
    QJsonObject libs = m_overrides.value("libraries").toObject();
    libs.insert(libId, QJsonObject{{"groups", QJsonArray::fromStringList(info->groups)}});
    m_overrides.insert("stencils", stencils);
    m_overrides.insert("libraries", libs);
    QDir().mkpath(QFileInfo(overridesPath()).absolutePath());
    QSaveFile f(overridesPath());
    if (!f.open(QIODevice::WriteOnly)) {
        if (error) *error = f.errorString();
        return false;
    }
    f.write(QJsonDocument(m_overrides).toJson());
    if (!f.commit()) {
        if (error) *error = f.errorString();
        return false;
    }
    return true;
}

QList<const Stencil *> StencilLibrary::stencilsOf(const QString &libId) const
{
    QList<const Stencil *> out;
    for (const Stencil *s : m_order)
        if (s->library == libId)
            out << s;
    std::stable_sort(out.begin(), out.end(), [](const Stencil *a, const Stencil *b) { return a->order < b->order; });
    return out;
}

QStringList StencilLibrary::groupsOf(const QString &libId) const
{
    const StencilLibraryInfo *info = libraryInfo(libId);
    QStringList out = info ? info->groups : QStringList();
    for (const Stencil *s : stencilsOf(libId))
        if (!out.contains(s->category))
            out << s->category;
    return out;
}

bool StencilLibrary::updateStencil(const QString &fullId, const StencilMeta &meta, QString *error)
{
    auto *s = const_cast<Stencil *>(find(fullId));
    if (!s) {
        if (error) *error = QCoreApplication::translate("StencilLibrary", "Unknown shape");
        return false;
    }
    s->name = meta.name.trimmed().isEmpty() ? s->name : meta.name.trimmed();
    s->category = meta.category.trimmed();
    s->keywords = meta.keywords;
    s->description = meta.description;
    s->metadata = meta.metadata;
    StencilLibraryInfo *info = const_cast<StencilLibraryInfo *>(libraryInfo(s->library));
    if (info && !s->category.isEmpty() && !info->groups.contains(s->category))
        info->groups << s->category;
    const bool ok = persist(s->library, error);
    emit changed();
    return ok;
}

QList<QPointF> StencilLibrary::defaultPorts()
{
    return kDefaultPorts;
}

bool StencilLibrary::setPorts(const QString &fullId, const QList<QPointF> &ports, const QStringList &names, QString *error)
{
    auto *s = const_cast<Stencil *>(find(fullId));
    if (!s) {
        if (error) *error = QCoreApplication::translate("StencilLibrary", "Unknown shape");
        return false;
    }
    s->ports = ports.isEmpty() ? kDefaultPorts : ports;
    s->portNames = ports.isEmpty() ? QStringList() : names.mid(0, ports.size());
    const bool ok = persist(s->library, error);
    emit portsChanged(fullId);
    emit changed();
    return ok;
}

bool StencilLibrary::arrangeLibrary(const QString &libId, const QStringList &groups,
                                    const QList<std::pair<QString, QString>> &shapes, QString *error)
{
    auto *info = const_cast<StencilLibraryInfo *>(libraryInfo(libId));
    if (!info) {
        if (error) *error = QCoreApplication::translate("StencilLibrary", "Unknown library");
        return false;
    }
    info->groups = groups;
    int order = 0;
    for (const auto &[id, group] : shapes) {
        auto *s = const_cast<Stencil *>(find(id));
        if (!s || s->library != libId)
            continue;
        s->category = group;
        s->order = ++order;
    }
    const bool ok = persist(libId, error);
    emit changed();
    return ok;
}

bool StencilLibrary::matches(const Stencil &s, const QString &query, const QString &libraryName)
{
    const QStringList words = query.split(QLatin1Char(' '), Qt::SkipEmptyParts);
    for (const QString &w : words) {
        const int colon = int(w.indexOf(':'));
        if (colon > 0) {
            const QString key = w.left(colon), value = w.mid(colon + 1);
            auto has = [&value](const QString &text) { return text.contains(value, Qt::CaseInsensitive); };
            bool ok = false;
            if (key.compare(QLatin1String("group"), Qt::CaseInsensitive) == 0 || key.compare(QLatin1String("gruppo"), Qt::CaseInsensitive) == 0)
                ok = has(s.category);
            else if (key.compare(QLatin1String("lib"), Qt::CaseInsensitive) == 0)
                ok = has(libraryName) || has(s.library);
            for (auto it = s.metadata.cbegin(); !ok && it != s.metadata.cend(); ++it)
                ok = it.key().contains(key, Qt::CaseInsensitive) && has(it.value().toString());
            if (!ok)
                return false;
            continue;
        }
        QStringList fields{s.name, s.category, s.description, s.fullId, libraryName};
        fields += s.keywords;
        for (auto it = s.metadata.cbegin(); it != s.metadata.cend(); ++it)
            fields << it.key() << it.value().toString();
        if (std::none_of(fields.cbegin(), fields.cend(),
                         [&w](const QString &f) { return f.contains(w, Qt::CaseInsensitive); }))
            return false;
    }
    return true;
}

QString StencilLibrary::stencilForType(const QString &type) const
{
    const QString t = type.trimmed().toLower();
    const QList<const Stencil *> all = this->all();
    for (const Stencil *s : all)
        if (s->fullId.toLower() == t || s->fullId.section('/', 1).toLower() == t || s->name.toLower() == t)
            return s->fullId;
    for (const Stencil *s : all)
        for (const QString &k : s->keywords)
            if (k.toLower() == t)
                return s->fullId;
    auto generic = [&all](const QString &id) {
        for (const Stencil *s : all)
            if (s->fullId == id) return id;
        return all.isEmpty() ? id : all.first()->fullId;
    };
    if (t.contains("wifi") || t.contains("wireless") || t.contains("access") || t == "ap")
        return generic("generic/access-point");
    if (t.contains("laptop") || t.contains("notebook")) return generic("generic/laptop");
    if (t.contains("pc") || t.contains("desktop") || t.contains("workstation") || t.contains("client"))
        return generic("generic/pc");
    switch (typeRank(t)) {
    case 0: return generic("generic/cloud");
    case 1: return generic("generic/firewall");
    case 2: return generic("generic/router");
    case 3: return generic("generic/switch");
    default: return generic("generic/server");
    }
}

} // namespace netd
