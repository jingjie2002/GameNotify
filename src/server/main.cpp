#include "server/notice_server.h"
#include "db/connection.h"
#include "auth/accounts.h"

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
    const bool managed=args.size()==6&&args.at(2)=="--stop-event"&&args.at(4)=="--parent-pid";
    if (args.size() > 2 && !managed) {
        std::cerr << "Usage: gamenotify_server [PORT] [--stop-event NAME --parent-pid PID]\n";
        return 2;
    }
    bool ok = true;
    const uint port = args.size() >= 2 ? args.at(1).toUInt(&ok) : 45832;
    if (!ok || port == 0 || port > 65535) {
        std::cerr << "PORT must be 1..65535\n";
        return 2;
    }
#ifdef Q_OS_WIN
    HANDLE managedStop=nullptr,parentProcess=nullptr;
    if(managed){
        const QString eventName=args.at(3);
        const uint parent=args.at(5).toUInt(&ok);
        if(!ok||parent==0||parent==GetCurrentProcessId()||!eventName.startsWith("Local\\GameNotify-stop-"))return 22;
        managedStop=OpenEventW(SYNCHRONIZE,FALSE,reinterpret_cast<LPCWSTR>(eventName.utf16()));
        parentProcess=OpenProcess(SYNCHRONIZE,FALSE,parent);
        if(!managedStop||!parentProcess){if(managedStop)CloseHandle(managedStop);if(parentProcess)CloseHandle(parentProcess);return 22;}
    }
    // Handles stay open, so PID reuse cannot detach an owned service from its actual parent.
    auto closeOwnership=[&]{if(managedStop)CloseHandle(managedStop);if(parentProcess)CloseHandle(parentProcess);};
#endif
    if (mysql_library_init(0, nullptr, nullptr) != 0) {
        std::cerr << "MySQL client initialization failed\n";
        return 1;
    }
    if(managed){
        try{
            gamenotify::db::Connection connection;
            try{
                connection.query("SELECT id,username,role,player_id,auth_version FROM app_accounts LIMIT 0");
                const auto versions=connection.query("SELECT version FROM schema_migrations WHERE version='005-accounts'");
                if(versions.isEmpty())throw gamenotify::db::DbError(0,"missing account migration");
            }catch(const gamenotify::db::DbError&){
#ifdef Q_OS_WIN
                closeOwnership();
#endif
                mysql_library_end();return 21;
            }
        }catch(const gamenotify::db::DbError&){
#ifdef Q_OS_WIN
            closeOwnership();
#endif
            mysql_library_end();return 20;
        }
    }
    std::unique_ptr<gamenotify::server::NoticeServer> server;
    try {
        gamenotify::db::Connection connection;
        gamenotify::auth::Accounts(connection).ensureDefaultAdmin();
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
    if(managed)QObject::connect(&shutdownPoll,&QTimer::timeout,&app,[&app,managedStop,parentProcess]{
        if(WaitForSingleObject(managedStop,0)==WAIT_OBJECT_0||WaitForSingleObject(parentProcess,0)==WAIT_OBJECT_0)app.quit();
    });
    shutdownPoll.start();
#endif
    const int result = app.exec();
    server->stop();
#ifdef Q_OS_WIN
    SetConsoleCtrlHandler(onConsoleControl, FALSE);
    closeOwnership();
#endif
    server.reset();
    mysql_library_end();
    return result;
}
