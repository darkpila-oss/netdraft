// SPDX-License-Identifier: GPL-3.0-or-later
#include "app/Language.h"
#include "app/MainWindow.h"
#include "mcp/McpSupport.h"
#include "stencils/StencilLibrary.h"

#include <QApplication>
#include <QIcon>
#include <QStyleFactory>

int main(int argc, char *argv[])
{
    // `netdraft --mcp …` is netdraft-mcp (for the AppImage and app bundles, where
    // the app binary is what you can point an assistant to). Only as the first
    // argument: a drawing named like that, later on the line, still opens.
    if (argc > 1 && qstrcmp(argv[1], "--mcp") == 0) {
        if (qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM") && netd::noDisplay())
            qputenv("QT_QPA_PLATFORM", "offscreen");
        qputenv("QT_MAC_DISABLE_FOREGROUND_APPLICATION_TRANSFORM", "1");   // macOS: no Dock icon
        QApplication app(argc, argv);
        QApplication::setApplicationName("NetDraft");
        QApplication::setOrganizationName("NetDraft");
        QStringList args = QApplication::arguments();
        args.removeAt(1);
        if (!args.contains(QStringLiteral("--connect"))) {
            netd::StencilLibrary::instance().loadFolder(":/resources/stencils/generic");
            netd::StencilLibrary::instance().loadUserLibraries();
        }
        return netd::runMcpStdio(args);
    }
    QApplication app(argc, argv);
    QApplication::setApplicationName("NetDraft");
    QApplication::setOrganizationName("NetDraft");
    QApplication::setApplicationVersion(NETD_VERSION);
    QApplication::setStyle(QStyleFactory::create("Fusion"));
    QApplication::setDesktopFileName("netdraft");   // Linux: matches netdraft.desktop
    netd::installTranslators(&app);                  // View > Language, or the system's
    QIcon icon;
    for (int size : {16, 24, 32, 48, 64, 128, 256, 512})
        icon.addFile(QStringLiteral(":/resources/icons/netdraft-%1.png").arg(size), QSize(size, size));
    QApplication::setWindowIcon(icon);

    netd::StencilLibrary::instance().loadFolder(":/resources/stencils/generic");
    netd::StencilLibrary::instance().loadUserLibraries();   // your own shapes and imported stencils

    netd::MainWindow w;
    if (argc > 1 && argv[1][0] != '-')
        w.openFile(QCoreApplication::arguments().value(1));   // argv loses characters outside the Windows code page
    w.show();
    return app.exec();
}
