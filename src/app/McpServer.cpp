// SPDX-License-Identifier: GPL-3.0-or-later
#include "app/McpServer.h"

#include <QHostAddress>
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkInterface>
#include <QPointer>
#include <QRandomGenerator>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>
#include <QRegularExpression>
#include <QUrl>
#include <QUuid>

namespace netd {

static constexpr qsizetype kMaxHeaders = 64 * 1024;
static constexpr qsizetype kMaxBody = 32 * 1024 * 1024;
static constexpr qsizetype kMaxBuffer = kMaxHeaders + kMaxBody + 4096;
static constexpr qsizetype kMaxBatch = 100;        // JSON-RPC messages in one POST
static constexpr qsizetype kMaxSessions = 64;      // remembered Mcp-Session-Id values
static constexpr int kMaxConnections = 32;         // open sockets at once
static constexpr int kIdleTimeoutMs = 2 * 60 * 1000;
static constexpr int kRequestTimeoutMs = 30 * 1000;
static constexpr int kCloseAbortMs = 2000;

// An IPv4 address that arrives as ::ffff:a.b.c.d on a dual-stack socket.
static QHostAddress plain(const QHostAddress &a)
{
    bool ok = false;
    const quint32 v4 = a.toIPv4Address(&ok);
    return ok ? QHostAddress(v4) : a;
}

static bool isLocal(const QHostAddress &a)
{
    return plain(a).isLoopback();
}

static bool isLocalHostName(const QByteArray &host)
{
    return host == "localhost" || host == "127.0.0.1" || host == "::1";
}

static bool isValidPort(const QByteArray &port)
{
    if (port.isEmpty() || port.size() > 5)
        return false;
    int value = 0;
    for (const char c : port) {
        if (c < '0' || c > '9')
            return false;
        value = value * 10 + (c - '0');
    }
    return value >= 1 && value <= 65535;
}

// A Host header that names this computer: localhost, 127.0.0.1 or [::1],
// optionally followed ONLY by :<port>.
static bool localHost(const QByteArray &hostPort)
{
    const QByteArray raw = hostPort.trimmed().toLower();
    if (raw.isEmpty())
        return false;
    if (raw.startsWith('[')) {
        const qsizetype end = raw.indexOf(']');
        if (end < 0)
            return false;
        const QByteArray host = raw.mid(1, end - 1);
        if (host != "::1")
            return false;
        const QByteArray rest = raw.mid(end + 1);
        if (rest.isEmpty())
            return true;
        return rest.startsWith(':') && isValidPort(rest.mid(1));
    }
    const qsizetype colon = raw.indexOf(':');
    if (colon >= 0) {
        if (raw.indexOf(':', colon + 1) >= 0)
            return false;
        const QByteArray host = raw.left(colon);
        const QByteArray port = raw.mid(colon + 1);
        return (host == "localhost" || host == "127.0.0.1") && isValidPort(port);
    }
    return raw == "localhost" || raw == "127.0.0.1";
}

// An Origin header from a local http/https page (no userinfo, path, query or fragment).
static bool localOrigin(const QByteArray &origin)
{
    const QByteArray trimmed = origin.trimmed();
    const QUrl u(QString::fromLatin1(trimmed), QUrl::StrictMode);
    if (!u.isValid())
        return false;
    const QString scheme = u.scheme().toLower();
    if (scheme != QLatin1String("http") && scheme != QLatin1String("https"))
        return false;
    if (!u.userInfo().isEmpty() || u.hasQuery() || u.hasFragment())
        return false;
    if (!u.path().isEmpty() && u.path() != QLatin1String("/"))
        return false;
    return isLocalHostName(u.host().toLower().toLatin1());
}

static bool parseUnsignedLength(const QByteArray &text, qint64 *out)
{
    if (text.isEmpty() || text.size() > 15)
        return false;
    qint64 value = 0;
    for (const char c : text) {
        if (c < '0' || c > '9')
            return false;
        value = value * 10 + (c - '0');
    }
    *out = value;
    return true;
}

// Same length, same bytes, in a time that does not depend on where they differ.
static bool sameSecret(const QByteArray &a, const QByteArray &b)
{
    if (a.isEmpty() || a.size() != b.size())
        return false;
    unsigned char diff = 0;
    for (qsizetype i = 0; i < a.size(); ++i)
        diff |= static_cast<unsigned char>(a[i] ^ b[i]);
    return diff == 0;
}

bool McpServer::addressAllowed(const QHostAddress &peer, const QString &allowed)
{
    const QHostAddress a = plain(peer);
    if (a.isLoopback())
        return true;
    QStringList entries = allowed.split(QRegularExpression(QStringLiteral("[,;\\s]+")), Qt::SkipEmptyParts);
    if (entries.isEmpty())
        entries = {QStringLiteral("10.0.0.0/8"), QStringLiteral("172.16.0.0/12"), QStringLiteral("192.168.0.0/16"),
                   QStringLiteral("100.64.0.0/10"), QStringLiteral("169.254.0.0/16"), QStringLiteral("fc00::/7"),
                   QStringLiteral("fe80::/10")};
    for (const QString &e : entries) {
        if (e == QLatin1String("*"))
            return true;
        if (e.contains('/')) {
            const auto subnet = QHostAddress::parseSubnet(e);
            if (subnet.second >= 0 && a.isInSubnet(subnet))
                return true;
        } else if (QHostAddress(e).isEqual(a, QHostAddress::TolerantConversion)) {
            return true;
        }
    }
    return false;
}

QStringList McpServer::lanAddresses()
{
    QStringList v4, v6;
    for (const QNetworkInterface &nif : QNetworkInterface::allInterfaces()) {
        if (!nif.flags().testFlag(QNetworkInterface::IsUp) || nif.flags().testFlag(QNetworkInterface::IsLoopBack))
            continue;
        for (const QNetworkAddressEntry &e : nif.addressEntries()) {
            const QHostAddress a = e.ip();
            if (a.protocol() == QAbstractSocket::IPv4Protocol)
                v4 << a.toString();
            else if (a.protocol() == QAbstractSocket::IPv6Protocol && !a.isLinkLocal())
                v6 << a.toString();
        }
    }
    return v4 + v6;
}

QByteArray McpServer::newToken()
{
    QByteArray raw(32, Qt::Uninitialized);
    QRandomGenerator::system()->fillRange(reinterpret_cast<quint32 *>(raw.data()), raw.size() / 4);
    return raw.toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals);
}

