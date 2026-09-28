#include "server/notice_server.h"

#include <QCoreApplication>
#include <QHostAddress>
#include <QTimer>
#include <mysql.h>

#include <atomic>
#include <iostream>
#include <memory>

#ifdef Q_OS_WIN
#include <windows.h>
namespace {
std::atomic_bool gStopRequested{false};

BOOL WINAPI onConsoleControl(DWORD event) {
    if (event == CTRL_C_EVENT || event == CTRL_BREAK_EVENT || event == CTRL_CLOSE_EVENT) {
        gStopRequested.store(true);
        return TRUE;
    }
    return FALSE;
}
}  // namespace
#endif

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
    std::unique_ptr<gamenotify::server::NoticeServer> server;
    try {
        server = std::make_unique<gamenotify::server::NoticeServer>();
    } catch (const std::exception& error) {
        std::cerr << "Server configuration failed: " << error.what() << '\n';
        mysql_library_end();
        return 2;
    }
    if (!server->start(static_cast<quint16>(port))) {
        std::cerr << "TCP listen failed: " << server->errorString().toUtf8().constData() << '\n';
        server.reset();
        mysql_library_end();
        return 1;
    }
    std::cout << "GameNotify listening on 127.0.0.1:" << server->port() << std::endl;
    QObject::connect(&app, &QCoreApplication::aboutToQuit, server.get(), &gamenotify::server::NoticeServer::stop);
#ifdef Q_OS_WIN
    SetConsoleCtrlHandler(onConsoleControl, TRUE);
    QTimer shutdownPoll;
    shutdownPoll.setInterval(100);
    QObject::connect(&shutdownPoll, &QTimer::timeout, &app, [&app] {
        if (gStopRequested.load()) app.quit();
    });
    shutdownPoll.start();
#endif
    const int result = app.exec();
    server->stop();
#ifdef Q_OS_WIN
    SetConsoleCtrlHandler(onConsoleControl, FALSE);
#endif
    server.reset();
    mysql_library_end();
    return result;
}
