#pragma once

#include "auth/sessions.h"
#include "db/connection.h"

namespace gamenotify::auth {

class Accounts {
public:
    explicit Accounts(db::Connection& connection) : connection_(connection) {}
    Principal authenticate(const QString& username, const QString& password);
    QByteArray creationRecoveryKey(const Principal& principal);
    void validate(const Principal& principal);
    QJsonObject create(const QString& username, const QString& displayName, const QString& role,
                       std::optional<quint64> playerId, const QString& password);
    void resetPassword(const QString& username, const QString& password);
    bool adminInitialized();
    QJsonObject registerPlayer(const QString& username, const QString& displayName, const QString& password);
    void changePassword(const Principal& principal, const QString& oldPassword, const QString& newPassword);
    void changeUsername(const Principal& principal, const QString& currentPassword, const QString& newUsername);
    void setEnabled(const QString& username, bool enabled);
    static bool validUsername(const QString& username);
private:
    QJsonObject insert(const QString& username, const QString& displayName, const QString& role,
                       std::optional<quint64> playerId, const QString& passwordHash);
    db::Connection& connection_;
};

}  // namespace gamenotify::auth
