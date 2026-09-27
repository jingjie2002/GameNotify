#include "server/notice_server.h"

#include <QCoreApplication>
#include <QHostAddress>
#include <mysql.h>

#include <iostream>

int main(int argc, char* argv[]) {
    QCoreApplication app(argc, argv);
    const QStringList args = app.arguments();
    if (args.size() > 2) {
        std::cerr << "Usage: gamenotify_server [PORT]\n";
        return 2;
    }
    bool ok = true;
    const uint port = args.size() == 2 ? args.at(1).toUInt(&ok) : 45832;
    if (!ok || port == 0 || port > 65535) {
        std::cerr << "PORT must be 1..65535\n";
        return 2;
    }
    if (mysql_library_init(0, nullptr, nullptr) != 0) {
        std::cerr << "MySQL client initialization failed\n";
        return 1;
    }
    gamenotify::server::NoticeServer server;
    if (!server.start(static_cast<quint16>(port))) {
        std::cerr << "TCP listen failed: " << server.errorString().toUtf8().constData() << '\n';
        mysql_library_end();
        return 1;
    }
    std::cout << "GameNotify listening on 127.0.0.1:" << server.port() << std::endl;
    QObject::connect(&app, &QCoreApplication::aboutToQuit, &server, &gamenotify::server::NoticeServer::stop);
    const int result = app.exec();
    server.stop();
    mysql_library_end();
    return result;
}
