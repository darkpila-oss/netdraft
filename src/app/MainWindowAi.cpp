// SPDX-License-Identifier: GPL-3.0-or-later
// AI menu: the MCP server inside the open app, and how to connect assistants.
#include "app/MainWindow.h"
#include "app/McpServer.h"
#include "canvas/DiagramScene.h"
#include "canvas/DiagramView.h"
#include "canvas/LinkItem.h"
#include "canvas/NodeItem.h"
#include "canvas/AnnotationItem.h"
#include "mcp/McpSupport.h"

#include <QApplication>
#include <QClipboard>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QCheckBox>
#include <QComboBox>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSettings>
#include <QUrl>
#include <QSpinBox>
#include <QStandardPaths>
#include <QTabWidget>
#include <QStatusBar>
#include <QUndoStack>
#include <QVBoxLayout>

namespace netd {

static int aiPort()
{
    return QSettings().value(QStringLiteral("ai/port"), kDefaultMcpPort).toInt();
}

// Network access: off unless turned on in AI → Connect an AI Assistant.
static bool aiNetwork()
{
    return QSettings().value(QStringLiteral("ai/network"), false).toBool();
}

static QString aiAllowed()
{
    return QSettings().value(QStringLiteral("ai/allowed")).toString();
}

// The settings file holds the tokens: only its owner may read it (Unix; on
// Windows the settings live in the user's registry).
static void protectSettings(QSettings &s)
{
    s.sync();
#ifndef Q_OS_WIN
    if (s.format() == QSettings::NativeFormat || s.format() == QSettings::IniFormat)
        QFile::setPermissions(s.fileName(), QFileDevice::ReadOwner | QFileDevice::WriteOwner);
#endif
}

// key: ai/token (full access) or ai/readToken (read only). Made on first use.
static QByteArray aiToken(const QString &key = QStringLiteral("ai/token"))
{
    QSettings s;
    protectSettings(s);   // before the token goes in, not after
    QByteArray token = s.value(key).toByteArray();
    if (token.isEmpty()) {
        token = McpServer::newToken();
        s.setValue(key, token);
        protectSettings(s);
    }
    return token;
}

static QByteArray aiReadToken()
{
    return aiToken(QStringLiteral("ai/readToken"));
}

// The only folder where assistants may write exports. The one other file they can
// write is the open drawing, if the user allows it (saveForAi).
static QString aiExportFolder()
{
    return QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation) + QStringLiteral("/NetDraft AI");
}

// Programs on this computer that send no token: read only, or full (default).
static bool aiLocalReadOnly()
{
    return QSettings().value(QStringLiteral("ai/localReadOnly"), false).toBool();
}

