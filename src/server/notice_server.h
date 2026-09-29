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
    void enqueue(QTcpSocket* socket, quint64 connectionId, const QJsonObject& request);
    void send(QTcpSocket* socket, const QJsonObject& response);

    QTcpServer listener_;
    Scheduler scheduler_;
    auth::Sessions sessions_;
    QThreadPool workers_;
    QHash<quint64, QPointer<QTcpSocket>> peers_;  // Network thread only.
    quint64 nextConnectionId_ = 0;
    int inFlight_ = 0;  // Accessed only by the network event loop.
    bool stopping_ = false;
    static constexpr int kMaxInFlight = 64;
};

}  // namespace gamenotify::server
