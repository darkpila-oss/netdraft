// SPDX-License-Identifier: GPL-3.0-or-later
// The in-app MCP server over HTTP: local access, and access from the network
// with a token.
#include "app/McpServer.h"

#include <QHostAddress>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QPointer>
#include <QSignalSpy>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTest>
#include <vector>

using namespace netd;

class TestMcpServer : public QObject {
    Q_OBJECT

    std::unique_ptr<McpServer> makeServer()
    {
        McpHost h;
        h.name = QStringLiteral("NetDraft test");
        h.currentPage = [] { return 0; };
        return std::make_unique<McpServer>(h, [] { return Drawing{}; },
                                           [](const Drawing &, const McpEngine::Change &) {});
    }

    // POSTs initialize; returns the HTTP status (0 if the connection failed).
    int initialize(const QString &url, const QByteArray &token = {}, const QByteArray &origin = {})
    {
        QNetworkAccessManager net;
        QNetworkRequest req{QUrl(url)};
        req.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
        if (!token.isEmpty()) req.setRawHeader("Authorization", "Bearer " + token);
        if (!origin.isEmpty()) req.setRawHeader("Origin", origin);
        const QByteArray body = R"({"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-06-18","capabilities":{},"clientInfo":{"name":"t","version":"1"}}})";
        QNetworkReply *r = net.post(req, body);
        QSignalSpy done(r, &QNetworkReply::finished);
        done.wait(5000);
        const int status = r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        r->deleteLater();
        return status;
    }

    // An IPv4 address of this computer that a server listening on all
    // addresses can be reached at (CI machines have odd interfaces).
    static QString reachableLan()
    {
        QTcpServer probe;
        if (!probe.listen(QHostAddress::Any))
            return {};
        for (const QString &a : McpServer::lanAddresses()) {
            if (a.contains(':'))
                continue;
            QTcpSocket s;
            s.connectToHost(a, probe.serverPort());
            if (s.waitForConnected(1000))
                return a;
        }
        return {};
    }

private slots:
    void allowedAddresses()
    {
        QVERIFY(McpServer::addressAllowed(QHostAddress("127.0.0.1"), {}));
        QVERIFY(McpServer::addressAllowed(QHostAddress("::ffff:192.168.1.20"), {}));
        QVERIFY(McpServer::addressAllowed(QHostAddress("10.1.2.3"), {}));
        QVERIFY(McpServer::addressAllowed(QHostAddress("100.101.1.2"), {}));   // Tailscale
        QVERIFY(McpServer::addressAllowed(QHostAddress("fd12::1"), {}));
        QVERIFY(!McpServer::addressAllowed(QHostAddress("8.8.8.8"), {}));
        QVERIFY(McpServer::addressAllowed(QHostAddress("192.168.5.9"), "192.168.5.0/24, 10.0.0.5"));
        QVERIFY(McpServer::addressAllowed(QHostAddress("10.0.0.5"), "192.168.5.0/24, 10.0.0.5"));
        QVERIFY(!McpServer::addressAllowed(QHostAddress("10.0.0.6"), "192.168.5.0/24, 10.0.0.5"));
        QVERIFY(!McpServer::addressAllowed(QHostAddress("192.168.1.20"), "192.168.5.0/24"));
        QVERIFY(McpServer::addressAllowed(QHostAddress("8.8.8.8"), "*"));
    }

    void tokens()
    {
        const QByteArray a = McpServer::newToken(), b = McpServer::newToken();
        QCOMPARE(a.size(), 43);
        QVERIFY(a != b);
    }

    void localOnlyByDefault()
    {
        auto server = makeServer();
        QVERIFY(server->start(0));
        QVERIFY(!server->networkAccess());
        QVERIFY(server->url().startsWith("http://127.0.0.1:"));
        QCOMPARE(initialize(server->url()), 200);
        QCOMPARE(initialize(server->url(), {}, "https://evil.example"), 403);
        const QString lan = reachableLan();
        if (lan.isEmpty())
            QSKIP("no IPv4 network address");
        QCOMPARE(initialize(QStringLiteral("http://%1:%2/mcp").arg(lan).arg(server->port())), 0);   // not listening there
    }

