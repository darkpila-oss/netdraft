// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/McpEngine.h"

#include <QStringList>
#include <QtGlobal>

namespace netd {

// The parts of an MCP host shared by the app and netdraft-mcp: the shape
// catalogue from the loaded libraries, shape lookup, page pictures and exports.
McpHost baseMcpHost();

// Arranges the link labels of a page off screen (DiagramScene::arrangeLabels).
int arrangePageLabels(Document &page, const QStringList &linkIds = {});

// PNG of a page, drawn off screen (at most ~1600 px wide).
QByteArray renderPagePng(const Drawing &d, int page);

// Writes `format` (netd, drawio, vsdx, containerlab, gns3, netbox, notes,
// png, svg, pdf) to path. Returns an error text, empty on success.
QString exportDrawing(const QString &format, const QString &path, const Drawing &d, int page = 0);

// Stand-alone server on stdin/stdout (newline-delimited JSON-RPC).
//   netdraft-mcp [file.netd] [--read-only]
//                                      works on files (--read-only: look only)
//   netdraft-mcp --connect [url] [--token t]
//                                      forwards to the server in the open app
//                                      (token also from NETDRAFT_TOKEN)
int runMcpStdio(const QStringList &args);

constexpr int kDefaultMcpPort = 47800;

// No window system to talk to (a Linux server): draw off screen. Elsewhere the
// normal platform is used, without opening any window.
inline bool noDisplay()
{
#if defined(Q_OS_LINUX) || defined(Q_OS_FREEBSD)
    return qEnvironmentVariableIsEmpty("DISPLAY") && qEnvironmentVariableIsEmpty("WAYLAND_DISPLAY");
#else
    return false;
#endif
}

} // namespace netd
