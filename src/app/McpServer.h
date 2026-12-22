// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/McpEngine.h"

#include <QHash>
#include <QObject>
#include <QSet>
#include <functional>
#include <memory>

class QHostAddress;
class QTcpServer;
class QTcpSocket;
class QTimer;

namespace netd {

// MCP over Streamable HTTP (JSON responses, no SSE) inside the open app: an AI
// assistant changes the drawing on screen, one undo step per tool call.
// By default only programs on this computer can connect (127.0.0.1) and
// browser pages from other sites are refused (Origin check). With network
// access on, computers of the local network can connect too: they must send
// "Authorization: Bearer <token>" and come from an allowed address.
// Two tokens, two levels: the read token only lets the assistant look
// (list, search, check, render), the full token also lets it change things.
class McpServer : public QObject {
    Q_OBJECT
public:
    // apply: put the changed drawing back on screen. drawing: the current one.
    McpServer(McpHost host, std::function<Drawing()> drawing,
              std::function<void(const Drawing &, const McpEngine::Change &)> apply, QObject *parent = nullptr);
    ~McpServer() override;

    // Network access, used from the next start(). allowed: addresses or
    // subnets ("192.168.1.0/24", "10.0.0.5", "*" for any) separated by
    // commas or spaces; empty means private and link-local addresses.
    void setNetworkAccess(bool enabled, const QByteArray &token, const QString &allowed = {});
    // Token that gives read-only access (from this computer or the network).
    void setReadToken(const QByteArray &token) { m_readToken = token; }
    // Programs on this computer without a token: read only, or full (default).
    void setLocalReadOnly(bool readOnly) { m_localReadOnly = readOnly; }
    bool networkAccess() const { return m_network; }

    bool start(quint16 port, QString *error = nullptr);
    void stop();
    bool isRunning() const;
    quint16 port() const;
    QString url() const;   // on this computer, or on the first LAN address with network access

    // IPv4 addresses (then IPv6) of this computer on its networks.
    static QStringList lanAddresses();
    // A new random token, URL safe.
    static QByteArray newToken();
    // Whether a peer may connect, given the allowed list (see setNetworkAccess).
    static bool addressAllowed(const QHostAddress &peer, const QString &allowed);

signals:
    void toolCalled(const QString &summary);
    void clientConnected(const QString &client);

private:
    void onReadyRead(QTcpSocket *s);
    void respond(QTcpSocket *s, int status, const QByteArray &body, const QList<std::pair<QByteArray, QByteArray>> &headers = {});
    QJsonObject handleOne(const QJsonObject &msg, bool readOnly);

    McpEngine m_engine;
    std::function<Drawing()> m_drawing;
    std::function<void(const Drawing &, const McpEngine::Change &)> m_apply;
    QTcpServer *m_server = nullptr;
    QHash<QTcpSocket *, QByteArray> m_buffers;
    QHash<QTcpSocket *, QTimer *> m_reqTimers;   // hard per-request deadline (anti-Slowloris)
    QSet<QTcpSocket *> m_busy;      // sockets currently inside onReadyRead (no re-entrancy)
    QList<QByteArray> m_sessions;   // Mcp-Session-Id values given out
    bool m_network = false;
    QByteArray m_token;
    QByteArray m_readToken;
    bool m_localReadOnly = false;
    QString m_allowed;
};

} // namespace netd