    void networkNeedsToken()
    {
        const QString lan = reachableLan();
        if (lan.isEmpty())
            QSKIP("no IPv4 network address");
        auto server = makeServer();
        const QByteArray token = McpServer::newToken();
        server->setNetworkAccess(true, token, QStringLiteral("*"));
        QVERIFY(server->start(0));
        QVERIFY(server->networkAccess());
        const QString url = QStringLiteral("http://%1:%2/mcp").arg(lan).arg(server->port());
        QVERIFY(server->url().startsWith("http://"));
        QCOMPARE(initialize(url), 401);
        QCOMPARE(initialize(url, "wrong"), 401);
        QCOMPARE(initialize(url, token), 200);
        QCOMPARE(initialize(url, token, "http://other-pc:8080"), 200);   // a web client with the token
        // This computer still works without the token.
        QCOMPARE(initialize(QStringLiteral("http://127.0.0.1:%1/mcp").arg(server->port())), 200);
    }

    void networkAddressNotAllowed()
    {
        const QString lan = reachableLan();
        if (lan.isEmpty())
            QSKIP("no IPv4 network address");
        auto server = makeServer();
        const QByteArray token = McpServer::newToken();
        server->setNetworkAccess(true, token, QStringLiteral("203.0.113.0/24"));
        QVERIFY(server->start(0));
        const QString url = QStringLiteral("http://%1:%2/mcp").arg(lan).arg(server->port());
        QCOMPARE(initialize(url, token), 0);   // connection closed at once
    }

    // POSTs a JSON-RPC message, returns the parsed reply.
    QJsonObject rpc(const QString &url, const QByteArray &token, const QByteArray &body)
    {
        QNetworkAccessManager net;
        QNetworkRequest req{QUrl(url)};
        req.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
        if (!token.isEmpty()) req.setRawHeader("Authorization", "Bearer " + token);
        QNetworkReply *r = net.post(req, body);
        QSignalSpy done(r, &QNetworkReply::finished);
        done.wait(5000);
        const QJsonObject o = QJsonDocument::fromJson(r->readAll()).object();
        r->deleteLater();
        return o;
    }

    void readOnlyToken()
    {
        auto server = makeServer();
        const QByteArray full = McpServer::newToken(), read = McpServer::newToken();
        server->setNetworkAccess(false, full);
        server->setReadToken(read);
        QVERIFY(server->start(0));
        const QString url = server->url();
        const QByteArray list = R"({"jsonrpc":"2.0","id":2,"method":"tools/list"})";
        const QByteArray add = R"({"jsonrpc":"2.0","id":3,"method":"tools/call","params":{"name":"add_text","arguments":{"text":"hi"}}})";
        auto names = [](const QJsonObject &reply) {
            QStringList n;
            for (const QJsonValue &v : reply.value("result").toObject().value("tools").toArray())
                n << v.toObject().value("name").toString();
            return n;
        };
        const QStringList all = names(rpc(url, {}, list));
        const QStringList ro = names(rpc(url, read, list));
        QVERIFY(all.contains("add_device"));
        QVERIFY(ro.contains("get_overview"));
        QVERIFY(!ro.contains("add_device"));
        QVERIFY(!ro.contains("delete"));
        QVERIFY(ro.size() < all.size());
        QVERIFY(rpc(url, read, add).value("result").toObject().value("isError").toBool());
        QVERIFY(!rpc(url, full, add).value("result").toObject().value("isError").toBool());
        QVERIFY(rpc(url, "wrong", list).isEmpty() || rpc(url, "wrong", list).contains("error"));
        // This computer, read only without a token; the full token still works.
        server->setLocalReadOnly(true);
        QCOMPARE(names(rpc(url, {}, list)), ro);
        QCOMPARE(names(rpc(url, full, list)), all);
    }