void MainWindow::buildAiMenu()
{
    QMenu *ai = menuBar()->addMenu(tr("&AI"));
    m_aiAction = ai->addAction(tr("Let AI Assistants Use NetDraft"));
    m_aiAction->setCheckable(true);
    m_aiAction->setToolTip(tr("Start the MCP server: Claude and other assistants can then draw, read and change "
                              "this drawing while you watch (every change can be undone)"));
    connect(m_aiAction, &QAction::toggled, this, &MainWindow::setAiServer);
    m_aiSaveAction = ai->addAction(tr("Let Assistants Save the Open File"));
    m_aiSaveAction->setCheckable(true);
    m_aiSaveAction->setChecked(QSettings().value(QStringLiteral("ai/saveFile"), false).toBool());
    m_aiSaveAction->setToolTip(tr("Assistants with full access can save the changes to the open file. The version "
                                  "from before their first save is kept next to it, with .bak added to the name"));
    connect(m_aiSaveAction, &QAction::toggled, this,
            [](bool on) { QSettings().setValue(QStringLiteral("ai/saveFile"), on); });
    ai->addAction(tr("Connect an AI Assistant…"), this, &MainWindow::showAiConnectDialog);

    m_aiLabel = new QLabel(this);
    m_aiLabel->setTextFormat(Qt::PlainText);   // the client names itself
    m_aiLabel->setStyleSheet(QStringLiteral("color: #7c3aed; padding: 0 6px;"));
    m_aiLabel->hide();
    statusBar()->addPermanentWidget(m_aiLabel);

    McpHost host = baseMcpHost();
    host.name = QStringLiteral("NetDraft");
    host.fileRoot = aiExportFolder();
    host.saveOpenFile = [this](QString *done) { return saveForAi(done); };
    host.currentPage = [this] { return m_current; };
    host.selection = [this] {
        QStringList ids;
        for (QGraphicsItem *it : m_scene->selectedItems()) {
            if (it->type() == NodeItem::Type) ids << static_cast<NodeItem *>(it)->id();
            else if (it->type() == LinkItem::Type) ids << static_cast<LinkItem *>(it)->data().id;
            else if (it->type() == AnnotationItem::Type) ids << static_cast<AnnotationItem *>(it)->data().id;
        }
        return ids;
    };
    host.select = [this](int page, const QStringList &ids) {
        if (page < 0 || page >= m_pages.size()) return;
        if (page != m_current) switchToPage(page);
        m_scene->clearSelection();
        QGraphicsItem *first = nullptr;
        for (const QString &id : ids)
            if (QGraphicsItem *it = m_scene->itemById(id)) {
                it->setSelected(true);
                if (!first) first = it;
            }
        if (first) m_view->centerOn(first);
    };
    m_mcp = new McpServer(host, [this] { return drawing(true); },
                          [this](const Drawing &d, const McpEngine::Change &c) { applyAiChange(d, c); }, this);
    connect(m_mcp, &McpServer::toolCalled, this, [this](const QString &what) {
        statusBar()->showMessage(tr("AI: %1").arg(what), 5000);
    });
    connect(m_mcp, &McpServer::clientConnected, this, [this](const QString &client) {
        m_aiLabel->setText(tr("AI: %1 connected").arg(client.isEmpty() ? tr("assistant") : client));
    });
    if (QSettings().value(QStringLiteral("ai/enabled"), false).toBool())
        m_aiAction->setChecked(true);
}

void MainWindow::setAiServer(bool on)
{
    if (!on) {
        QSettings().setValue(QStringLiteral("ai/enabled"), false);
        m_mcp->stop();
        m_aiLabel->hide();
        return;
    }
    QString err;
    m_mcp->setNetworkAccess(aiNetwork(), aiToken(), aiAllowed());
    m_mcp->setReadToken(aiReadToken());
    m_mcp->setLocalReadOnly(aiLocalReadOnly());
    if (!m_mcp->start(quint16(aiPort()), &err)) {
        QSignalBlocker block(m_aiAction);
        m_aiAction->setChecked(false);
        QMessageBox::warning(this, tr("AI assistants"),
                             tr("Cannot listen on port %1: %2\n\nChoose another port in AI → Connect an AI Assistant.")
                                 .arg(aiPort())
                                 .arg(err));
        return;
    }
    QSettings().setValue(QStringLiteral("ai/enabled"), true);   // only once it really listens
    if (m_mcp->networkAccess())
        m_aiLabel->setText(tr("AI: ready on the network, %1").arg(QUrl(m_mcp->url()).authority()));
    else
        m_aiLabel->setText(tr("AI: ready on port %1").arg(m_mcp->port()));
    m_aiLabel->setToolTip(m_mcp->url());
    m_aiLabel->show();
}

// save_file of the in-app server: only the file already open, never a dialog
// (the assistant is waiting for the answer). Texts for the assistant: English.
QString MainWindow::saveForAi(QString *done)
{
    if (!m_aiSaveAction->isChecked())
        return QStringLiteral("Saving is turned off for assistants. The user can save with Ctrl+S, or allow it with "
                              "AI > Let Assistants Save the Open File.");
    if (m_path.isEmpty())
        return QStringLiteral("This drawing has no file yet: ask the user to save it once with Ctrl+S.");
    QString err;
    const QString name = QFileInfo(m_path).fileName();
    const QString backup = m_path + QStringLiteral(".bak");
    if (m_aiBackup != m_path) {   // first save by an assistant since the user opened or saved it
        if (!copyFileOver(m_path, backup, &err))
            return QStringLiteral("Not saved: cannot write the backup copy %1.bak: %2").arg(name, err);
        m_aiBackup = m_path;
    }
    if (!writeDrawing(&err))
        return QStringLiteral("Not saved: %1").arg(err);
    statusBar()->showMessage(tr("AI: saved %1").arg(m_path), 5000);
    *done = QStringLiteral("Saved %1.").arg(name);
    if (QFileInfo::exists(backup))
        *done += QStringLiteral(" The version from before the assistant's changes is in %1.bak.").arg(name);
    return {};
}

