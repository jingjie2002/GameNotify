#include "client/notice_client.h"

#include <QHostAddress>
#include <QJsonDocument>
#include <QUuid>

#include <stdexcept>

namespace gamenotify::client {

NoticeClient::NoticeClient(QObject* parent) : QObject(parent) {
    clock_.start();
    expires_.setSingleShot(true);
    expires_.setTimerType(Qt::PreciseTimer);
    connect(&expires_, &QTimer::timeout, this, [this] {
        clearSession(SessionEnd::Expired, QStringLiteral("登录已过期，请重新登录"));
    });
    heartbeat_.setInterval(25000);
    connect(&heartbeat_, &QTimer::timeout, this, [this] {
        if (!isConnected()) return;
        for (const auto& pending : pending_) if (pending.quiet) return;
        send(isAuthenticated() ? "whoami" : "hello", {}, {}, token_, true);
    });
    heartbeat_.start();
    timeouts_.setInterval(500);
    connect(&timeouts_, &QTimer::timeout, this, [this] {
        const auto now = clock_.elapsed();
        // Callbacks can clear or replace other pending requests.
        const auto ids = pending_.keys();
        for (const auto& id : ids) {
            const auto it = pending_.find(id);
            if (it == pending_.end() || it->deadline > now) continue;
            const auto pending = *it;
            pending_.erase(it);
            if (pending.quiet) {
                emit transportError(QStringLiteral("通知服务响应超时"));
                socket_.abort();
                break;
            }
            if (pending.op == "login") {
                clearSession(SessionEnd::LoginTimedOut, QStringLiteral("登录超时，请重连后重试"));
                socket_.abort();
            }
            emit response(pending.op, {{"request_id", id}, {"ok", false}, {"code", "CLIENT_TIMEOUT"},
                {"message", QStringLiteral("等待服务响应超时")}});
        }
    });
    timeouts_.start();
    connect(&socket_, &QTcpSocket::connected, this, &NoticeClient::connected);
    connect(&socket_, &QTcpSocket::readyRead, this, &NoticeClient::readResponses);
    connect(&socket_, &QTcpSocket::disconnected, this, [this] {
        clearSession(SessionEnd::Disconnected, QStringLiteral("连接已断开，正在恢复连接"));
        decoder_ = protocol::FrameDecoder{};
        emit disconnected();
    });
    connect(&socket_, QOverload<QAbstractSocket::SocketError>::of(&QTcpSocket::error), this,
            [this](QAbstractSocket::SocketError) { emit transportError(socket_.errorString()); });
}

NoticeClient::~NoticeClient() { QObject::disconnect(&socket_, nullptr, this, nullptr); socket_.abort(); }

void NoticeClient::clearSession(SessionEnd reason, const QString& message) {
    ++generation_;
    token_.clear();
    creationRecoveryKey_.fill('\0');
    creationRecoveryKey_.clear();
    account_ = {};
    pending_.clear();
    expires_.stop();
    emit sessionEnded(reason, message);
}

void NoticeClient::connectToServer(quint16 port) {
    socket_.abort();
    clearSession(SessionEnd::Connecting, QStringLiteral("尚未登录"));
    decoder_ = protocol::FrameDecoder{};
    socket_.connectToHost(QHostAddress::LocalHost, port);
}

bool NoticeClient::login(const QString& username, const QString& password, const QString& expectedRole) {
    clearSession(SessionEnd::LoginStarted, QStringLiteral("正在登录"));
    QJsonObject data{{"username", username}, {"password", password}};
    if (!expectedRole.isEmpty()) data.insert("expected_role", expectedRole);
    return !send("login", data, {}, {}).isEmpty();
}

QString NoticeClient::hello() { return send("hello", {}, {}, {}); }

QString NoticeClient::registerPlayer(const QString& username, const QString& displayName, const QString& password) {
    if (isAuthenticated()) { emit transportError(QStringLiteral("请先退出登录")); return {}; }
    return send("register_player", {{"username", username}, {"display_name", displayName}, {"password", password}}, {}, {});
}

QString NoticeClient::changePassword(const QString& oldPassword, const QString& newPassword) {
    return request("change_password", {{"old_password", oldPassword}, {"new_password", newPassword}});
}

QString NoticeClient::changeUsername(const QString& currentPassword, const QString& newUsername) {
    return request("change_username", {{"current_password", currentPassword}, {"new_username", newUsername}});
}

void NoticeClient::logout() {
    const QString token = token_;
    clearSession(SessionEnd::LoggedOut, QStringLiteral("已退出登录"));
    if (isConnected()) send("logout", {}, {}, token);
}

QString NoticeClient::request(const QString& op, const QJsonObject& data, const QString& id) {
    if (op == "login" || op == "logout" || op == "hello" || op == "register_player" || op == "initialize_admin" || op == "account_setup") {
        emit transportError(QStringLiteral("请使用专用的连接、登录或退出接口")); return {};
    }
    if (!isAuthenticated()) { emit transportError(QStringLiteral("请先登录")); return {}; }
    return send(op, data, id, token_);
}

QString NoticeClient::send(const QString& op, const QJsonObject& data, const QString& requestedId, const QString& token, bool quiet) {
    if (!isConnected()) { emit transportError(QStringLiteral("尚未连接服务端")); return {}; }
    const QString id = requestedId.isEmpty() ? QUuid::createUuid().toString(QUuid::WithoutBraces) : requestedId;
    if (pending_.contains(id)) { emit transportError(QStringLiteral("该请求正在处理中，请等待响应")); return {}; }
    QJsonObject value{{"request_id", id}, {"op", op}, {"data", data},
                      {"client_generation", QString::number(generation_)}};
    if (!token.isEmpty()) value.insert("session_token", token);
    try {
        const QByteArray wire = protocol::encodeFrame(QJsonDocument(value).toJson(QJsonDocument::Compact));
        if (socket_.write(wire) < 0) throw std::runtime_error("socket write failed");
    } catch (const std::exception&) { emit transportError(QStringLiteral("请求发送失败或超过协议上限")); return {}; }
    pending_.insert(id, {op, generation_, clock_.elapsed() + 15000, quiet});
    return id;
}

void NoticeClient::readResponses() {
    QString error;
    if (!decoder_.append(socket_.readAll(), &error)) { emit transportError(error); socket_.abort(); return; }
    while (true) {
        error.clear();
        const auto payload = decoder_.take(&error);
        if (!error.isEmpty()) { emit transportError(error); socket_.abort(); return; }
        if (!payload) return;
        QJsonParseError parseError;
        const auto document = QJsonDocument::fromJson(*payload, &parseError);
        if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
            emit transportError(QStringLiteral("服务端响应格式错误")); socket_.abort(); return;
        }
        handle(document.object());
    }
}