    void noTokenNoNetwork()
    {
        auto server = makeServer();
        server->setNetworkAccess(true, {});
        QVERIFY(!server->networkAccess());
    }

    // Raw HTTP, for headers QNetworkAccessManager would not send. Returns the status line.
    // The status line of the answer, or all its headers.
    static QByteArray raw(quint16 port, const QByteArray &request, const QByteArray &until = "\r\n")
    {
        // The server runs in this thread: wait with the event loop running.
        QTcpSocket s;
        s.connectToHost(QHostAddress::LocalHost, port);
        if (!QTest::qWaitFor([&] { return s.state() == QAbstractSocket::ConnectedState; }, 3000)) return {};
        s.write(request);
        QByteArray in;
        (void)QTest::qWaitFor([&] {
            in += s.readAll();
            return in.contains(until);
        }, 3000);
        return in.left(in.indexOf(until));
    }
    static QByteArray post(const QByteArray &headers, const QByteArray &body)
    {
        return "POST /mcp HTTP/1.1\r\n" + headers + "Content-Length: " + QByteArray::number(body.size()) + "\r\n\r\n" + body;
    }

    // Security audit: web pages cannot drive the app without the token.
    void webPagesRefused()
    {
        auto server = makeServer();
        QVERIFY(server->start(0));
        const quint16 port = server->port();
        const QByteArray init = R"({"jsonrpc":"2.0","id":1,"method":"initialize","params":{}})";
        const QByteArray ok = "Host: 127.0.0.1\r\nContent-Type: application/json\r\n";
        QVERIFY(raw(port, post(ok, init)).contains(" 200 "));
        QVERIFY(raw(port, post("Host: localhost:47800\r\nContent-Type: application/json; charset=utf-8\r\n", init)).contains(" 200 "));
        // Sandboxed frame or file: page.
        QVERIFY(raw(port, post(ok + "Origin: null\r\n", init)).contains(" 403 "));
        // DNS rebinding: the page's own name as Host.
        QVERIFY(raw(port, post("Host: evil.example:47800\r\nContent-Type: application/json\r\n", init)).contains(" 403 "));
        QVERIFY(raw(port, post("Content-Type: application/json\r\n", init)).contains(" 403 "));   // no Host
        // A "simple" request a page can send without a CORS preflight.
        QVERIFY(raw(port, post("Host: 127.0.0.1\r\nContent-Type: text/plain\r\n", init)).contains(" 415 "));
        QCOMPARE(initialize(server->url(), {}, "http://localhost:3000"), 200);
    }

    void badLengthRefused()
    {
        auto server = makeServer();
        QVERIFY(server->start(0));
        const quint16 port = server->port();
        const QByteArray head = "POST /mcp HTTP/1.1\r\nHost: 127.0.0.1\r\nContent-Type: application/json\r\n";
        QVERIFY(raw(port, head + "Content-Length: -100\r\n\r\n").contains(" 400 "));
        QVERIFY(raw(port, head + "Content-Length: abc\r\n\r\n").contains(" 400 "));
        QVERIFY(raw(port, head + "Content-Length: 2\r\nContent-Length: 3\r\n\r\n{}").contains(" 400 "));
        QVERIFY(raw(port, head + "Transfer-Encoding: chunked\r\n\r\n0\r\n\r\n").contains(" 400 "));
        // And the server still answers.
        QCOMPARE(initialize(server->url()), 200);
    }

    void sessionsAndBatches()
    {
        auto server = makeServer();
        QVERIFY(server->start(0));
        const quint16 port = server->port();
        const QByteArray ok = "Host: 127.0.0.1\r\nContent-Type: application/json\r\n";
        const QByteArray ping = R"({"jsonrpc":"2.0","id":1,"method":"ping"})";
        QVERIFY(raw(port, post(ok + "Mcp-Session-Id: made-up\r\n", ping)).contains(" 404 "));
        QByteArray batch = "[";
        for (int i = 0; i < 101; ++i) batch += (i ? "," : "") + ping;
        batch += "]";
        QVERIFY(raw(port, post(ok, batch)).contains(" 413 "));
        QVERIFY(raw(port, post(ok, ping)).contains(" 200 "));
    }

