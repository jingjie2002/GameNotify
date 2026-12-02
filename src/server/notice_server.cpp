#include "server/notice_server.h"

#include "server/request_handler.h"

#include <QHostAddress>
#include <QJsonDocument>
#include <QMetaObject>
#include <QPointer>
#include <QRunnable>
#include <QTimer>

#include <iostream>
#include <memory>
#include <stdexcept>

namespace gamenotify::server {

namespace {
constexpr int kMaxPeers = 64;
constexpr int kSocketReadBytes = 64 * 1024;
constexpr int kMaxTransportBytes = 16 * 1024 * 1024;
constexpr int kMaxDecoderBytes = kMaxTransportBytes - kMaxPeers * kSocketReadBytes;
constexpr int kMaxInFlight = 64;
constexpr int kMaxInFlightBytes = 4 * 1024 * 1024;

QJsonValue clientGeneration(const QJsonObject& request) {
    const auto value = request.value("client_generation");
    if (value.isDouble() || (value.isString() && value.toString().size() <= 20)) return value;
    return QJsonValue(QJsonValue::Undefined);
}

qint64 sessionLifetime() {
    bool ok = false;
    const int seconds = qEnvironmentVariable("GAMENOTIFY_SESSION_TTL_SECONDS", "1800").toInt(&ok);
    if (!ok || seconds < 1 || seconds > 1800) throw std::invalid_argument("session lifetime must be 1..1800 seconds");
    return static_cast<qint64>(seconds) * 1000;
}
}

NoticeServer::NoticeServer(QObject* parent) : QObject(parent), sessions_(sessionLifetime()) {
    workers_.setMaxThreadCount(4);
    listener_.setMaxPendingConnections(kMaxPeers);
    connect(&listener_, &QTcpServer::newConnection, this, [this] { acceptPending(); });
}

NoticeServer::~NoticeServer() { stop(); }

bool NoticeServer::start(quint16 port) {
    if (!listener_.listen(QHostAddress::LocalHost, port)) return false;
    stopping_ = false;
    scheduler_.start(port);
    return true;
}

void NoticeServer::stop() {
    if (stopping_) return;
    stopping_ = true;
    listener_.close();
    const auto connectedPeers = peers_.values();
    peers_.clear();
    sessions_.clear();
    for (const QPointer<QTcpSocket>& peer : connectedPeers) {
        if (peer) peer->abort();
    }
    workers_.clear();
    scheduler_.stop();
    workers_.waitForDone();
}

void NoticeServer::acceptPending() {
    while (listener_.hasPendingConnections()) {
        QTcpSocket* socket = listener_.nextPendingConnection();
        if (peers_.size() == kMaxPeers) {
            ++rejectedPeers_;
            socket->abort();
            socket->deleteLater();
            continue;
        }
        socket->setReadBufferSize(kSocketReadBytes);
        const quint64 connectionId = ++nextConnectionId_;
        peers_.insert(connectionId, socket);
        peakPeers_ = qMax(peakPeers_, peers_.size());
        sessions_.open(connectionId);
        const auto decoder = std::make_shared<protocol::FrameDecoder>();
        auto* idle = new QTimer(socket);
        idle->setSingleShot(true);
        idle->setInterval(60000);
        connect(idle, &QTimer::timeout, socket, &QTcpSocket::abort);
        connect(socket, &QTcpSocket::bytesWritten, idle, [idle] { idle->start(); });
        connect(socket, &QTcpSocket::readyRead, socket, [this, socket, decoder, idle, connectionId] {
            idle->start();
            readSocket(socket, decoder.get(), connectionId);
        });
        connect(socket, &QTcpSocket::disconnected, this, [this, decoder, connectionId] {
            bufferedReadBytes_ -= decoder->bufferedBytes();
            peers_.remove(connectionId);
            sessions_.close(connectionId);
        });
        connect(socket, &QTcpSocket::disconnected, socket, &QTcpSocket::deleteLater);
        idle->start();
    }
}

void NoticeServer::readSocket(QTcpSocket* socket, protocol::FrameDecoder* decoder,
                              quint64 connectionId) {
    QString error;
    const auto chunk = socket->readAll();
    if (chunk.size() > kMaxDecoderBytes - bufferedReadBytes_ ||
        chunk.size() + decoder->bufferedBytes() > protocol::kMaxBufferedBytes - kSocketReadBytes) {
        ++closedForBufferLimit_;
        protocolError(socket, QStringLiteral("connection buffer limit exceeded"));
        return;
    }
    if (!decoder->append(chunk, &error)) {
        protocolError(socket, error);
        return;
    }
    bufferedReadBytes_ += chunk.size();
    peakReadBytes_ = qMax(peakReadBytes_, bufferedReadBytes_);
    while (socket->state() == QAbstractSocket::ConnectedState) {
        error.clear();
        const int before = decoder->bufferedBytes();
        const auto payload = decoder->take(&error);
        bufferedReadBytes_ -= before - decoder->bufferedBytes();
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
        enqueue(socket, connectionId, document.object(), payload->size());
    }
}

void NoticeServer::protocolError(QTcpSocket* socket, const QString& message) {
    send(socket, {{QStringLiteral("request_id"), QString()}, {QStringLiteral("ok"), false},
                  {QStringLiteral("code"), QStringLiteral("PROTOCOL_ERROR")},
                  {QStringLiteral("message"), message}});
    socket->disconnectFromHost();
}

void NoticeServer::enqueue(QTcpSocket* socket, quint64 connectionId, const QJsonObject& request, int payloadBytes) {
    quint64 generation = sessions_.generation(connectionId);
    const auto echoedGeneration = clientGeneration(request);
    if (validEnvelope(request) && request.value("op").toString() == "logout") {
        auto response = handleRequest(request, {}, sessions_, connectionId, generation);
        response.insert("client_generation", echoedGeneration);
        send(socket, response);
        return;
    }
    if (stopping_ || inFlight_ >= kMaxInFlight || payloadBytes > kMaxInFlightBytes - inFlightBytes_) {
        ++rejectedRequests_;
        send(socket, {{"client_generation", echoedGeneration},
                      {QStringLiteral("request_id"), request.value(QStringLiteral("request_id")).toString().left(36)},
                      {QStringLiteral("ok"), false}, {QStringLiteral("code"), QStringLiteral("SERVER_BUSY")},
                      {QStringLiteral("message"), QStringLiteral("request queue is full")}});
        return;
    }
    if (validEnvelope(request) && request.value("op").toString() == "login") {
        generation = sessions_.beginLogin(connectionId);
    }
    ++inFlight_;
    inFlightBytes_ += payloadBytes;
    peakInFlight_ = qMax(peakInFlight_, inFlight_);
    workers_.start(QRunnable::create([this, connectionId, generation, request, payloadBytes, echoedGeneration] {
        QJsonObject response = handleRequest(request, scheduler_.stats(), sessions_, connectionId, generation);
        response.insert("client_generation", echoedGeneration);
        const QString op = request.value(QStringLiteral("op")).toString();
        QMetaObject::invokeMethod(this, [this, connectionId, response, op, payloadBytes]() mutable {
            --inFlight_;
            inFlightBytes_ -= payloadBytes;
            if (response.value(QStringLiteral("ok")).toBool() &&
                (op == QStringLiteral("create_notice") || op == QStringLiteral("cancel_notice"))) {
                scheduler_.hint(response.value(QStringLiteral("data")).toObject());
            }
            auto data = response.value("data").toObject();
            if (op == "health" && response.value("ok").toBool() && data.contains("server_available")) {
                data.insert("transport", transportStats());
                response.insert("data", data);
            }
            const QPointer<QTcpSocket> peer = peers_.value(connectionId);
            if (peer && peer->state() == QAbstractSocket::ConnectedState) send(peer, response);
        }, Qt::QueuedConnection);
    }));
}

void NoticeServer::send(QTcpSocket* socket, const QJsonObject& response) {
    auto payload = QJsonDocument(response).toJson(QJsonDocument::Compact);
    if (payload.size() > protocol::kMaxPayloadBytes) {
        payload = QJsonDocument(QJsonObject{
            {"request_id", response.value("request_id").toString().left(36)},
            {"client_generation", response.value("client_generation")},
            {"ok", false}, {"code", "RESPONSE_TOO_LARGE"},
            {"message", "the requested result exceeds the response limit"}
        }).toJson(QJsonDocument::Compact);
    }
    auto frame = protocol::encodeFrame(payload);
    const auto queued = queuedWriteBytes();
    if (frame.size() > protocol::kMaxBufferedBytes - socket->bytesToWrite() ||
        frame.size() > kMaxTransportBytes - queued) {
        ++closedForBufferLimit_;
        socket->abort();
        return;
    }
    if (socket->write(frame) < 0) {
        socket->abort();
        return;
    }
    peakWriteBytes_ = qMax(peakWriteBytes_, queued + frame.size());
}

qint64 NoticeServer::queuedWriteBytes() const {
    qint64 bytes = 0;
    for (const auto& socket : peers_) if (socket) bytes += socket->bytesToWrite();
    return bytes;
}

QJsonObject NoticeServer::transportStats() const {
    return {
        {"connections", peers_.size()}, {"connection_limit", kMaxPeers}, {"peak_connections", peakPeers_},
        {"read_decoder_bytes", bufferedReadBytes_}, {"peak_read_decoder_bytes", peakReadBytes_},
        {"socket_read_limit_bytes", kSocketReadBytes}, {"decoder_limit_bytes", kMaxDecoderBytes},
        {"write_queued_bytes", static_cast<double>(queuedWriteBytes())},
        {"peak_write_queued_bytes", static_cast<double>(peakWriteBytes_)},
        {"write_limit_bytes", kMaxTransportBytes}, {"request_queue", inFlight_},
        {"request_queue_limit", kMaxInFlight}, {"peak_request_queue", peakInFlight_},
        {"rejected_peers", QString::number(rejectedPeers_)}, {"rejected_requests", QString::number(rejectedRequests_)},
        {"closed_for_buffer_limit", QString::number(closedForBufferLimit_)}
    };
}

}  // namespace gamenotify::server
