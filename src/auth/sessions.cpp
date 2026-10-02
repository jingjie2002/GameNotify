#include "auth/sessions.h"
#include "auth/password.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QMutexLocker>

#include <chrono>

namespace gamenotify::auth {

QJsonObject Principal::json() const {
    return {{"id", QString::number(id)}, {"username", username}, {"display_name", displayName},
            {"role", role}, {"player_id", playerId ? QJsonValue(QString::number(*playerId)) : QJsonValue(QJsonValue::Null)}};
}

Sessions::Sessions(qint64 ttlMs, std::function<qint64()> now) : ttlMs_(ttlMs), now_(std::move(now)) {
    if (ttlMs < 1 || ttlMs > 1800000) throw std::invalid_argument("session lifetime out of range");
    if (!now_) now_ = [] { return std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count(); };
}

void Sessions::open(quint64 id) { QMutexLocker lock(&mutex_); connections_.insert(id, Entry{}); }
void Sessions::close(quint64 id) { QMutexLocker lock(&mutex_); connections_.remove(id); }
void Sessions::clear() { QMutexLocker lock(&mutex_); connections_.clear(); attempts_.clear(); }

quint64 Sessions::generation(quint64 id) {
    QMutexLocker lock(&mutex_);
    if (!connections_.contains(id)) throw AuthError("AUTH_INVALID", "connection is no longer active");
    return connections_.value(id).generation;
}

quint64 Sessions::beginLogin(quint64 id) {
    QMutexLocker lock(&mutex_);
    auto it = connections_.find(id);
    if (it == connections_.end()) throw AuthError("AUTH_INVALID", "connection is no longer active");
    const quint64 next = it->generation + 1;
    *it = Entry{};
    it->generation = next;
    return next;
}

QJsonObject Sessions::activate(quint64 id, quint64 generation, const Principal& principal) {
    const QString token = QString::fromLatin1(randomBytes(32).toBase64(
        QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals));
    QMutexLocker lock(&mutex_);
    auto it = connections_.find(id);
    if (it == connections_.end() || it->generation != generation) {
        throw AuthError("AUTH_INVALID", "login was superseded or connection closed");
    }
    it->principal = principal;
    it->tokenHash = QCryptographicHash::hash(token.toLatin1(), QCryptographicHash::Sha256);
    it->expires = now_() + ttlMs_;
    return {{"account", principal.json()}, {"session_token", token},
            {"expires_at_utc", QDateTime::currentDateTimeUtc().addMSecs(ttlMs_).toString(Qt::ISODateWithMs)},
            {"expires_in_seconds", static_cast<double>(ttlMs_) / 1000}};
}

Principal Sessions::authorizeLocked(quint64 id, quint64 generation, const QString& token) {
    const auto it = connections_.constFind(id);
    if (it == connections_.cend() || it->generation != generation) {
        throw AuthError("AUTH_INVALID", "session is no longer valid");
    }
    if (it->principal.id == 0 || token.isEmpty()) throw AuthError("AUTH_REQUIRED", "login is required");
    if (token.size() != 43 || !constantTimeEqual(it->tokenHash,
        QCryptographicHash::hash(token.toLatin1(), QCryptographicHash::Sha256))) {
        throw AuthError("AUTH_INVALID", "session is no longer valid");
    }
    if (now_() >= it->expires) throw AuthError("AUTH_EXPIRED", "session has expired");
    return it->principal;
}

Principal Sessions::authorize(quint64 id, quint64 generation, const QString& token) {
    QMutexLocker lock(&mutex_);
    return authorizeLocked(id, generation, token);
}

void Sessions::logout(quint64 id, quint64 generation, const QString& token) {
    QMutexLocker lock(&mutex_);
    const auto it = connections_.constFind(id);
    if (it == connections_.cend() || it->generation != generation) throw AuthError("AUTH_INVALID", "connection is no longer active");
    // A guest can also cancel a login still running on a worker.
    if (it->principal.id != 0) authorizeLocked(id, generation, token);
    auto& entry = connections_[id];
    const quint64 next = entry.generation + 1;
    entry = Entry{};
    entry.generation = next;
}

void Sessions::allowLogin(const QString& username) {
    allowAttempt(username, 5, "AUTH_RATE_LIMITED");
}

void Sessions::allowAccountAction(const QString& action, quint64 accountId) {
    allowAttempt(":" + action + ":" + QString::number(accountId), action == "register" ? 20 : 5, "ACCOUNT_RATE_LIMITED");
}

void Sessions::allowAttempt(const QString& key, int limit, const QString& code) {
    QMutexLocker lock(&mutex_);
    const qint64 now = now_();
    for (auto it = attempts_.begin(); it != attempts_.end();) {
        if (it->until <= now) it = attempts_.erase(it); else ++it;
    }
    if (!attempts_.contains(key) && attempts_.size() >= 1024) {
        throw AuthError(code, "please retry later");
    }
    auto& entry = attempts_[key];
    if (entry.until == 0) entry.until = now + 60000;
    if (entry.count >= limit) throw AuthError(code, "please retry later");
    ++entry.count;
}

void Sessions::loginSucceeded(const QString& username) { QMutexLocker lock(&mutex_); attempts_.remove(username); }

}  // namespace gamenotify::auth
