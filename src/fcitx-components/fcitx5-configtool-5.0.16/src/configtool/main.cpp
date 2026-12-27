/*
 * SPDX-FileCopyrightText: 2020~2020 CSSlayer <wengxt@gmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 */
#include "config.h"
#include "mainwindow.h"
#include <QApplication>
#include <clocale>

int main(int argc, char *argv[]) {
    qputenv("LANGUAGE", "vi");
    // The settings window is plain widgets; creating an OpenGL context
    // for it stalls for seconds on software-rendered desktops (VMs),
    // delaying the window appearing. Force the raster path.
    qputenv("QT_XCB_GL_INTEGRATION", "none");
    QApplication app(argc, argv);
    std::setlocale(LC_MESSAGES, "vi_VN.UTF-8");
    app.setApplicationName("fcitx5-config-qt");
    app.setApplicationVersion(PROJECT_VERSION);
    app.setApplicationDisplayName(_("Fcitx Configuration"));
    app.setOrganizationDomain("fcitx.org");
    fcitx::registerFcitxQtDBusTypes();

    fcitx::kcm::MainWindow mainWindow;
    mainWindow.show();

    return app.exec();
}
