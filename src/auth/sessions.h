#pragma once

#include <QHash>
#include <QJsonObject>
#include <QMutex>
#include <QString>

#include <functional>
#include <optional>
#include <stdexcept>

namespace gamenotify::auth {

class AuthError : public std::runtime_error {
public:
    AuthError(const QString& code, const char* message) : std::runtime_error(message), code_(code) {}
    const QString& code() const { return code_; }
private:
    QString code_;
};

struct Principal {
    quint64 id = 0;
    QString username;
    QString displayName;
    QString role;
    std::optional<quint64> playerId;
    quint64 authVersion = 0;
    QByteArray creationOwner;
    QJsonObject json() const;
};

// All state is mutex-protected. Socket ownership remains on the network thread.
class Sessions {
public:
    explicit Sessions(qint64 ttlMs = 1800000, std::function<qint64()> now = {});
    void open(quint64 connectionId);
    void close(quint64 connectionId);
    void clear();
    quint64 generation(quint64 connectionId);
    quint64 beginLogin(quint64 connectionId);
    QJsonObject activate(quint64 connectionId, quint64 generation, const Principal& principal);
    Principal authorize(quint64 connectionId, quint64 generation, const QString& token);
    void logout(quint64 connectionId, quint64 generation, const QString& token);
    void allowLogin(const QString& username);
    void allowAccountAction(const QString& action, quint64 accountId = 0);
    void loginSucceeded(const QString& username);
private:
    struct Entry {
        quint64 generation = 0;
        Principal principal;
        QByteArray tokenHash;
        qint64 expires = 0;
    };
    struct Attempts { int count = 0; qint64 until = 0; };
    Principal authorizeLocked(quint64 connectionId, quint64 generation, const QString& token);
    void allowAttempt(const QString& key, int limit, const QString& code);
    QMutex mutex_;
    QHash<quint64, Entry> connections_;
    QHash<QString, Attempts> attempts_;
    qint64 ttlMs_;
    std::function<qint64()> now_;
};

}  // namespace gamenotify::auth
