#include "server/notice_server.h"

#include "server/request_handler.h"

#include <QHostAddress>
#include <QJsonDocument>
#include <QMetaObject>
#include <QPointer>
#include <QRunnable>
#include <QTimer>

#include <iostream>
#include <stdexcept>

namespace gamenotify::server {

namespace {
qint64 sessionLifetime() {
    bool ok = false;
    const int seconds = qEnvironmentVariable("GAMENOTIFY_SESSION_TTL_SECONDS", "1800").toInt(&ok);
    if (!ok || seconds < 1 || seconds > 1800) throw std::invalid_argument("session lifetime must be 1..1800 seconds");
    return static_cast<qint64>(seconds) * 1000;
}
}

NoticeServer::NoticeServer(QObject* parent) : QObject(parent), sessions_(sessionLifetime()) {
    workers_.setMaxThreadCount(4);
    connect(&listener_, &QTcpServer::newConnection, this, [this] { acceptPending(); });
}

NoticeServer::~NoticeServer() { stop(); }

bool NoticeServer::start(quint16 port) {
    if (!listener_.listen(QHostAddress::LocalHost, port)) return false;
    stopping_ = false;
    scheduler_.start();
    return true;
}

void NoticeServer::stop() {
    if (stopping_) return;
    stopping_ = true;
    listener_.close();
    scheduler_.stop();
    const auto connectedPeers = peers_.values();
    peers_.clear();
    sessions_.clear();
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
        sessions_.open(connectionId);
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
            sessions_.close(connectionId);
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
    quint64 generation = sessions_.generation(connectionId);
    if (validEnvelope(request) && request.value("op").toString() == "logout") {
        auto response = handleRequest(request, {}, sessions_, connectionId, generation);
        if (request.contains("client_generation")) response.insert("client_generation", request.value("client_generation"));
        send(socket, response);
        return;
    }
    if (stopping_ || inFlight_ >= kMaxInFlight) {
        send(socket, {{"client_generation", request.value("client_generation")},
                      {QStringLiteral("request_id"), request.value(QStringLiteral("request_id")).toString()},
                      {QStringLiteral("ok"), false}, {QStringLiteral("code"), QStringLiteral("SERVER_BUSY")},
                      {QStringLiteral("message"), QStringLiteral("request queue is full")}});
        return;
    }
    if (validEnvelope(request) && request.value("op").toString() == "login") {
        generation = sessions_.beginLogin(connectionId);
    }
    ++inFlight_;
    workers_.start(QRunnable::create([this, connectionId, generation, request] {
        QJsonObject response = handleRequest(request, scheduler_.stats(), sessions_, connectionId, generation);
        if (request.contains("client_generation")) response.insert("client_generation", request.value("client_generation"));
        const QString op = request.value(QStringLiteral("op")).toString();
        QMetaObject::invokeMethod(this, [this, connectionId, response, op] {
            --inFlight_;
            if (response.value(QStringLiteral("ok")).toBool() &&
                (op == QStringLiteral("create_notice") || op == QStringLiteral("cancel_notice"))) {
                scheduler_.hint(response.value(QStringLiteral("data")).toObject());
            }
            const QPointer<QTcpSocket> peer = peers_.value(connectionId);
            if (peer && peer->state() == QAbstractSocket::ConnectedState) send(peer, response);
        }, Qt::QueuedConnection);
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
