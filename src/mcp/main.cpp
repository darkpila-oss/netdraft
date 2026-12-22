// SPDX-License-Identifier: GPL-3.0-or-later
// netdraft-mcp: NetDraft's MCP server on stdin/stdout, for AI assistants.
//   netdraft-mcp [drawing.netd]     edit drawings without opening the app
//   netdraft-mcp --connect [url]    drive the open app (its AI server must be on)
#include "mcp/McpSupport.h"
#include "stencils/StencilLibrary.h"

#include <QApplication>
#include <cstdio>

int main(int argc, char *argv[])
{
    if (qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM") && netd::noDisplay())
        qputenv("QT_QPA_PLATFORM", "offscreen");   // no windows: pictures are drawn off screen
    qputenv("QT_MAC_DISABLE_FOREGROUND_APPLICATION_TRANSFORM", "1");   // macOS: no Dock icon
    QApplication app(argc, argv);
    QApplication::setApplicationName("NetDraft");
    QApplication::setOrganizationName("NetDraft");
    const QStringList args = QApplication::arguments();
    if (args.contains("--help") || args.contains("-h")) {
        std::fputs("Usage: netdraft-mcp [drawing.netd] [--read-only] [--root FOLDER]\n"
                   "       netdraft-mcp --connect [http://127.0.0.1:47800/mcp] [--token TOKEN]\n"
                   "MCP server for AI assistants, on standard input/output.\n"
                   "--root keeps open_file, save_file and export inside FOLDER.\n"
                   "--token (or NETDRAFT_TOKEN) reaches NetDraft on another computer of the network.\n", stdout);
        return 0;
    }
    if (!args.contains("--connect")) {
        netd::StencilLibrary::instance().loadFolder(":/resources/stencils/generic");
        netd::StencilLibrary::instance().loadUserLibraries();
    }
    return netd::runMcpStdio(args);
}
