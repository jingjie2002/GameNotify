#include "protocol/frame.h"

#include <QApplication>
#include <QHostAddress>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>
#include <QWidget>
#include <mysql.h>

#include <iostream>
#include <memory>
#include <stdexcept>

namespace {

bool frameCheck() {
    using namespace gamenotify::protocol;
    const QByteArray first = R"({"op":"ping"})";
    const QByteArray second = R"({"op":"status"})";
    const QByteArray framedFirst = encodeFrame(first);
    FrameDecoder decoder;
    QString error;
    if (!decoder.append(framedFirst.left(2), &error) || decoder.take(&error)) return false;
    if (!decoder.append(framedFirst.mid(2) + encodeFrame(second), &error)) return false;
    if (decoder.take(&error) != first || decoder.take(&error) != second) return false;
    if (decoder.take(&error) || decoder.bufferedBytes() != 0) return false;

    FrameDecoder invalid;
    const QByteArray zeroHeader(4, '\0');
    if (!invalid.append(zeroHeader, &error) || invalid.take(&error) || error.isEmpty()) return false;
    try {
        encodeFrame(QByteArray(kMaxPayloadBytes + 1, 'x'));
        return false;
    } catch (const std::invalid_argument&) {
        // Oversized outgoing payloads are rejected.
    }
    std::cout << "PASS frame: big-endian length, split/coalesced frames and limits\n";
    return true;
}

bool loopbackCheck() {
    QTcpServer server;
    if (!server.listen(QHostAddress::LocalHost, 0)) {
        std::cerr << "FAIL TCP listen: " << server.errorString().toUtf8().constData() << '\n';
        return false;
    }
    QTcpSocket client;
    client.connectToHost(QHostAddress::LocalHost, server.serverPort());
    if (!client.waitForConnected(3000) || !server.waitForNewConnection(3000)) {
        std::cerr << "FAIL TCP connect/accept\n";
        return false;
    }
    std::unique_ptr<QTcpSocket> peer(server.nextPendingConnection());
    if (!peer) return false;
    const QByteArray payload = R"({"op":"ping"})";
    client.write(gamenotify::protocol::encodeFrame(payload));
    if (!client.waitForBytesWritten(3000) && client.bytesToWrite() != 0) return false;
    if (peer->bytesAvailable() == 0 && !peer->waitForReadyRead(3000)) return false;
    gamenotify::protocol::FrameDecoder decoder;
    QString error;
    if (!decoder.append(peer->readAll(), &error) || decoder.take(&error) != payload) {
        std::cerr << "FAIL TCP frame decode: " << error.toUtf8().constData() << '\n';
        return false;
    }
    std::cout << "PASS Qt TCP: loopback framed request\n";
    return true;
}

bool redisCheck() {
    QTcpSocket socket;
    socket.connectToHost(QHostAddress::LocalHost, 6379);
    if (!socket.waitForConnected(3000)) {
        std::cerr << "FAIL Redis connect: " << socket.errorString().toUtf8().constData() << '\n';
        return false;
    }
    socket.write("*1\r\n$4\r\nPING\r\n");
    if (!socket.waitForBytesWritten(3000) && socket.bytesToWrite() != 0) return false;
    if (socket.bytesAvailable() == 0 && !socket.waitForReadyRead(3000)) return false;
    if (!socket.readAll().startsWith("+PONG\r\n")) {
        std::cerr << "FAIL Redis PING response\n";
        return false;
    }
    std::cout << "PASS Redis: PING/PONG\n";
    return true;
}

bool mysqlCheck() {
    QTcpSocket socket;
    socket.connectToHost(QHostAddress::LocalHost, 3306);
    if (!socket.waitForConnected(3000)) {
        std::cerr << "FAIL MySQL TCP connect: " << socket.errorString().toUtf8().constData() << '\n';
        return false;
    }
    std::cout << "PASS MySQL: TCP service reachable\n";
    socket.disconnectFromHost();

    const QByteArray user = qgetenv("GAMENOTIFY_DB_USER");
    if (user.isEmpty()) {
        std::cout << "SKIP MySQL SELECT 1: set GAMENOTIFY_DB_USER and GAMENOTIFY_DB_PASSWORD locally\n";
        return true;
    }
    const QByteArray password = qgetenv("GAMENOTIFY_DB_PASSWORD");
    MYSQL* connection = mysql_init(nullptr);
    if (!connection) return false;
    const unsigned int timeoutSeconds = 3;
    mysql_options(connection, MYSQL_OPT_CONNECT_TIMEOUT, &timeoutSeconds);
    mysql_options(connection, MYSQL_OPT_READ_TIMEOUT, &timeoutSeconds);
    const bool connected = mysql_real_connect(connection, "127.0.0.1", user.constData(),
                                              password.constData(), nullptr, 3306, nullptr, 0) != nullptr;
    if (!connected) {
        std::cerr << "FAIL MySQL authentication: " << mysql_error(connection) << '\n';
        mysql_close(connection);
        return false;
    }
    const bool queried = mysql_query(connection, "SELECT 1") == 0;
    MYSQL_RES* result = queried ? mysql_store_result(connection) : nullptr;
    const bool valid = result && mysql_num_rows(result) == 1;
    if (result) mysql_free_result(result);
    mysql_close(connection);
    if (!valid) {
        std::cerr << "FAIL MySQL SELECT 1\n";
        return false;
    }
    std::cout << "PASS MySQL: authenticated SELECT 1\n";
    return true;
}

}  // namespace

int main(int argc, char* argv[]) {
    QApplication app(argc, argv);
    if (argc != 2) {
        std::cout << "Usage: gamenotify_env_smoke --frame-check|--window-check|--network-check\n";
        return 2;
    }
    const QByteArray option(argv[1]);
    if (option == "--frame-check") return frameCheck() ? 0 : 1;
    if (option == "--window-check") {
        QWidget window;
        window.setWindowTitle(QStringLiteral("GameNotify UI smoke"));
        window.resize(300, 120);
        window.show();
        QTimer::singleShot(200, &app, &QCoreApplication::quit);
        const int result = app.exec();
        if (result == 0) std::cout << "PASS Qt Widgets: platform plugin and event loop\n";
        return result;
    }
    if (option == "--network-check") {
        return loopbackCheck() && redisCheck() && mysqlCheck() ? 0 : 1;
    }
    std::cerr << "Unknown option\n";
    return 2;
}