void NoticeClient::handle(const QJsonObject& value) {
    const QString id = value.value("request_id").toString();
    const auto it = pending_.find(id);
    if (it == pending_.end()) return;
    const auto pending = *it;
    // Echoed generation also rejects an old reply when a caller reuses an ID after switching accounts.
    if (pending.generation != generation_ || value.value("client_generation").toString() != QString::number(generation_)) return;
    pending_.erase(it);
    if (!value.value("ok").isBool() || !value.value("code").isString()) {
        emit transportError(QStringLiteral("服务端响应包络错误")); socket_.abort(); return;
    }
    if (pending.op == "login" && value.value("ok").toBool()) {
        const auto data = value.value("data").toObject();
        const auto profile = data.value("account").toObject();
        const auto token = data.value("session_token").toString();
        const auto encodedRecoveryKey = data.value("creation_recovery_key").toString().toLatin1();
        const auto recoveryKey = QByteArray::fromHex(encodedRecoveryKey);
        const double seconds = data.value("expires_in_seconds").toDouble();
        if (token.size() != 43 || (profile.value("role") != "admin" && profile.value("role") != "player") ||
            seconds <= 0 || seconds > 1800 ||
            (data.contains("creation_recovery_key") && (profile.value("role") != "admin" ||
              recoveryKey.size() != 32 || recoveryKey.toHex() != encodedRecoveryKey))) {
            emit transportError(QStringLiteral("登录响应格式错误")); socket_.abort(); return;
        }
        token_ = token;
        creationRecoveryKey_ = recoveryKey;
        account_ = profile;
        expires_.start(static_cast<int>(seconds * 1000));
        emit authenticated(account_);
        // The raw login reply carries secrets that are not part of the public account profile.
        return;
    }
    const QString code = value.value("code").toString();
    if (isAuthenticated() && code == "AUTH_EXPIRED") {
        clearSession(SessionEnd::Expired, QStringLiteral("登录已过期，请重新登录"));
        return;
    }
    if (isAuthenticated() && (code == "AUTH_REQUIRED" || code == "AUTH_INVALID")) {
        clearSession(SessionEnd::Invalidated, QStringLiteral("会话失效，请重新登录"));
        return;
    }
    if (pending.quiet) {
        if (!value.value("ok").toBool()) emit transportError(QStringLiteral("消息连接暂时不可用，请重试"));
        return;
    }
    emit response(pending.op, value);
    if (pending.op == "change_password" && value.value("ok").toBool())
        clearSession(SessionEnd::PasswordChanged, QStringLiteral("密码已修改，请使用新密码重新登录"));
    if (pending.op == "change_username" && value.value("ok").toBool())
        clearSession(SessionEnd::UsernameChanged, QStringLiteral("账号已修改，请使用新账号重新登录"));
}

}  // namespace gamenotify::client
