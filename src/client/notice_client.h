#pragma once

#include "protocol/frame.h"

#include <QElapsedTimer>
#include <QHash>
#include <QJsonObject>
#include <QObject>
#include <QTcpSocket>
#include <QTimer>

namespace gamenotify::client {

enum class SessionEnd {
    Connecting,
    LoginStarted,
    LoginTimedOut,
    Disconnected,
    Expired,
    Invalidated,
    LoggedOut,
    PasswordChanged,
    UsernameChanged
};

class NoticeClient : public QObject {
    Q_OBJECT
public:
    explicit NoticeClient(QObject* parent = nullptr);
    ~NoticeClient() override;
    void connectToServer(quint16 port = 45832);
    QString hello();
    QString registerPlayer(const QString& username, const QString& displayName, const QString& password);
    QString changePassword(const QString& oldPassword, const QString& newPassword);
    QString changeUsername(const QString& currentPassword, const QString& newUsername);
    bool login(const QString& username, const QString& password, const QString& expectedRole = {});
    void logout();
    QString request(const QString& op, const QJsonObject& data = {}, const QString& requestId = {});
    bool isConnected() const { return socket_.state() == QAbstractSocket::ConnectedState; }
    bool isAuthenticated() const { return !token_.isEmpty(); }
    QJsonObject account() const { return account_; }
    const QByteArray& creationRecoveryKey() const { return creationRecoveryKey_; }
signals:
    void connected();
    void disconnected();
    void authenticated(const QJsonObject& account);
    void sessionEnded(SessionEnd reason, const QString& message);
    void response(const QString& op, const QJsonObject& value);
    void transportError(const QString& message);
private:
    struct Pending { QString op; quint64 generation; qint64 deadline; bool quiet; };
    QString send(const QString& op, const QJsonObject& data, const QString& id, const QString& token, bool quiet = false);
    void clearSession(SessionEnd reason, const QString& message);
    void readResponses();
    void handle(const QJsonObject& value);
    QTcpSocket socket_;
    protocol::FrameDecoder decoder_;
    QHash<QString, Pending> pending_;
    QElapsedTimer clock_;
    quint64 generation_ = 0;
    QString token_;
    QByteArray creationRecoveryKey_;
    QJsonObject account_;
    QTimer expires_;
    QTimer heartbeat_;
    QTimer timeouts_;
};

}  // namespace gamenotify::client
