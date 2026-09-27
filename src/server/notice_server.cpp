#include "server/notice_server.h"

#include "server/request_handler.h"
#include "business/repository.h"
#include "db/connection.h"

#include <QHostAddress>
#include <QJsonDocument>
#include <QMetaObject>
#include <QPointer>
#include <QRunnable>
#include <QTimer>

#include <iostream>
#include <stdexcept>

namespace gamenotify::server {

NoticeServer::NoticeServer(QObject* parent) : QObject(parent) {
    workers_.setMaxThreadCount(4);
    connect(&listener_, &QTcpServer::newConnection, this, [this] { acceptPending(); });
    dueTimer_.setInterval(1000);
    connect(&dueTimer_, &QTimer::timeout, this, [this] { scheduleDue(); });
}

NoticeServer::~NoticeServer() { stop(); }

bool NoticeServer::start(quint16 port) {
    if (!listener_.listen(QHostAddress::LocalHost, port)) return false;
    stopping_ = false;
    dueTimer_.start();
    scheduleDue();  // Recover expired leases and overdue notices at startup.
    return true;
}

void NoticeServer::stop() {
    if (stopping_) return;
    stopping_ = true;
    dueTimer_.stop();
    listener_.close();
    const auto connectedPeers = peers_.values();
    peers_.clear();
    for (const QPointer<QTcpSocket>& peer : connectedPeers) {
        if (peer) peer->abort();
    }
    workers_.waitForDone();
}

void NoticeServer::acceptPending() {
    while (listener_.hasPendingConnections()) {
        QTcpSocket* socket = listener_.nextPendingConnection();
        const quint64 connectionId = ++nextConnectionId_;
        peers_.insert(connectionId, socket);
        auto* decoder = new protocol::FrameDecoder;
        auto* idle = new QTimer(socket);
        idle->setSingleShot(true);
        idle->setInterval(60000);
        connect(idle, &QTimer::timeout, socket, &QTcpSocket::disconnectFromHost);
        connect(socket, &QTcpSocket::bytesWritten, idle, [idle] { idle->start(); });
        connect(socket, &QTcpSocket::readyRead, socket, [this, socket, decoder, idle, connectionId] {
            idle->start();
            readSocket(socket, decoder, connectionId);
        });
        connect(socket, &QTcpSocket::disconnected, this, [this, connectionId] {
            peers_.remove(connectionId);
        });
        connect(socket, &QTcpSocket::disconnected, socket, &QTcpSocket::deleteLater);
        connect(socket, &QObject::destroyed, this, [decoder] { delete decoder; });
        idle->start();
    }
}

void NoticeServer::readSocket(QTcpSocket* socket, protocol::FrameDecoder* decoder,
                              quint64 connectionId) {
    QString error;
    if (!decoder->append(socket->readAll(), &error)) {
        protocolError(socket, error);
        return;
    }
    while (true) {
        error.clear();
        const auto payload = decoder->take(&error);
        if (!error.isEmpty()) {
            protocolError(socket, error);
            return;
        }
        if (!payload) return;
        QJsonParseError parseError;
        const QJsonDocument document = QJsonDocument::fromJson(*payload, &parseError);
        if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
            protocolError(socket, QStringLiteral("payload must be a JSON object"));
            return;
        }
        enqueue(socket, connectionId, document.object());
    }
}

void NoticeServer::protocolError(QTcpSocket* socket, const QString& message) {
    send(socket, {{QStringLiteral("request_id"), QString()}, {QStringLiteral("ok"), false},
                  {QStringLiteral("code"), QStringLiteral("PROTOCOL_ERROR")},
                  {QStringLiteral("message"), message}});
    socket->disconnectFromHost();
}

void NoticeServer::enqueue(QTcpSocket* socket, quint64 connectionId, const QJsonObject& request) {
    if (stopping_ || inFlight_ >= kMaxInFlight) {
        send(socket, {{QStringLiteral("request_id"), request.value(QStringLiteral("request_id")).toString()},
                      {QStringLiteral("ok"), false}, {QStringLiteral("code"), QStringLiteral("SERVER_BUSY")},
                      {QStringLiteral("message"), QStringLiteral("request queue is full")}});
        return;
    }
    ++inFlight_;
    workers_.start(QRunnable::create([this, connectionId, request] {
        const QJsonObject response = handleRequest(request);
        QMetaObject::invokeMethod(this, [this, connectionId, response] {
            --inFlight_;
            const QPointer<QTcpSocket> peer = peers_.value(connectionId);
            if (peer && peer->state() == QAbstractSocket::ConnectedState) send(peer, response);
        }, Qt::QueuedConnection);
    }));
}

void NoticeServer::scheduleDue() {
    if (stopping_ || schedulerBusy_) return;
    schedulerBusy_ = true;
    workers_.start(QRunnable::create([this] {
        try {
            db::Connection connection;
            business::Repository repository(connection);
            repository.runDue(100);
        } catch (const db::DbError& error) {
            std::cerr << "background due scan: database error " << error.code() << '\n';
        } catch (const std::exception& error) {
            std::cerr << "background due scan: " << error.what() << '\n';
        }
        QMetaObject::invokeMethod(this, [this] { schedulerBusy_ = false; }, Qt::QueuedConnection);
    }));
}

void NoticeServer::send(QTcpSocket* socket, const QJsonObject& response) {
    QByteArray payload = QJsonDocument(response).toJson(QJsonDocument::Compact);
    try {
        socket->write(protocol::encodeFrame(payload));
    } catch (const std::invalid_argument&) {
        socket->disconnectFromHost();
    }
}

}  // namespace gamenotify::server
