// SPDX-License-Identifier: GPL-3.0-only
#include "mainwindow.h"

#include <QApplication>
#include <QMessageBox>
#include <QQuickStyle>

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    QCoreApplication::setApplicationName(QStringLiteral("nRemote II"));
    QCoreApplication::setApplicationVersion(QStringLiteral(NREMOTE_VERSION));
    QQuickStyle::setStyle(QStringLiteral("Basic"));

    nremote::MainWindow window;
    const QString error = window.keypadError();
    if (!error.isEmpty()) {
        QMessageBox::critical(nullptr, QStringLiteral("nRemote II"), error);
        return 1;
    }
    window.show();
    return app.exec();
}