void McpServer::setNetworkAccess(bool enabled, const QByteArray &token, const QString &allowed)
{
    m_network = enabled && !token.isEmpty();   // never open to the network without a token
    m_token = token;
    m_allowed = allowed;
}

McpServer::McpServer(McpHost host, std::function<Drawing()> drawing,
                     std::function<void(const Drawing &, const McpEngine::Change &)> apply, QObject *parent)
    : QObject(parent), m_engine(std::move(host)), m_drawing(std::move(drawing)), m_apply(std::move(apply))
{
}

McpServer::~McpServer()
{
    stop();
}

bool McpServer::start(quint16 port, QString *error)
{
    stop();
    m_server = new QTcpServer(this);
    if (!m_server->listen(m_network ? QHostAddress::Any : QHostAddress::LocalHost, port)) {
        if (error) *error = m_server->errorString();
        delete m_server;
        m_server = nullptr;
        return false;
    }
    connect(m_server, &QTcpServer::newConnection, this, [this] {
        while (QTcpSocket *s = m_server->nextPendingConnection()) {
            if (!isLocal(s->peerAddress()) && !(m_network && addressAllowed(s->peerAddress(), m_allowed))) {
                s->abort();
                s->deleteLater();
                continue;
            }
            if (m_buffers.size() >= kMaxConnections) {
                respond(s, 503, R"({"error":"Too many connections"})");
                connect(s, &QTcpSocket::disconnected, s, &QObject::deleteLater);
                QTimer::singleShot(kCloseAbortMs, s, [s] { s->abort(); });
                s->disconnectFromHost();
                continue;
            }
            m_buffers.insert(s, {});
            // Sockets that stay quiet are closed; slow incomplete requests hit a hard deadline.
            auto *idle = new QTimer(s);
            idle->setSingleShot(true);
            idle->setInterval(kIdleTimeoutMs);
            connect(idle, &QTimer::timeout, s, [s] { s->abort(); });
            idle->start();
            auto *reqTimer = new QTimer(s);
            reqTimer->setSingleShot(true);
            reqTimer->setInterval(kRequestTimeoutMs);
            connect(reqTimer, &QTimer::timeout, s, [s] { s->abort(); });
            m_reqTimers.insert(s, reqTimer);
            connect(s, &QTcpSocket::readyRead, this, [this, s, idle] {
                idle->start();
                onReadyRead(s);
            });
            connect(s, &QTcpSocket::disconnected, this, [this, s] {
                m_buffers.remove(s);
                m_reqTimers.remove(s);
                // Inside onReadyRead() the socket's own code is still on the
                // stack: there, the outer call deletes it when it is done.
                if (!m_busy.contains(s))
                    s->deleteLater();
            });
        }
    });
    return true;
}

