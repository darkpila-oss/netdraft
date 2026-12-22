// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/Csv.h"
#include "core/Document.h"

#include <functional>

namespace netd {

// One row of a device's interface table, kept in properties["interfaces"].
struct Interface {
    QString name;        // Gi0/1, eth0, port 12…
    QString ip;          // 10.0.0.1/24 (mask optional)
    QString vlan;
    QString description;
    bool operator==(const Interface &o) const
    {
        return name == o.name && ip == o.ip && vlan == o.vlan && description == o.description;
    }
};
QList<Interface> interfacesOf(const QVariantMap &props);
void setInterfaces(QVariantMap &props, const QList<Interface> &ifs);

// A file or a link kept with a device or link, in properties["attachments"]:
// an embedded file (data set: a config backup, a datasheet PDF, a photo of the
// rack) or a reference (url set: vendor documentation, a wiki page, a file path).
struct Attachment {
    QString name;        // shown name; for files, the file name
    QString url;         // http(s)://, file:// or a plain path; empty for embedded files
    QByteArray data;     // embedded file content
    QString description;
    bool isFile() const { return url.isEmpty(); }
    bool isText() const;  // embedded and readable as text (configs, logs…)
    bool operator==(const Attachment &o) const
    {
        return name == o.name && url == o.url && data == o.data && description == o.description;
    }
};
QList<Attachment> attachmentsOf(const QVariantMap &props);
// The file name under which an embedded file may be handed to the system, or
// empty when it must not be opened directly. Common documents and pictures keep
// their name; other text (a "running-config" without extension) is opened as a
// .txt copy. `program`: refused because it can run code.
QString attachmentOpenName(const Attachment &a, bool *program = nullptr);
void setAttachments(QVariantMap &props, const QList<Attachment> &list);

// A typed relation from a device to another device (of any page), in
// properties["relations"]: "depends on", "protected by", "powered by"…
struct Relation {
    QString type;
    QString target;      // node id
    QString description;
    bool operator==(const Relation &o) const
    {
        return type == o.type && target == o.target && description == o.description;
    }
};
QList<Relation> relationsOf(const QVariantMap &props);
void setRelations(QVariantMap &props, const QList<Relation> &list);
const QStringList &relationTypes();      // suggested types, translated

// Keys holding structured data (interfaces, attachments, relations): not shown
// or exported as plain custom fields.
bool isStructuredKey(const QString &key);

// Property keys with their own field in the Properties panel.
const QStringList &standardNodeKeys();   // hostname, vendor, model, mgmtIp
const QStringList &standardLinkKeys();   // fromIf, toIf, speed, vlan

// --- Search ---------------------------------------------------------------------
struct SearchHit {
    int page = 0;
    QString itemId;
    QString kind;      // device, link, text
    QString title;     // label of the item
    QString where;     // which field matched: Label, Hostname, Note "running-config"…
    QString snippet;   // the matching text, shortened
};
QList<SearchHit> searchDrawing(const Drawing &d, const QString &query);

// --- Inventory -------------------------------------------------------------------
// Rows (header first) ready for writeCsv(). typeName maps a stencil id to a name.
QList<QStringList> deviceInventory(const Drawing &d, const std::function<QString(const QString &)> &typeName);
QList<QStringList> linkInventory(const Drawing &d);
QList<QStringList> interfaceInventory(const Drawing &d);

// --- IP checks ---------------------------------------------------------------------
struct IpUse {
    int page = 0;
    QString nodeId;
    QString device;
    QString where;     // "Management IP" or the interface name
};
struct IpIssue {
    QString ip;
    bool duplicate = false;   // false: not a valid IPv4/IPv6 address
    QList<IpUse> uses;
};
QList<IpIssue> checkIpAddresses(const Drawing &d);
QString ipWithoutMask(const QString &ip);

// --- Import ------------------------------------------------------------------------
// Devices: one row per device; recognised columns (any language-neutral alias):
//   name/label/device, type/kind, hostname, vendor, model, ip/mgmtIp; every other
//   column becomes a custom property. Links: from, to, fromIf, toIf, speed, vlan, label.
// stencilFor maps the type text to a stencil id. Positions are left at 0: lay out after.
Document importCsv(const CsvTable &devices, const CsvTable &links,
                   const std::function<QString(const QString &)> &stencilFor, QStringList *warnings = nullptr);

} // namespace netd