void MainWindow::applyAiChange(const Drawing &d, const McpEngine::Change &change)
{
    const QString text = tr("AI: %1").arg(change.summary.left(60));
    const int existing = int(m_pages.size());
    for (int i : change.pages)
        if (i < existing && i < d.pages.size())
            m_pages[i].scene->applyDocument(d.pages[i], text);
    for (int i = existing; i < d.pages.size(); ++i)
        appendPage(d.pages[i]);
}

void MainWindow::showAiConnectDialog()
{
    QDialog dlg(this);
    dlg.setWindowTitle(tr("Connect an AI Assistant"));
    auto *lay = new QVBoxLayout(&dlg);
    auto *intro = new QLabel(tr("NetDraft speaks MCP, the Model Context Protocol. Turn on <b>AI → Let AI Assistants "
                                "Use NetDraft</b>, then add NetDraft to your assistant with one of these settings. "
                                "The assistant can add devices and links, write notes, tidy the layout, read the "
                                "inventory and look at the page."),
                             &dlg);
    intro->setWordWrap(true);
    lay->addWidget(intro);

    auto *portRow = new QHBoxLayout;
    portRow->addWidget(new QLabel(tr("Port:"), &dlg));
    auto *port = new QSpinBox(&dlg);
    port->setRange(1024, 65535);
    port->setValue(aiPort());
    portRow->addWidget(port);
    portRow->addStretch();
    lay->addLayout(portRow);

    // --- access: two tokens, two levels ---
    auto *accessBox = new QGroupBox(tr("Access"), &dlg);
    auto *accessForm = new QFormLayout(accessBox);
    auto tokenRow = [&](const QByteArray &value, const QString &label, const QString &tip) {
        auto *row = new QHBoxLayout;
        auto *edit = new QLineEdit(QString::fromLatin1(value), accessBox);
        edit->setReadOnly(true);
        edit->setFont(QFont(QStringLiteral("monospace")));
        edit->setToolTip(tip);
        row->addWidget(edit, 1);
        auto *copy = new QPushButton(tr("Copy"), accessBox);
        connect(copy, &QPushButton::clicked, &dlg, [edit] { QApplication::clipboard()->setText(edit->text()); });
        row->addWidget(copy);
        auto *renew = new QPushButton(tr("New Token"), accessBox);
        renew->setToolTip(tr("Assistants that have the old token can no longer connect"));
        connect(renew, &QPushButton::clicked, &dlg, [edit] { edit->setText(QString::fromLatin1(McpServer::newToken())); });
        row->addWidget(renew);
        accessForm->addRow(label, row);
        return edit;
    };
    auto *readToken = tokenRow(aiReadToken(), tr("Read-only token:"),
                               tr("The assistant can look at the drawing, search it, check IPs and see the page, "
                                  "but cannot change anything or write files"));
    auto *token = tokenRow(aiToken(), tr("Full token:"), tr("The assistant can also add, change and delete"));
    auto *localReadOnly = new QCheckBox(tr("Programs on this computer without a token can only read"), accessBox);
    localReadOnly->setChecked(aiLocalReadOnly());
    accessForm->addRow(localReadOnly);
    auto *level = new QComboBox(accessBox);
    level->addItem(tr("Read only: look, search, check"));
    level->addItem(tr("Read and change"));
    level->setCurrentIndex(aiNetwork() || aiLocalReadOnly() ? 0 : 1);
    accessForm->addRow(tr("Settings below give:"), level);
    auto *exportsAt = new QLabel(tr("Assistants can write exports only into %1").arg(QDir::toNativeSeparators(aiExportFolder())),
                                 accessBox);
    exportsAt->setWordWrap(true);
    exportsAt->setTextInteractionFlags(Qt::TextSelectableByMouse);
    accessForm->addRow(exportsAt);
    lay->addWidget(accessBox);

    // --- local network: an assistant or a local LLM on another computer ---
    auto *netBox = new QGroupBox(tr("Local network"), &dlg);
    auto *netLay = new QVBoxLayout(netBox);
    auto *network = new QCheckBox(tr("Let assistants on other computers of the network connect"), netBox);
    network->setToolTip(tr("For example a local LLM on another PC or a server. They must send one of the tokens."));
    network->setChecked(aiNetwork());
    netLay->addWidget(network);
    auto *netForm = new QFormLayout;
    auto *allowed = new QLineEdit(aiAllowed(), netBox);
    allowed->setPlaceholderText(tr("private addresses (10.x, 172.16–31.x, 192.168.x, 100.64.x)"));
    allowed->setToolTip(tr("Addresses or subnets separated by commas, for example 192.168.1.0/24, 10.0.0.5. "
                           "Empty: private and link-local addresses. * : any address."));
    netForm->addRow(tr("Allowed from:"), allowed);
    const QStringList addresses = McpServer::lanAddresses();
    auto *here = new QLabel(addresses.isEmpty() ? tr("no network found") : addresses.join(QStringLiteral(", ")), netBox);
    here->setTextInteractionFlags(Qt::TextSelectableByMouse);
    netForm->addRow(tr("This computer:"), here);
    netLay->addLayout(netForm);
    auto *warning = new QLabel(tr("The connection is not encrypted: use it on networks you trust, or through a VPN "
                                  "(WireGuard, Tailscale). The system firewall may ask to allow NetDraft."),
                               netBox);
    warning->setWordWrap(true);
    warning->setStyleSheet(QStringLiteral("color: #b45309;"));
    netLay->addWidget(warning);
    lay->addWidget(netBox);

#ifdef Q_OS_WIN
    const QString mcpExe = QDir::toNativeSeparators(QApplication::applicationDirPath() + "/netdraft-mcp.exe");
#else
    QString mcpExe = QApplication::applicationDirPath() + "/netdraft-mcp";
    if (!qEnvironmentVariableIsEmpty("APPIMAGE") || !QFileInfo::exists(mcpExe))
        mcpExe = qEnvironmentVariableIsEmpty("APPIMAGE") ? QApplication::applicationFilePath()
                                                         : qEnvironmentVariable("APPIMAGE");
#endif
    const bool viaApp = !mcpExe.contains("netdraft-mcp");

    // What the snippets need: the address to reach and, on the network, the token.
    struct Target {
        QString url;
        QString token;   // empty: none needed
        bool readOnly = false;
    };
    auto *tabs = new QTabWidget(&dlg);
    lay->addWidget(tabs);
    auto *note = new QLabel(&dlg);
    note->setWordWrap(true);
    lay->addWidget(note);
    QList<std::pair<QPlainTextEdit *, std::function<QString(const Target &)>>> boxes;
    auto addBox = [&](const QString &title, const std::function<QString(const Target &)> &text) {
        auto *page = new QWidget(tabs);
        auto *bl = new QVBoxLayout(page);
        auto *edit = new QPlainTextEdit(page);
        edit->setReadOnly(true);
        edit->setFont(QFont(QStringLiteral("monospace")));
        edit->setMinimumHeight(edit->fontMetrics().lineSpacing() * 8 + 12);
        bl->addWidget(edit);
        auto *copy = new QPushButton(tr("Copy"), page);
        connect(copy, &QPushButton::clicked, &dlg, [edit] { QApplication::clipboard()->setText(edit->toPlainText()); });
        bl->addWidget(copy, 0, Qt::AlignRight);
        tabs->addTab(page, title);
        boxes << std::pair{edit, text};
    };
    auto jsonEsc = [](QString s) {
        return s.replace('\\', QStringLiteral("\\\\")).replace('"', QStringLiteral("\\\""));
    };
    const QString jsonExe = jsonEsc(mcpExe);
    const QString jsonRoot = jsonEsc(QDir::toNativeSeparators(aiExportFolder()));
    const QString extra = viaApp ? QStringLiteral("\"--mcp\", ") : QString();
    auto headers = [](const Target &t, const QString &indent) {
        return t.token.isEmpty() ? QString()
                                 : QStringLiteral(",\n%1\"headers\": { \"Authorization\": \"Bearer %2\" }").arg(indent, t.token);
    };
    addBox(tr("Claude Code"), [](const Target &t) {
        QString cmd = QStringLiteral("claude mcp add --transport http netdraft %1").arg(t.url);
        if (!t.token.isEmpty())
            cmd += QStringLiteral(" --header \"Authorization: Bearer %1\"").arg(t.token);
        return cmd;
    });
    addBox(tr("Claude Desktop"), [=](const Target &t) {
        // The token goes in the environment: arguments show in the process list.
        const QString env = t.token.isEmpty()
                                ? QString()
                                : QStringLiteral(",\n      \"env\": { \"NETDRAFT_TOKEN\": \"%1\" }").arg(t.token);
        return QStringLiteral("{\n  \"mcpServers\": {\n    \"netdraft\": {\n      \"command\": \"%1\",\n"
                              "      \"args\": [%2\"--connect\", \"%3\"]%4\n    }\n  }\n}")
            .arg(jsonExe, extra, t.url, env);
    });
    addBox(tr("VS Code, Cursor"), [=](const Target &t) {
        return QStringLiteral("{\n  \"servers\": {\n    \"netdraft\": {\n      \"type\": \"http\",\n      \"url\": \"%1\"%2\n"
                              "    }\n  }\n}")
            .arg(t.url, headers(t, QStringLiteral("      ")));
    });
    addBox(tr("LM Studio and others (mcp.json)"), [=](const Target &t) {
        return QStringLiteral("{\n  \"mcpServers\": {\n    \"netdraft\": {\n      \"url\": \"%1\"%2\n    }\n  }\n}")
            .arg(t.url, headers(t, QStringLiteral("      ")));
    });
    addBox(tr("Without NetDraft open"), [=](const Target &t) {
        QStringList args;
        if (viaApp) args << QStringLiteral("\"--mcp\"");
        if (t.readOnly) args << QStringLiteral("\"--read-only\"");
        args << QStringLiteral("\"--root\"") << QStringLiteral("\"%1\"").arg(jsonRoot);
        return QStringLiteral("{\n  \"mcpServers\": {\n    \"netdraft-files\": {\n      \"command\": \"%1\",\n      \"args\": [%2]\n    }\n  }\n}")
            .arg(jsonExe, args.join(", "));
    });
    auto refresh = [&] {
        const bool net = network->isChecked();
        allowed->setEnabled(net);
        warning->setVisible(net);
        QString host = QStringLiteral("127.0.0.1");
        if (net && !addresses.isEmpty())
            host = addresses.first().contains(':') ? '[' + addresses.first() + ']' : addresses.first();
        // A token when the level asked for is not what this computer gets without one.
        const bool ro = level->currentIndex() == 0;
        const QString chosen = ro ? readToken->text() : token->text();
        const Target t{QStringLiteral("http://%1:%2/mcp").arg(host).arg(port->value()),
                       net || ro != localReadOnly->isChecked() ? chosen : QString(), ro};
        for (auto &[edit, text] : boxes)
            edit->setPlainText(text(t));
        note->setText(net ? tr("On the network: use these settings on the other computer. For Claude Desktop, put the "
                               "path of NetDraft on that computer in \"command\".")
                          : tr("Only programs on this computer can connect."));
    };
    refresh();
    connect(port, &QSpinBox::valueChanged, &dlg, refresh);
    connect(network, &QCheckBox::toggled, &dlg, refresh);
    connect(token, &QLineEdit::textChanged, &dlg, refresh);
    connect(readToken, &QLineEdit::textChanged, &dlg, refresh);
    connect(localReadOnly, &QCheckBox::toggled, &dlg, refresh);
    connect(level, &QComboBox::currentIndexChanged, &dlg, refresh);

    auto *bb = new QDialogButtonBox(QDialogButtonBox::Close, &dlg);
    connect(bb, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    lay->addWidget(bb);
    dlg.resize(qMax(780, dlg.sizeHint().width()), dlg.sizeHint().height());
    dlg.exec();

    const bool changed = port->value() != aiPort() || network->isChecked() != aiNetwork()
                         || token->text().toLatin1() != aiToken() || readToken->text().toLatin1() != aiReadToken()
                         || localReadOnly->isChecked() != aiLocalReadOnly() || allowed->text().trimmed() != aiAllowed();
    if (changed) {
        QSettings s;
        s.setValue(QStringLiteral("ai/port"), port->value());
        s.setValue(QStringLiteral("ai/network"), network->isChecked());
        s.setValue(QStringLiteral("ai/token"), token->text().toLatin1());
        s.setValue(QStringLiteral("ai/readToken"), readToken->text().toLatin1());
        s.setValue(QStringLiteral("ai/localReadOnly"), localReadOnly->isChecked());
        s.setValue(QStringLiteral("ai/allowed"), allowed->text().trimmed());
        protectSettings(s);
        if (m_aiAction->isChecked())
            setAiServer(true);   // restart with the new settings
    }
}

} // namespace netd
