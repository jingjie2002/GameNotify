#include "auth/accounts.h"
#include "auth/password.h"

#include <QCryptographicHash>
#include <QMessageAuthenticationCode>
#include <QRegularExpression>
#include <limits>

namespace gamenotify::auth {
namespace {

Principal principal(const db::Row& row) {
    Principal p;
    p.id = row.at(0).toULongLong();
    p.username = row.at(1);
    p.displayName = row.at(2);
    p.role = row.at(3);
    if (!row.at(4).isEmpty()) p.playerId = row.at(4).toULongLong();
    p.authVersion = row.at(5).toULongLong();
    if (p.role == "admin") {
        const auto identity = QByteArray::number(p.id) + ':' + row.at(8).toLatin1();
        p.creationOwner = QCryptographicHash::hash(identity, QCryptographicHash::Sha256).toHex();
    }
    return p;
}
const QByteArray select =
    "SELECT id,username,display_name,role,COALESCE(player_id,''),auth_version,enabled,password_hash,"
    "DATE_FORMAT(created_at,'%Y-%m-%dT%H:%i:%s.%f') FROM app_accounts ";

// Database-scoped lock coordinates all account creation, including the recovery CLI.
// It needs no schema privileges and also protects server-assigned player IDs.
class CreationLock {
public:
    explicit CreationLock(db::Connection& connection) : connection_(connection) {
        name_ = connection_.query("SELECT CONCAT('gamenotify-accounts-',LEFT(SHA2(DATABASE(),256),32))").at(0).at(0);
        const auto result = connection_.query("SELECT GET_LOCK(" + connection_.quote(name_) + ",3)");
        if (result.isEmpty() || result.at(0).at(0) != "1")
            throw AuthError("SERVER_BUSY", "account creation is busy; please retry");
    }
    ~CreationLock() {
        try { connection_.query("SELECT RELEASE_LOCK(" + connection_.quote(name_) + ")"); } catch (...) {}
    }
private:
    db::Connection& connection_;
    QString name_;
};

void validateFields(const QString& username, const QString& displayName) {
    if (!Accounts::validUsername(username) || displayName.trimmed().isEmpty() || displayName.toUcs4().size() > 80)
        throw AuthError("INVALID_INPUT", "username or display name is invalid");
}

}  // namespace

bool Accounts::validUsername(const QString& username) {
    static const QRegularExpression pattern(QStringLiteral("^[a-z][a-z0-9_]{2,31}$"));
    return pattern.match(username).hasMatch();
}

Principal Accounts::authenticate(const QString& username, const QString& password) {
    const db::Rows rows = connection_.query(select + "WHERE username=" + connection_.quote(username));
    // Unknown and disabled accounts perform the same expensive password check.
    const QString hash = rows.isEmpty() ? QStringLiteral("pbkdf2-sha256$600000$00000000000000000000000000000000$0000000000000000000000000000000000000000000000000000000000000000") : rows.at(0).at(7);
    const bool matches = verifyPassword(password, hash);
    if (rows.isEmpty() || !matches || rows.at(0).at(6) != QStringLiteral("1")) {
        throw AuthError("AUTH_FAILED", "account or password is incorrect");
    }
    return principal(rows.at(0));
}

QByteArray Accounts::creationRecoveryKey(const Principal& p) {
    const auto rows = connection_.query("SELECT HEX(secret),@@server_uuid,DATABASE() FROM creation_recovery_key WHERE id=1");
    if (rows.isEmpty()) throw db::DbError(0, "missing creation recovery key");
    const auto& row = rows.first();
    const auto key = QByteArray::fromHex(row.at(0).toLatin1());
    const auto scope = row.at(1).toUtf8() + '\n' + row.at(2).toUtf8() + '\n' + p.creationOwner;
    return QMessageAuthenticationCode::hash(scope, key, QCryptographicHash::Sha256);
}

void Accounts::validate(const Principal& p) {
    const db::Rows rows = connection_.query(select + "WHERE id=" + QByteArray::number(p.id));
    if (rows.isEmpty() || rows.at(0).at(6) != QStringLiteral("1")) {
        throw AuthError("AUTH_INVALID", "account session is no longer valid");
    }
    const auto current = principal(rows.at(0));
    if (current.authVersion != p.authVersion || current.role != p.role || current.playerId != p.playerId ||
        current.creationOwner != p.creationOwner) {
        throw AuthError("AUTH_INVALID", "account session is no longer valid");
    }
}

QJsonObject Accounts::create(const QString& username, const QString& displayName,
                            const QString& role, std::optional<quint64> playerId, const QString& password) {
    validateFields(username, displayName);
    if ((role != "admin" && role != "player") || (role == "player") != playerId.has_value() ||
        (playerId && *playerId == 0)) throw std::invalid_argument("invalid account fields");
    if (role == "player" && username == "admin") throw AuthError("USERNAME_RESERVED", "admin is reserved for the default administrator");
    const QString hash = hashPassword(password);
    CreationLock lock(connection_);
    return insert(username, displayName, role, playerId, hash);
}

QJsonObject Accounts::insert(const QString& username, const QString& displayName,
                            const QString& role, std::optional<quint64> playerId, const QString& hash) {
    try {
        connection_.execute("INSERT INTO app_accounts(username,display_name,role,player_id,password_hash) VALUES (" +
            connection_.quote(username) + "," + connection_.quote(displayName.trimmed()) + "," + connection_.quote(role) + "," +
            (playerId ? QByteArray::number(*playerId) : QByteArray("NULL")) + "," + connection_.quote(hash) + ")");
    } catch (const db::DbError& error) {
        if (error.code() == 1062) throw AuthError("ACCOUNT_EXISTS", "username or player binding already exists");
        if (error.code() == 1452) throw AuthError("UNKNOWN_PLAYER", "bound player does not exist");
        throw;
    }
    return principal(connection_.query(select + "WHERE id=" + QByteArray::number(connection_.insertId())).at(0)).json();
}

bool Accounts::adminInitialized() {
    // Disabled administrators still close setup; disabling must not reopen privilege creation.
    return !connection_.query("SELECT id FROM app_accounts WHERE role='admin' LIMIT 1").isEmpty();
}

QJsonObject Accounts::registerPlayer(const QString& username, const QString& displayName, const QString& password) {
    validateFields(username, displayName);
    if (username == "admin") throw AuthError("USERNAME_RESERVED", "admin is reserved for the default administrator");
    const QString hash = hashPassword(password);
    CreationLock lock(connection_);
    db::Transaction transaction(connection_);
    // Existing seeded players and their inboxes are never claimed by self registration.
    const quint64 maximum = connection_.query("SELECT COALESCE(MAX(id),0) FROM players").at(0).at(0).toULongLong();
    if (maximum == (std::numeric_limits<quint64>::max)()) throw AuthError("SERVER_BUSY", "player IDs are unavailable");
    const quint64 playerId = maximum + 1;
    connection_.execute("INSERT INTO players(id,display_name) VALUES (" + QByteArray::number(playerId) + "," + connection_.quote(displayName.trimmed()) + ")");
    const auto account = insert(username, displayName, "player", playerId, hash);
    transaction.commit();
    return account;
}

void Accounts::changePassword(const Principal& p, const QString& oldPassword, const QString& newPassword) {
    validateNewPassword(newPassword);
    if (oldPassword == newPassword) throw AuthError("PASSWORD_UNCHANGED", "new password must differ from the current password");
    const QString hash = hashPassword(newPassword);
    db::Transaction transaction(connection_);
    const auto rows = connection_.query(select + "WHERE id=" + QByteArray::number(p.id) + " FOR UPDATE");
    if (rows.isEmpty() || rows.at(0).at(6) != "1" || principal(rows.at(0)).authVersion != p.authVersion)
        throw AuthError("AUTH_INVALID", "account session is no longer valid");
    if (!verifyPassword(oldPassword, rows.at(0).at(7)))
        throw AuthError("OLD_PASSWORD_INCORRECT", "current password is incorrect");
    connection_.execute("UPDATE app_accounts SET password_hash=" + connection_.quote(hash) +
        ",auth_version=auth_version+1 WHERE id=" + QByteArray::number(p.id) + " AND enabled=1 AND auth_version=" + QByteArray::number(p.authVersion));
    if (connection_.affectedRows() != 1) throw AuthError("AUTH_INVALID", "account session is no longer valid");
    transaction.commit();
}

void Accounts::resetPassword(const QString& username, const QString& password) {
    if (!validUsername(username)) throw std::invalid_argument("invalid username");
    db::Transaction transaction(connection_);
    const auto rows = connection_.query(select + "WHERE username=" + connection_.quote(username) + " FOR UPDATE");
    if (rows.isEmpty()) throw AuthError("NOT_FOUND", "account not found");
    if (principal(rows.at(0)).role == "admin")
        throw AuthError("FORBIDDEN", "administrator credentials must be changed after application login");
    connection_.execute("UPDATE app_accounts SET password_hash=" + connection_.quote(hashPassword(password)) +
        ",auth_version=auth_version+1 WHERE username=" + connection_.quote(username));
    if (!connection_.affectedRows()) throw AuthError("NOT_FOUND", "account not found");
    transaction.commit();
}

void Accounts::changeUsername(const Principal& p, const QString& currentPassword, const QString& newUsername) {
    if (p.role != "admin") throw AuthError("FORBIDDEN", "administrator permission is required");
    if (!validUsername(newUsername)) throw AuthError("INVALID_INPUT", "invalid username");
    if (newUsername == p.username) throw AuthError("USERNAME_UNCHANGED", "new username must differ from current username");
    db::Transaction transaction(connection_);
    const auto rows = connection_.query(select + "WHERE id=" + QByteArray::number(p.id) + " FOR UPDATE");
    if (rows.isEmpty() || rows.at(0).at(6) != "1" || principal(rows.at(0)).authVersion != p.authVersion || principal(rows.at(0)).role != "admin")
        throw AuthError("AUTH_INVALID", "account session is no longer valid");
    if (!verifyPassword(currentPassword, rows.at(0).at(7)))
        throw AuthError("OLD_PASSWORD_INCORRECT", "current password is incorrect");
    try {
        connection_.execute("UPDATE app_accounts SET username=" + connection_.quote(newUsername) +
            ",auth_version=auth_version+1 WHERE id=" + QByteArray::number(p.id) + " AND enabled=1 AND auth_version=" + QByteArray::number(p.authVersion));
    } catch (const db::DbError& error) {
        if (error.code() == 1062) throw AuthError("ACCOUNT_EXISTS", "username already exists");
        throw;
    }
    if (connection_.affectedRows() != 1) throw AuthError("AUTH_INVALID", "account session is no longer valid");
    transaction.commit();
}

void Accounts::setEnabled(const QString& username, bool enabled) {
    if (!validUsername(username)) throw std::invalid_argument("invalid username");
    connection_.execute("UPDATE app_accounts SET enabled=" + QByteArray(enabled ? "1" : "0") +
        ",auth_version=auth_version+1 WHERE username=" + connection_.quote(username));
    if (!connection_.affectedRows()) throw AuthError("NOT_FOUND", "account not found");
}

}  // namespace gamenotify::auth
