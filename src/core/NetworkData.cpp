// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/NetworkData.h"
#include "core/Exchange.h"

#include <QCoreApplication>
#include <QHash>
#include <QHostAddress>
#include <QMap>
#include <QRegularExpression>
#include <QSet>
#include <QStringDecoder>

namespace netd {

namespace {
QString trKey(const char *s) { return QCoreApplication::translate("NetworkData", s); }

QString caption(const QString &key)
{
    static const QHash<QString, const char *> names{
        {"hostname", QT_TRANSLATE_NOOP("NetworkData", "Hostname")},
        {"vendor", QT_TRANSLATE_NOOP("NetworkData", "Vendor")},
        {"model", QT_TRANSLATE_NOOP("NetworkData", "Model")},
        {"mgmtIp", QT_TRANSLATE_NOOP("NetworkData", "Management IP")},
        {"fromIf", QT_TRANSLATE_NOOP("NetworkData", "From interface")},
        {"toIf", QT_TRANSLATE_NOOP("NetworkData", "To interface")},
        {"speed", QT_TRANSLATE_NOOP("NetworkData", "Speed")},
        {"vlan", QT_TRANSLATE_NOOP("NetworkData", "VLAN")},
    };
    const auto it = names.constFind(key);
    return it == names.cend() ? key : trKey(*it);
}

QString snippetAround(const QString &text, int at, int len)
{
    const int from = std::max(0, at - 30);
    const int to = std::min(int(text.size()), at + len + 40);
    QString s = text.mid(from, to - from).simplified();
    if (from > 0) s.prepend(QStringLiteral("…"));
    if (to < text.size()) s.append(QStringLiteral("…"));
    return s;
}
} // namespace

QList<Interface> interfacesOf(const QVariantMap &props)
{
    QList<Interface> out;
    for (const QVariant &v : props.value(QStringLiteral("interfaces")).toList()) {
        const QVariantMap m = v.toMap();
        out << Interface{m.value("name").toString(), m.value("ip").toString(), m.value("vlan").toString(),
                         m.value("description").toString()};
    }
    return out;
}

void setInterfaces(QVariantMap &props, const QList<Interface> &ifs)
{
    QVariantList list;
    for (const Interface &i : ifs) {
        QVariantMap m;
        if (!i.name.isEmpty()) m.insert("name", i.name);
        if (!i.ip.isEmpty()) m.insert("ip", i.ip);
        if (!i.vlan.isEmpty()) m.insert("vlan", i.vlan);
        if (!i.description.isEmpty()) m.insert("description", i.description);
        if (!m.isEmpty())
            list << m;
    }
    if (list.isEmpty())
        props.remove(QStringLiteral("interfaces"));
    else
        props.insert(QStringLiteral("interfaces"), list);
}

bool Attachment::isText() const
{
    if (!isFile() || data.isEmpty())
        return false;
    const QByteArray head = data.left(4096);
    if (head.contains('\0'))
        return false;
    // Valid UTF-8 (a cut multi-byte sequence at the end of the sample is fine).
    QStringDecoder dec(QStringConverter::Utf8, QStringConverter::Flag::Stateless);
    const QString t = dec.decode(data.size() > 4096 ? head.left(4090) : head);
    if (dec.hasError())
        return false;
    for (const QChar c : t)
        if (c.unicode() < 32 && c != u'\n' && c != u'\r' && c != u'\t' && c != u'\f')
            return false;
    return true;
}

QString attachmentOpenName(const Attachment &a, bool *program)
{
    // Formats that show something and run nothing. Office files without macros:
    // the copy carries the Mark of the Web, so Office opens it in Protected View.
    static const QSet<QString> passive{
        "txt", "log", "cfg", "conf", "ini", "json", "yaml", "yml", "xml", "csv", "md",
        "pdf", "png", "jpg", "jpeg", "gif", "webp", "bmp", "ico", "tif", "tiff", "heic",
        "docx", "xlsx", "pptx", "vsdx", "odt", "ods", "odp", "odg", "netd", "drawio", "pcap", "pcapng", "zip"};
    // Programs, scripts, macros and formats that can start something.
    static const QSet<QString> programs{
        "exe", "com", "bat", "cmd", "ps1", "psm1", "psd1", "ps1xml", "vbs", "vbe", "js", "jse", "wsf", "wsh", "wsc",
        "hta", "lnk", "scr", "pif", "cpl", "msi", "msp", "mst", "msc", "reg", "inf", "scf", "url", "dll", "jar",
        "application", "gadget", "appref-ms", "settingcontent-ms", "library-ms", "search-ms", "iso", "img", "vhd",
        "vhdx", "sh", "bash", "zsh", "csh", "ksh", "command", "tool", "app", "pkg", "dmg", "desktop", "appimage",
        "run", "bin", "py", "pyw", "pl", "rb", "php", "action", "workflow", "scpt", "terminal", "xll", "xlam",
        "docm", "dotm", "xlsm", "xltm", "pptm", "potm", "ppsm", "sldm", "xlsb", "doc", "dot", "xls", "xlt", "ppt",
        "pot", "pps", "rtf", "vsdm", "vstm", "vssm", "vsd", "chm", "diagcab", "msix", "msixbundle", "appx",
        "appinstaller", "sct", "jnlp", "webloc", "inetloc", "mobileconfig", "deb", "rpm", "html", "htm", "mht",
        "xhtml", "svg"};
    if (program)
        *program = false;
    if (!a.isFile())
        return {};
    // Decide on the name that is really written, after cleaning and shortening.
    QString name = safeFileName(a.name.section('/', -1));
    const QString suffix = name.contains('.') ? name.section('.', -1).toLower() : QString();
    if (passive.contains(suffix))
        return name;
    // "x.bat\0.txt" and "x.exe::$DATA" name a program before the special character.
    static const QRegularExpression cut(QStringLiteral("[\\x00-\\x1f:]"));
    const QString head = a.name.section('/', -1).section(cut, 0, 0).trimmed();
    if (programs.contains(suffix) || programs.contains(head.section('.', -1).toLower())) {
        if (program)
            *program = true;
        return {};
    }
    if (!a.isText())
        return {};
    return safeFileName(name + QStringLiteral(".txt"));
}

QList<Attachment> attachmentsOf(const QVariantMap &props)
{
    QList<Attachment> out;
    for (const QVariant &v : props.value(QStringLiteral("attachments")).toList()) {
        const QVariantMap m = v.toMap();
        out << Attachment{m.value("name").toString(), m.value("url").toString(),
                          QByteArray::fromBase64(m.value("data").toString().toLatin1()),
                          m.value("description").toString()};
    }
    return out;
}

void setAttachments(QVariantMap &props, const QList<Attachment> &list)
{
    QVariantList out;
    for (const Attachment &a : list) {
        QVariantMap m;
        m.insert("name", a.name);
        if (!a.url.isEmpty()) m.insert("url", a.url);
        else m.insert("data", QString::fromLatin1(a.data.toBase64()));
        if (!a.description.isEmpty()) m.insert("description", a.description);
        out << m;
    }
    if (out.isEmpty())
        props.remove(QStringLiteral("attachments"));
    else
        props.insert(QStringLiteral("attachments"), out);
}

QList<Relation> relationsOf(const QVariantMap &props)
{
    QList<Relation> out;
    for (const QVariant &v : props.value(QStringLiteral("relations")).toList()) {
        const QVariantMap m = v.toMap();
        out << Relation{m.value("type").toString(), m.value("target").toString(), m.value("description").toString()};
    }
    return out;
}

void setRelations(QVariantMap &props, const QList<Relation> &list)
{
    QVariantList out;
    for (const Relation &r : list) {
        if (r.target.isEmpty())
            continue;
        QVariantMap m;
        m.insert("type", r.type);
        m.insert("target", r.target);
        if (!r.description.isEmpty()) m.insert("description", r.description);
        out << m;
    }
    if (out.isEmpty())
        props.remove(QStringLiteral("relations"));
    else
        props.insert(QStringLiteral("relations"), out);
}

const QStringList &relationTypes()
{
    static const QStringList t{QCoreApplication::translate("NetworkData", "depends on"), QCoreApplication::translate("NetworkData", "protected by"), QCoreApplication::translate("NetworkData", "powered by"), QCoreApplication::translate("NetworkData", "managed by"),
                               QCoreApplication::translate("NetworkData", "backed up to"), QCoreApplication::translate("NetworkData", "redundant with"), QCoreApplication::translate("NetworkData", "hosted on"), QCoreApplication::translate("NetworkData", "part of")};
    return t;
}

bool isStructuredKey(const QString &key)
{
    return key == QLatin1String("interfaces") || key == QLatin1String("attachments")
        || key == QLatin1String("relations");
}

const QStringList &standardNodeKeys()
{
    static const QStringList k{"hostname", "vendor", "model", "mgmtIp"};
    return k;
}

const QStringList &standardLinkKeys()
{
    static const QStringList k{"fromIf", "toIf", "speed", "vlan"};
    return k;
}

// --- Search -------------------------------------------------------------------------

QList<SearchHit> searchDrawing(const Drawing &d, const QString &query)
{
    QList<SearchHit> hits;
    const QString q = query.trimmed();
    if (q.isEmpty())
        return hits;
    QHash<QString, QString> nodeLabels;
    for (const Document &doc : d.pages)
        for (const Node &n : doc.nodes)
            nodeLabels.insert(n.id, oneLine(n.label));
    auto test = [&](int page, const QString &id, const QString &kind, const QString &title, const QString &where,
                    const QString &text) {
        const int at = int(text.indexOf(q, 0, Qt::CaseInsensitive));
        if (at < 0)
            return false;
        hits << SearchHit{page, id, kind, title, where, snippetAround(text, at, int(q.size()))};
        return true;
    };
    auto props = [&](int page, const QString &id, const QString &kind, const QString &title, const QVariantMap &p) {
        for (auto it = p.cbegin(); it != p.cend(); ++it) {
            if (it.key() == QLatin1String("interfaces")) {
                for (const Interface &i : interfacesOf(p))
                    test(page, id, kind, title, QCoreApplication::translate("NetworkData", "Interface %1").arg(i.name),
                         QStringList{i.name, i.ip, i.vlan, i.description}.join(QStringLiteral("  ")));
            } else if (it.key() == QLatin1String("attachments")) {
                for (const Attachment &a : attachmentsOf(p)) {
                    const QString where = a.isFile() ? QCoreApplication::translate("NetworkData", "File \"%1\"").arg(a.name) : QCoreApplication::translate("NetworkData", "Link \"%1\"").arg(a.name);
                    if (!test(page, id, kind, title, where,
                              QStringList{a.name, a.url, a.description}.join(QStringLiteral("  ")))
                        && a.isText())
                        test(page, id, kind, title, where, QString::fromUtf8(a.data));
                }
            } else if (it.key() == QLatin1String("relations")) {
                for (const Relation &r : relationsOf(p))
                    test(page, id, kind, title, QCoreApplication::translate("NetworkData", "Relation"),
                         QStringList{r.type, nodeLabels.value(r.target), r.description}.join(QStringLiteral("  ")));
            } else {
                test(page, id, kind, title, caption(it.key()), it.value().toString());
            }
        }
    };
    auto notes = [&](int page, const QString &id, const QString &kind, const QString &title, const QList<Note> &ns) {
        for (const Note &n : ns)
            if (!test(page, id, kind, title, QCoreApplication::translate("NetworkData", "Note title"), n.title))
                test(page, id, kind, title, QCoreApplication::translate("NetworkData", "Note \"%1\"").arg(n.title), n.body);
    };
    for (int p = 0; p < d.pages.size(); ++p) {
        const Document &doc = d.pages[p];
        QHash<QString, QString> labels;
        for (const Node &n : doc.nodes)
            labels.insert(n.id, oneLine(n.label));
        for (const Node &n : doc.nodes) {
            const QString title = oneLine(n.label);
            test(p, n.id, "device", title, QCoreApplication::translate("NetworkData", "Label"), title);
            props(p, n.id, "device", title, n.properties);
            notes(p, n.id, "device", title, n.notes);
        }
        for (const Link &l : doc.links) {
            const QString title = l.label.isEmpty()
                ? QStringLiteral("%1 – %2").arg(labels.value(l.fromNode), labels.value(l.toNode))
                : oneLine(l.label);
            test(p, l.id, "link", title, QCoreApplication::translate("NetworkData", "Label"), oneLine(l.label));
            props(p, l.id, "link", title, l.properties);
            notes(p, l.id, "link", title, l.notes);
        }
        for (const Annotation &a : doc.annotations)
            if (a.kind != QLatin1String("pageref"))
                test(p, a.id, "text", a.text.section('\n', 0, 0), QCoreApplication::translate("NetworkData", "Text"), a.text);
    }
    return hits;
}

// --- Inventory -------------------------------------------------------------------------

QList<QStringList> deviceInventory(const Drawing &d, const std::function<QString(const QString &)> &typeName)
{
    // Custom fields become extra columns, in the order first seen.
    QStringList extra;
    for (const Document &doc : d.pages)
        for (const Node &n : doc.nodes)
            for (auto it = n.properties.cbegin(); it != n.properties.cend(); ++it)
                if (!standardNodeKeys().contains(it.key()) && !isStructuredKey(it.key())
                    && !extra.contains(it.key()))
                    extra << it.key();
    QStringList header{QCoreApplication::translate("NetworkData", "Page"), QCoreApplication::translate("NetworkData", "Device"), QCoreApplication::translate("NetworkData", "Type"), QCoreApplication::translate("NetworkData", "Hostname"), QCoreApplication::translate("NetworkData", "Vendor"), QCoreApplication::translate("NetworkData", "Model"),
                       QCoreApplication::translate("NetworkData", "Management IP"), QCoreApplication::translate("NetworkData", "Interfaces"), QCoreApplication::translate("NetworkData", "Links"), QCoreApplication::translate("NetworkData", "Notes")};
    header += extra;
    QList<QStringList> rows{header};
    for (const Document &doc : d.pages) {
        if (doc.isBackground)
            continue;
        for (const Node &n : doc.nodes) {
            int links = 0;
            for (const Link &l : doc.links)
                links += (l.fromNode == n.id) + (l.toNode == n.id);
            QStringList noteTitles;
            for (const Note &note : n.notes)
                noteTitles << note.title;
            QStringList r{doc.pageName, n.label, typeName ? typeName(n.stencilId) : n.stencilId,
                          n.properties.value("hostname").toString(), n.properties.value("vendor").toString(),
                          n.properties.value("model").toString(), n.properties.value("mgmtIp").toString(),
                          QString::number(interfacesOf(n.properties).size()), QString::number(links),
                          noteTitles.join(QStringLiteral(", "))};
            for (const QString &k : extra)
                r << n.properties.value(k).toString();
            rows << r;
        }
    }
    return rows;
}

QList<QStringList> linkInventory(const Drawing &d)
{
    QList<QStringList> rows{{QCoreApplication::translate("NetworkData", "Page"), QCoreApplication::translate("NetworkData", "From"), QCoreApplication::translate("NetworkData", "From interface"), QCoreApplication::translate("NetworkData", "To"), QCoreApplication::translate("NetworkData", "To interface"), QCoreApplication::translate("NetworkData", "Speed"),
                             QCoreApplication::translate("NetworkData", "VLAN"), QCoreApplication::translate("NetworkData", "Label")}};
    for (const Document &doc : d.pages) {
        if (doc.isBackground)
            continue;
        QHash<QString, QString> labels;
        for (const Node &n : doc.nodes)
            labels.insert(n.id, n.label);
        for (const Link &l : doc.links)
            rows << QStringList{doc.pageName, labels.value(l.fromNode), l.properties.value("fromIf").toString(),
                                labels.value(l.toNode), l.properties.value("toIf").toString(),
                                l.properties.value("speed").toString(), l.properties.value("vlan").toString(), l.label};
    }
    return rows;
}

QList<QStringList> interfaceInventory(const Drawing &d)
{
    QList<QStringList> rows{{QCoreApplication::translate("NetworkData", "Page"), QCoreApplication::translate("NetworkData", "Device"), QCoreApplication::translate("NetworkData", "Interface"), QCoreApplication::translate("NetworkData", "IP address"), QCoreApplication::translate("NetworkData", "VLAN"), QCoreApplication::translate("NetworkData", "Description")}};
    for (const Document &doc : d.pages) {
        if (doc.isBackground)
            continue;
        for (const Node &n : doc.nodes)
            for (const Interface &i : interfacesOf(n.properties))
                rows << QStringList{doc.pageName, n.label, i.name, i.ip, i.vlan, i.description};
    }
    return rows;
}

// --- IP checks ------------------------------------------------------------------------

QString ipWithoutMask(const QString &ip)
{
    return ip.section('/', 0, 0).trimmed();
}

QList<IpIssue> checkIpAddresses(const Drawing &d)
{
    QMap<QString, QList<IpUse>> byIp;   // normalised address → uses
    QMap<QString, QString> shown;       // normalised → as written
    QList<IpIssue> invalid;
    for (int p = 0; p < d.pages.size(); ++p) {
        for (const Node &n : d.pages[p].nodes) {
            QList<std::pair<QString, QString>> ips;   // where, ip
            const QString mgmt = n.properties.value("mgmtIp").toString().trimmed();
            if (!mgmt.isEmpty())
                ips << std::pair{QCoreApplication::translate("NetworkData", "Management IP"), mgmt};
            for (const Interface &i : interfacesOf(n.properties))
                if (!i.ip.trimmed().isEmpty())
                    ips << std::pair{i.name.isEmpty() ? QCoreApplication::translate("NetworkData", "Interface") : i.name, i.ip.trimmed()};
            // The management IP is usually also on an interface: count it once per device.
            QSet<QString> seen;
            for (const auto &[where, raw] : ips) {
                const IpUse use{p, n.id, oneLine(n.label), where};
                const QString addr = ipWithoutMask(raw);
                QHostAddress h;
                // The prefix after "/", if any, must be a number that fits the address.
                bool maskOk = true;
                if (raw.contains('/')) {
                    const int prefix = raw.section('/', 1).trimmed().toInt(&maskOk);
                    maskOk = maskOk && prefix >= 0 && raw.count('/') == 1;
                    if (maskOk && h.setAddress(addr))
                        maskOk = prefix <= (h.protocol() == QAbstractSocket::IPv6Protocol ? 128 : 32);
                }
                // Qt also reads "10.1" and "167772161" as IPv4: here they are typing mistakes.
                if (!maskOk || !h.setAddress(addr)
                    || (h.protocol() == QAbstractSocket::IPv4Protocol && addr.count('.') != 3)) {
                    invalid << IpIssue{raw, false, {use}};
                    continue;
                }
                const QString key = h.toString();
                if (seen.contains(key))
                    continue;
                seen.insert(key);
                byIp[key] << use;
                shown.insert(key, addr);
            }
        }
    }
    QList<IpIssue> out;
    for (auto it = byIp.cbegin(); it != byIp.cend(); ++it)
        if (it.value().size() > 1)
            out << IpIssue{shown.value(it.key()), true, it.value()};
    out += invalid;
    return out;
}

// --- Import --------------------------------------------------------------------------

Document importCsv(const CsvTable &dev, const CsvTable &lnk, const std::function<QString(const QString &)> &stencilFor,
                   QStringList *warnings)
{
    Document doc;
    const int cName = dev.column({"name", "label", "device", "nome", "dispositivo", "etichetta"});
    const int cType = dev.column({"type", "kind", "role", "tipo", "ruolo"});
    const int cHost = dev.column({"hostname", "host"});
    const int cVendor = dev.column({"vendor", "produttore", "marca"});
    const int cModel = dev.column({"model", "modello"});
    const int cIp = dev.column({"mgmtIp", "ip", "management ip", "mgmt ip", "ip address", "indirizzo ip"});
    QList<int> known{cName, cType, cHost, cVendor, cModel, cIp};

    QHash<QString, QString> idByName;   // lower-case name and hostname → id
    for (int r = 0; r < dev.rows.size(); ++r) {
        Node n;
        n.id = Document::newId();
        n.label = dev.value(r, cName);
        if (n.label.isEmpty())
            n.label = dev.value(r, cHost);
        if (n.label.isEmpty()) {
            if (warnings) *warnings << QCoreApplication::translate("NetworkData", "Row %1 has no device name: skipped.").arg(r + 2);
            continue;
        }
        const QString type = dev.value(r, cType);
        n.stencilId = stencilFor ? stencilFor(type.isEmpty() ? n.label : type) : type;
        auto put = [&n](const QString &key, const QString &v) { if (!v.isEmpty()) n.properties.insert(key, v); };
        put("hostname", dev.value(r, cHost));
        put("vendor", dev.value(r, cVendor));
        put("model", dev.value(r, cModel));
        put("mgmtIp", dev.value(r, cIp));
        for (int c = 0; c < dev.header.size(); ++c)
            if (!known.contains(c) && !dev.header[c].isEmpty())
                put(dev.header[c], dev.value(r, c));
        if (idByName.contains(n.label.toLower()) && warnings)
            *warnings << QCoreApplication::translate("NetworkData", "Device name \"%1\" appears twice: links use the first.").arg(n.label);
        if (!idByName.contains(n.label.toLower()))
            idByName.insert(n.label.toLower(), n.id);
        const QString host = n.properties.value("hostname").toString().toLower();
        if (!host.isEmpty() && !idByName.contains(host))
            idByName.insert(host, n.id);
        doc.nodes << n;
    }

    const int cFrom = lnk.column({"from", "source", "a", "da", "origine"});
    const int cTo = lnk.column({"to", "target", "b", "a_device", "verso", "destinazione"});
    const int cFromIf = lnk.column({"fromIf", "from interface", "source interface", "interfaccia da", "porta da"});
    const int cToIf = lnk.column({"toIf", "to interface", "target interface", "interfaccia a", "porta a"});
    const int cSpeed = lnk.column({"speed", "velocità", "velocita"});
    const int cVlan = lnk.column({"vlan"});
    const int cLabel = lnk.column({"label", "etichetta", "name", "nome"});
    if (!lnk.rows.isEmpty() && (cFrom < 0 || cTo < 0) && warnings)
        *warnings << QCoreApplication::translate("NetworkData", "The links file needs \"from\" and \"to\" columns.");
    for (int r = 0; r < lnk.rows.size() && cFrom >= 0 && cTo >= 0; ++r) {
        const QString a = lnk.value(r, cFrom), b = lnk.value(r, cTo);
        const QString ia = idByName.value(a.toLower()), ib = idByName.value(b.toLower());
        if (ia.isEmpty() || ib.isEmpty()) {
            if (warnings)
                *warnings << QCoreApplication::translate("NetworkData", "Link row %1: unknown device \"%2\".").arg(r + 2).arg(ia.isEmpty() ? a : b);
            continue;
        }
        Link l;
        l.id = Document::newId();
        l.fromNode = ia;
        l.toNode = ib;
        l.label = lnk.value(r, cLabel);
        auto put = [&l](const QString &key, const QString &v) { if (!v.isEmpty()) l.properties.insert(key, v); };
        put("fromIf", lnk.value(r, cFromIf));
        put("toIf", lnk.value(r, cToIf));
        put("speed", lnk.value(r, cSpeed));
        put("vlan", lnk.value(r, cVlan));
        doc.links << l;
    }
    return doc;
}

} // namespace netd
