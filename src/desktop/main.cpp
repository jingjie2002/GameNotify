#include "desktop/fluent_window.h"
#include <ElaApplication.h>

#include <QApplication>
#include <QTimer>

#include <iostream>

int main(int argc, char* argv[]) {
    QCoreApplication::setAttribute(Qt::AA_EnableHighDpiScaling);
    QCoreApplication::setAttribute(Qt::AA_UseHighDpiPixmaps);
    QApplication app(argc, argv);
    QCoreApplication::setOrganizationName("GameNotify");
    QCoreApplication::setApplicationName("GameNotify");
    eApp->init();
    const QStringList args = app.arguments();
    bool ok = true;
    const bool smoke = args.size() == 2 && args.at(1) == QStringLiteral("--smoke");
    const uint port = args.size() == 2 && !smoke ? args.at(1).toUInt(&ok) : 45832;
    if (!ok || port == 0 || port > 65535 || args.size() > 2) {
        std::cerr << "Usage: gamenotify_desktop [PORT|--smoke]\n";
        return 2;
    }
    gamenotify::desktop::FluentWindow window;
    window.show();
    if (smoke) {
        QTimer::singleShot(250, &app, &QCoreApplication::quit);
    } else {
        window.connectToServer(static_cast<quint16>(port));
    }
    return app.exec();
}
