#pragma once

#include "protocol/frame.h"
#include "server/scheduler.h"
#include "auth/sessions.h"

#include <QJsonObject>
#include <QHash>
#include <QObject>
#include <QPointer>
#include <QThreadPool>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>

namespace gamenotify::server {

class NoticeServer : public QObject {
public:
    explicit NoticeServer(QObject* parent = nullptr);
    ~NoticeServer() override;

    bool start(quint16 port);
    void stop();
    quint16 port() const { return listener_.serverPort(); }
    QString errorString() const { return listener_.errorString(); }

private:
    void acceptPending();
    void readSocket(QTcpSocket* socket, protocol::FrameDecoder* decoder, quint64 connectionId);
    void protocolError(QTcpSocket* socket, const QString& message);
    void enqueue(QTcpSocket* socket, quint64 connectionId, const QJsonObject& request, int payloadBytes);
    void send(QTcpSocket* socket, const QJsonObject& response);
    qint64 queuedWriteBytes() const;
    QJsonObject transportStats() const;

    QTcpServer listener_;
    Scheduler scheduler_;
    auth::Sessions sessions_;
    QThreadPool workers_;
    QHash<quint64, QPointer<QTcpSocket>> peers_;  // Network thread only.
    quint64 nextConnectionId_ = 0;
    int bufferedReadBytes_ = 0;
    int inFlightBytes_ = 0;
    int inFlight_ = 0;  // Accessed only by the network event loop.
    int peakPeers_ = 0, peakReadBytes_ = 0, peakInFlight_ = 0;
    qint64 peakWriteBytes_ = 0;
    quint64 rejectedPeers_ = 0, rejectedRequests_ = 0, closedForBufferLimit_ = 0;
    bool stopping_ = false;
};

}  // namespace gamenotify::server