    // A tool that fails is not applied to the drawing.
    void failedToolNotApplied()
    {
        McpHost h;
        h.currentPage = [] { return 0; };
        int applied = 0;
        McpServer server(h, [] { return Drawing{}; }, [&applied](const Drawing &, const McpEngine::Change &) { ++applied; });
        QVERIFY(server.start(0));
        const QByteArray bad = R"({"jsonrpc":"2.0","id":3,"method":"tools/call","params":{"name":"delete","arguments":{"ids":["nobody"]}}})";
        QVERIFY(rpc(server.url(), {}, bad).value("result").toObject().value("isError").toBool());
        QCOMPARE(applied, 0);
    }

    // R-002: if a tool spins a nested event loop while the peer disconnects
    // and new connections rehash m_buffers, McpServer must not crash/UAF.
    void nestedEventLoopDisconnectSafe()
    {
        McpHost h;
        h.currentPage = [] { return 0; };
        QPointer<QTcpSocket> victim;
        quint16 serverPort = 0;
        h.renderPage = [&](const Drawing &, int) {
            if (victim)
                victim->abort();
            // Open several extra connections to force m_buffers to rehash.
            std::vector<std::unique_ptr<QTcpSocket>> extras;
            for (int i = 0; i < 12; ++i) {
                auto s = std::make_unique<QTcpSocket>();
                s->connectToHost("127.0.0.1", serverPort);
                extras.push_back(std::move(s));
            }
            QTest::qWait(80);
            return QByteArray("\x89PNG", 4);
        };
        McpServer server(h, [] { Drawing d; d.pages << Document(); return d; },
                         [](const Drawing &, const McpEngine::Change &) {});
        QVERIFY(server.start(0));
        serverPort = server.port();

        auto *s = new QTcpSocket();
        victim = s;
        s->connectToHost("127.0.0.1", serverPort);
        QVERIFY(s->waitForConnected(2000));
        const QByteArray body = R"({"jsonrpc":"2.0","id":1,"method":"tools/call","params":{"name":"render_page","arguments":{}}})";
        s->write(post("Host: 127.0.0.1\r\nContent-Type: application/json\r\n", body));
        s->flush();
        QTest::qWait(150);
        delete s;
        // Server stays healthy after the aborted mid-request socket.
        QCOMPARE(initialize(server.url()), 200);
    }

    // R-023: the server is turned off, or the client sends too much, while a tool waits.
    void nestedEventLoopStopSafe()
    {
        McpHost h;
        h.currentPage = [] { return 0; };
        McpServer *running = nullptr;
        int calls = 0;
        h.renderPage = [&](const Drawing &, int) {
            ++calls;
            running->stop();
            QTest::qWait(50);
            return QByteArray("\x89PNG", 4);
        };
        McpServer server(h, [] { Drawing d; d.pages << Document(); return d; },
                         [](const Drawing &, const McpEngine::Change &) {});
        running = &server;
        QVERIFY(server.start(0));
        QTcpSocket s;
        s.connectToHost("127.0.0.1", server.port());
        QVERIFY(s.waitForConnected(2000));
        const QByteArray body = R"({"jsonrpc":"2.0","id":1,"method":"tools/call","params":{"name":"render_page","arguments":{}}})";
        s.write(post("Host: 127.0.0.1\r\nContent-Type: application/json\r\n", body));
        QTRY_COMPARE(s.state(), QAbstractSocket::UnconnectedState);
        QTest::qWait(100);
        QCOMPARE(calls, 1);
        QVERIFY(server.start(0));
        QCOMPARE(initialize(server.url()), 200);
    }