void McpServer::stop()
{
    if (!m_server)
        return;
    for (QTcpSocket *s : m_buffers.keys())
        s->abort();
    for (QTcpSocket *s : std::as_const(m_busy))
        s->setParent(nullptr);   // not deleted with the server: see onReadyRead()
    m_buffers.clear();
    m_reqTimers.clear();
    m_busy.clear();
    m_sessions.clear();
    m_server->close();
    m_server->deleteLater();
    m_server = nullptr;
}

bool McpServer::isRunning() const
{
    return m_server && m_server->isListening();
}

quint16 McpServer::port() const
{
    return m_server ? m_server->serverPort() : 0;
}

QString McpServer::url() const
{
    QString host = QStringLiteral("127.0.0.1");
    if (m_network) {
        const QString lan = lanAddresses().value(0);
        if (!lan.isEmpty())
            host = lan.contains(':') ? '[' + lan + ']' : lan;
    }
    return QStringLiteral("http://%1:%2/mcp").arg(host).arg(port());
}

void McpServer::respond(QTcpSocket *s, int status, const QByteArray &body,
                        const QList<std::pair<QByteArray, QByteArray>> &headers)
{
    static const QHash<int, QByteArray> reasons{{200, "OK"}, {202, "Accepted"}, {400, "Bad Request"},
                                                 {401, "Unauthorized"}, {403, "Forbidden"}, {404, "Not Found"},
                                                 {405, "Method Not Allowed"}, {413, "Payload Too Large"},
                                                 {415, "Unsupported Media Type"}, {503, "Service Unavailable"}};
    QByteArray out = "HTTP/1.1 " + QByteArray::number(status) + ' ' + reasons.value(status, "OK") + "\r\n";
    if (!body.isEmpty())
        out += "Content-Type: application/json\r\n";
    out += "Content-Length: " + QByteArray::number(body.size()) + "\r\n";
    for (const auto &[k, v] : headers)
        out += k + ": " + v + "\r\n";
    out += "\r\n" + body;
    s->write(out);
}

QJsonObject McpServer::handleOne(const QJsonObject &msg, bool readOnly)
{
    if (msg.value("method").toString() == QLatin1String("initialize")) {
        const QJsonObject info = msg.value("params").toObject().value("clientInfo").toObject();
        emit clientConnected(info.value("title").toString(info.value("name").toString()));
    }
    Drawing d = m_drawing();
    McpEngine::Change change;
    const QJsonObject reply = m_engine.handle(msg, d, &change, readOnly);
    // A tool that failed half way leaves nothing behind.
    const bool failed = reply.value("result").toObject().value("isError").toBool();
    if (!failed && (!change.pages.isEmpty() || change.structure)) {
        m_apply(d, change);
        emit toolCalled(change.summary);
    }
    return reply;
}