    // R-008 & R-010: strict Origin/Host parsing, duplicate headers, signed length,
    // oversized headers (even when terminated), and malformed Authorization.
    void hardenedHttpChecks()
    {
        auto server = makeServer();
        QVERIFY(server->start(0));
        const quint16 port = server->port();
        const QByteArray init = R"({"jsonrpc":"2.0","id":1,"method":"initialize","params":{}})";
        const QByteArray ok = "Host: 127.0.0.1\r\nContent-Type: application/json\r\n";

        // Bracket-suffix Host bypasses & non-numeric ports must be rejected (403).
        QVERIFY(raw(port, post("Host: [::1].evil.example\r\nContent-Type: application/json\r\n", init)).contains(" 403 "));
        QVERIFY(raw(port, post("Host: [127.0.0.1]evil\r\nContent-Type: application/json\r\n", init)).contains(" 403 "));
        QVERIFY(raw(port, post("Host: localhost:99999\r\nContent-Type: application/json\r\n", init)).contains(" 403 "));
        QVERIFY(raw(port, post("Host: [::1]:47800\r\nContent-Type: application/json\r\n", init)).contains(" 200 "));

        // Origin userinfo & non-http scheme bypasses must be rejected (403).
        QVERIFY(raw(port, post(ok + "Origin: http://localhost:x@evil.example\r\n", init)).contains(" 403 "));
        QVERIFY(raw(port, post(ok + "Origin: http://[::1]@evil.example\r\n", init)).contains(" 403 "));
        QVERIFY(raw(port, post(ok + "Origin: file://localhost\r\n", init)).contains(" 403 "));
        QVERIFY(raw(port, post(ok + "Origin: http://[::1]:3000\r\n", init)).contains(" 200 "));

        // Duplicate security headers & signed Content-Length must be rejected (400).
        QVERIFY(raw(port, post(ok + "Origin: http://evil.example\r\nOrigin: http://localhost\r\n", init)).contains(" 400 "));
        QVERIFY(raw(port, "POST /mcp HTTP/1.1\r\n" + ok + "Content-Length: +2\r\n\r\n{}").contains(" 400 "));

        // Malformed Authorization from localhost must return 401, not fall through.
        QVERIFY(raw(port, post(ok + "Authorization: Basic dGVzdDp0ZXN0\r\n", init)).contains(" 401 "));
        QVERIFY(raw(port, post(ok + "Authorization: Bearer \r\n", init)).contains(" 401 "));

        // Oversized header block (>64 KB) already terminated by \r\n\r\n must return 413.
        const QByteArray hugeHdr = "X-Pad: " + QByteArray(70 * 1024, 'a') + "\r\n";
        QVERIFY(raw(port, post(ok + hugeHdr, init)).contains(" 413 "));
    }

    // Read-only clients cannot push out the session of a client with full access.
    void readOnlyClientsTakeNoSession()
    {
        auto server = makeServer();
        server->setReadToken("read-token");
        QVERIFY(server->start(0));
        const quint16 port = server->port();
        const QByteArray ok = "Host: 127.0.0.1\r\nContent-Type: application/json\r\n";
        const QByteArray init = R"({"jsonrpc":"2.0","id":1,"method":"initialize","params":{}})";
        const QByteArray full = raw(port, post(ok, init), "\r\n\r\n") + "\r\n";
        const qsizetype at = full.toLower().indexOf("mcp-session-id: ");
        QVERIFY(at > 0);
        const QByteArray session = full.mid(at + 16, full.indexOf("\r\n", at) - at - 16);
        const QByteArray reader = raw(port, post(ok + "Authorization: Bearer read-token\r\n", init), "\r\n\r\n");
        QVERIFY(reader.contains(" 200 "));
        QVERIFY(!reader.toLower().contains("mcp-session-id"));
        QVERIFY(raw(port, post(ok + "Mcp-Session-Id: " + session + "\r\n", R"({"jsonrpc":"2.0","id":1,"method":"ping"})")).contains(" 200 "));
    }
};

QTEST_GUILESS_MAIN(TestMcpServer)
#include "test_mcpserver.moc"