void McpServer::onReadyRead(QTcpSocket *s)
{
    if (!m_buffers.contains(s)) {   // closing after an error: the rest is thrown away
        s->skip(s->bytesAvailable());
        return;
    }
    auto closeOnError = [&](int status, const QByteArray &errBody) {
        respond(s, status, errBody);
        m_buffers.remove(s);
        m_reqTimers.remove(s);
        QTimer::singleShot(kCloseAbortMs, s, [s] { s->abort(); });
        s->disconnectFromHost();
    };
    {
        QByteArray &inBuf = m_buffers[s];
        const qsizetype room = kMaxBuffer - inBuf.size();
        if (room <= 0) {
            closeOnError(413, {});
            return;
        }
        inBuf += s->read(room + 1);
        if (inBuf.size() > kMaxBuffer) {
            closeOnError(413, {});
            return;
        }
        if (QTimer *rt = m_reqTimers.value(s); rt && !inBuf.isEmpty() && !rt->isActive())
            rt->start();
    }
    if (m_busy.contains(s))
        return;   // outer loop on this socket will process the appended bytes
    // A tool may run a nested event loop (a page with a map waits for its tiles).
    // Meanwhile the client may go away or the server stop: `s` stays alive until here.
    const QPointer<McpServer> self(this);
    struct BusyGuard {
        const QPointer<McpServer> &server;
        QTcpSocket *socket;
        ~BusyGuard()
        {
            if (server)
                server->m_busy.remove(socket);
            if (socket->state() == QAbstractSocket::UnconnectedState)
                socket->deleteLater();
        }
    } busy{self, s};
    m_busy.insert(s);

    while (true) {
        if (!m_buffers.contains(s))
            return;
        QByteArray method, target, body;
        QHash<QByteArray, QByteArray> h;
        {
            QByteArray &buf = m_buffers[s];
            if (buf.isEmpty()) {
                if (QTimer *rt = m_reqTimers.value(s))
                    rt->stop();
                return;
            }
            const qsizetype headerEnd = buf.indexOf("\r\n\r\n");
            if (headerEnd < 0) {
                if (buf.size() > kMaxHeaders) {
                    closeOnError(413, {});
                }
                return;
            }
            if (headerEnd > kMaxHeaders) {
                closeOnError(413, {});
                return;
            }
            const QList<QByteArray> lines = buf.left(headerEnd).split('\n');
            const QList<QByteArray> request = lines.value(0).trimmed().split(' ');
            method = request.value(0);
            target = request.value(1);
            bool badHeaders = request.size() != 3 || !request.value(2).startsWith("HTTP/1.");
            for (int i = 1; i < lines.size(); ++i) {
                const qsizetype colon = lines[i].indexOf(':');
                if (colon <= 0) {
                    badHeaders = true;
                    continue;
                }
                const QByteArray rawKey = lines[i].left(colon);
                const QByteArray key = rawKey.trimmed().toLower();
                if (rawKey != rawKey.trimmed())
                    badHeaders = true;
                // Security-sensitive headers must appear at most once.
                if (h.contains(key)
                    && (key == "content-length" || key == "host" || key == "origin"
                        || key == "authorization" || key == "content-type"))
                    badHeaders = true;
                h.insert(key, lines[i].mid(colon + 1).trimmed());
            }
            qint64 length = 0;
            const bool lengthOk = !h.contains("content-length") || parseUnsignedLength(h.value("content-length"), &length);
            // No chunked bodies, and a length that is a plain non-negative number.
            if (badHeaders || !lengthOk || length < 0 || h.contains("transfer-encoding")) {
                closeOnError(400, R"({"error":"Bad request headers"})");
                return;
            }
            if (length > kMaxBody) {
                closeOnError(413, {});
                return;
            }
            if (buf.size() < headerEnd + 4 + length)
                return;   // wait for the rest of the body
            body = buf.mid(headerEnd + 4, length);
            buf.remove(0, headerEnd + 4 + length);
            if (QTimer *rt = m_reqTimers.value(s)) {
                if (buf.isEmpty()) rt->stop();
                else rt->start();
            }
        }   // drop reference into m_buffers before handleOne() may re-enter the event loop

        const bool wantClose = h.value("connection").toLower().contains("close");

        // Computers of the network must show the token. A program here may
        // send it too, and then any Origin is fine: a web page cannot know it.
        const QByteArray auth = h.value("authorization");
        const QByteArray given = auth.size() > 7 && auth.left(7).toLower() == "bearer " ? auth.mid(7).trimmed() : QByteArray();
        const bool full = sameSecret(given, m_token);
        const bool reader = !full && sameSecret(given, m_readToken);
        const bool authorized = full || reader;
        // A token decides the level; without one, this computer gets its own level.
        const bool readOnly = reader || (!authorized && m_localReadOnly);
        if (!authorized && (!isLocal(s->peerAddress()) || !auth.isEmpty())) {
            respond(s, 401, R"json({"error":"Missing or wrong token: send Authorization: Bearer <token> (NetDraft: AI → Connect an AI Assistant)"})json",
                    {{"WWW-Authenticate", "Bearer realm=\"NetDraft\""}});
            if (wantClose) { s->disconnectFromHost(); return; }
            continue;
        }
        if (!authorized) {
            // Web pages must not drive the app. A page of another site sends its
            // Origin (or "null" from a sandboxed frame or a file); after DNS
            // rebinding it also sends its own name as Host. Without a token, only
            // local names are accepted for both.
            if (!localHost(h.value("host"))) {
                respond(s, 403, R"({"error":"Host not allowed"})");
                if (wantClose) { s->disconnectFromHost(); return; }
                continue;
            }
            const QByteArray origin = h.value("origin");
            if (!origin.isEmpty() && !localOrigin(origin)) {
                respond(s, 403, R"({"error":"Origin not allowed"})");
                if (wantClose) { s->disconnectFromHost(); return; }
                continue;
            }
        }
        const QByteArray path = target.split('?').value(0);
        if (path != "/mcp" && path != "/") {
            respond(s, 404, {});
            continue;
        }
        if (method == "GET") {   // no server-to-client stream
            respond(s, 405, {}, {{"Allow", "POST, DELETE"}});
            continue;
        }
        // A session id that this server did not give (or that was ended): the
        // client must initialize again (MCP: 404 Not Found).
        const QByteArray session = h.value("mcp-session-id");
        if (!session.isEmpty() && !m_sessions.contains(session)) {
            respond(s, 404, R"({"error":"Unknown or ended session: initialize again"})");
            continue;
        }
        if (method == "DELETE") {
            if (readOnly) {
                respond(s, 403, R"({"error":"Read-only access"})");
                continue;
            }
            m_sessions.removeAll(session);
            respond(s, 200, {});
            continue;
        }
        if (method != "POST") {
            respond(s, 405, {}, {{"Allow", "POST, DELETE"}});
            continue;
        }
        // JSON only. A web page can send text/plain or a form without asking the
        // browser first (no CORS preflight); application/json it cannot.
        if (!h.value("content-type").toLower().startsWith("application/json")) {
            respond(s, 415, R"({"error":"Send Content-Type: application/json"})");
            continue;
        }
        QJsonParseError err;
        const QJsonDocument in = QJsonDocument::fromJson(body, &err);
        if (err.error != QJsonParseError::NoError) {
            respond(s, 400, QJsonDocument(QJsonObject{{"jsonrpc", "2.0"}, {"id", QJsonValue::Null},
                                                      {"error", QJsonObject{{"code", -32700}, {"message", err.errorString()}}}})
                                .toJson(QJsonDocument::Compact));
            continue;
        }
        QList<std::pair<QByteArray, QByteArray>> headers;
        bool initializing = false;
        QByteArray out;
        if (in.isArray() && in.array().size() > kMaxBatch) {
            respond(s, 413, R"({"error":"Too many messages in one batch"})");
            continue;
        }
        if (in.isArray()) {
            QJsonArray replies;
            for (const QJsonValue &v : in.array()) {
                initializing |= v.toObject().value("method").toString() == QLatin1String("initialize");
                const QJsonObject r = handleOne(v.toObject(), readOnly);
                if (!self || !m_buffers.contains(s))
                    return;
                if (!r.isEmpty()) replies.append(r);
            }
            if (!replies.isEmpty()) out = QJsonDocument(replies).toJson(QJsonDocument::Compact);
        } else {
            initializing = in.object().value("method").toString() == QLatin1String("initialize");
            const QJsonObject r = handleOne(in.object(), readOnly);
            if (!self || !m_buffers.contains(s))
                return;
            if (!r.isEmpty()) out = QJsonDocument(r).toJson(QJsonDocument::Compact);
        }
        // Read-only clients get no session (it is optional): opening many must not
        // push out those of the clients with full access.
        if (initializing && !readOnly) {
            const QByteArray id = QUuid::createUuid().toString(QUuid::WithoutBraces).toLatin1();
            m_sessions << id;
            while (m_sessions.size() > kMaxSessions) m_sessions.removeFirst();
            headers << std::pair{QByteArray("Mcp-Session-Id"), id};
        }
        if (out.isEmpty())
            respond(s, 202, {}, headers);
        else
            respond(s, 200, out, headers);
        if (wantClose) {
            s->disconnectFromHost();
            return;
        }
    }
}

} // namespace netd
