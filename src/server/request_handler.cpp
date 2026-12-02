#include "server/request_handler.h"

#include "business/notice_input.h"
#include "business/repository.h"
#include "db/connection.h"
#include "auth/accounts.h"
#include "auth/password.h"
#include "protocol/frame.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSet>

namespace gamenotify::server {
namespace {

QJsonObject failure(const QString& requestId, const QString& code, const QString& message) {
    return {{QStringLiteral("request_id"), requestId}, {QStringLiteral("ok"), false},
            {QStringLiteral("code"), code}, {QStringLiteral("message"), message}};
}

QJsonObject success(const QString& requestId, const QJsonObject& data) {
    return {{QStringLiteral("request_id"), requestId}, {QStringLiteral("ok"), true},
            {QStringLiteral("code"), QStringLiteral("OK")}, {QStringLiteral("data"), data}};
}

quint64 positiveId(const QJsonValue& value, const char* field) {
    if (!value.isString() ||
        !QRegularExpression(QStringLiteral("^[1-9][0-9]*$")).match(value.toString()).hasMatch()) {
        throw business::InputError(std::string(field) + " must be a positive decimal string");
    }
    bool ok = false;
    const quint64 id = value.toString().toULongLong(&ok);
    if (!ok || id == 0) throw business::InputError(std::string(field) + " is out of range");
    return id;
}

int pageLimit(const QJsonObject& data, int fallback) {
    if (!data.contains(QStringLiteral("limit"))) return fallback;
    const QJsonValue value = data.value(QStringLiteral("limit"));
    if (!value.isDouble() || value.toDouble() != static_cast<double>(value.toInt()) ||
        value.toInt() < 1 || value.toInt() > 100) {
        throw business::InputError("limit must be an integer from 1 to 100");
    }
    return value.toInt();
}

std::optional<quint64> beforeId(const QJsonObject& data) {
    if (!data.contains(QStringLiteral("before_id"))) return std::nullopt;
    return positiveId(data.value(QStringLiteral("before_id")), "before_id");
}

QString searchQuery(const QJsonObject& data) {
    if (!data.contains("query")) return {};
    if (!data.value("query").isString() || data.value("query").toString().toUcs4().size() > 120) {
        throw business::InputError("query must be a string of at most 120 characters");
    }
    return data.value("query").toString().trimmed();
}

bool optionFlag(const QJsonObject& data, const char* name) {
    const auto value = data.value(name);
    if (!value.isUndefined() && !value.isBool()) throw business::InputError(std::string(name) + " must be a boolean");
    return value.toBool();
}

QJsonObject fitPage(QJsonObject page, const char* key) {
    // Leave room for the cursor and response envelope, including escaped text.
    int available = protocol::kMaxPayloadBytes - 8192;
    QJsonArray prefix;
    const auto rows = page.value(key).toArray();
    for (const auto& row : rows) {
        const int bytes = QJsonDocument(row.toObject()).toJson(QJsonDocument::Compact).size() + 1;
        if (bytes > available) {
            if (prefix.isEmpty()) throw business::BusinessError("RESPONSE_TOO_LARGE", "one result exceeds the response limit");
            page.insert(key, prefix);
            page.insert("has_more", true);
            page.insert("next_before_id", prefix.last().toObject().value("id"));
            return page;
        }
        available -= bytes;
        prefix.append(row);
    }
    return page;
}

void fields(const QJsonObject& data, const QSet<QString>& allowed) {
    for (auto it = data.begin(); it != data.end(); ++it)
        if (!allowed.contains(it.key())) throw business::InputError("unexpected account field");
}

QString passwordField(const QJsonObject& data, const QString& field, bool fresh) {
    if (!data.value(field).isString() || data.value(field).toString().isEmpty() || data.value(field).toString().toUtf8().size() > 1024)
        throw business::InputError("invalid password field");
    const QString value = data.value(field).toString();
    if (fresh) auth::validateNewPassword(value);
    return value;
}

}  // namespace

bool validEnvelope(const QJsonObject& request) {
    static const QRegularExpression uuidPattern(
        QStringLiteral("^[0-9a-fA-F]{8}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{12}$"));
    return uuidPattern.match(request.value("request_id").toString()).hasMatch() &&
           request.value("op").isString() && request.value("data").isObject();
}

QJsonObject handleRequest(const QJsonObject& request, const QJsonObject& schedulerStats,
                         auth::Sessions& sessions, quint64 connectionId, quint64 generation) {
    const QString requestId = request.value("request_id").toString().left(36);
    if (!validEnvelope(request)) {
        return failure(requestId, QStringLiteral("INVALID_REQUEST"),
                       QStringLiteral("UUID request_id, op and data object are required"));
    }

    const QString op = request.value(QStringLiteral("op")).toString();
    const QJsonObject data = request.value(QStringLiteral("data")).toObject();
    static const QSet<QString> known{"hello", "login", "logout", "whoami", "health", "create_notice", "get_creation_result",
        "get_notice", "cancel_notice", "list_inbox", "list_my_inbox", "get_message", "list_notices",
        "list_players", "notice_stats", "run_due", "scheduler_stats", "register_player", "change_password", "change_username"};
    if (!known.contains(op)) {
        return failure(requestId, QStringLiteral("UNKNOWN_OP"), QStringLiteral("unknown operation"));
    }

    try {
        if (op == "hello") {
            QJsonObject hello{{"server", "GameNotify"}, {"protocol_version", 2}, {"authentication_required", true}, {"account_flows", true}, {"account_management_version", 2}, {"password_min_length", auth::kMinimumPasswordCharacters}};
            const QString instance=qEnvironmentVariable("GAMENOTIFY_INSTANCE_ID");
            if(!instance.isEmpty())hello.insert("instance_id",instance);
            return success(requestId,hello);
        }
        if (op == "logout") {
            sessions.logout(connectionId, generation, request.value("session_token").toString());
            return success(requestId, {{"logged_out", true}});
        }
        if (op == "register_player") {
            // Role and player binding are always assigned by the server.
            fields(data, {"username", "display_name", "password"});
            if (!data.value("username").isString() || !data.value("display_name").isString())
                throw business::InputError("username and display name are required");
            const QString username = data.value("username").toString().trimmed().toLower();
            const QString displayName = data.value("display_name").toString().trimmed();
            if (!auth::Accounts::validUsername(username) || displayName.isEmpty() || displayName.toUcs4().size() > 80)
                throw business::InputError("invalid username or display name");
            const QString password = passwordField(data, "password", true);
            sessions.allowAccountAction("register");
            db::Connection connection;
            return success(requestId, {{"account", auth::Accounts(connection).registerPlayer(username, displayName, password)}});
        }
        if (op == "login") {
            const QString username = data.value("username").toString().trimmed().toLower();
            if (!data.value("username").isString() || !data.value("password").isString() ||
                !auth::Accounts::validUsername(username) || data.value("password").toString().isEmpty() ||
                data.value("password").toString().toUtf8().size() > 1024) {
                throw auth::AuthError("AUTH_FAILED", "account or password is incorrect");
            }
            sessions.allowLogin(username);
            db::Connection connection;
            const auto principal = auth::Accounts(connection).authenticate(username, data.value("password").toString());
            if (data.contains("expected_role") && data.value("expected_role").toString() != principal.role) {
                throw auth::AuthError("ROLE_MISMATCH", "use the matching login entry for this account");
            }
            const auto recoveryKey = principal.role == "admin"
                ? auth::Accounts(connection).creationRecoveryKey(principal) : QByteArray{};
            auto result = sessions.activate(connectionId, generation, principal);
            if (!recoveryKey.isEmpty()) result.insert("creation_recovery_key", QString::fromLatin1(recoveryKey.toHex()));
            sessions.loginSucceeded(username);
            return success(requestId, result);
        }
        const QString token = request.value("session_token").toString();
        const auto principal = sessions.authorize(connectionId, generation, token);
        static const QSet<QString> adminOps{"create_notice", "get_creation_result", "get_notice", "cancel_notice", "list_notices",
            "list_players", "notice_stats", "run_due", "scheduler_stats", "change_username"};
        if (adminOps.contains(op) && principal.role != "admin") {
            throw auth::AuthError("FORBIDDEN", "administrator permission is required");
        }
        db::Connection connection;
        auth::Accounts(connection).validate(principal);
        // Recheck after the database wait: logout/account switching may have invalidated this queued request.
        sessions.authorize(connectionId, generation, token);
        if (op == "change_password") {
            fields(data, {"old_password", "new_password"});
            const QString oldPassword = passwordField(data, "old_password", false);
            const QString newPassword = passwordField(data, "new_password", true);
            sessions.allowAccountAction("change", principal.id);
            auth::Accounts(connection).changePassword(principal, oldPassword, newPassword);
            return success(requestId, {{"password_changed", true}, {"login_required", true}});
        }
        if (op == "change_username") {
            fields(data, {"current_password", "new_username"});
            if (!data.value("new_username").isString()) throw business::InputError("new username is required");
            const QString newUsername = data.value("new_username").toString().trimmed().toLower();
            if (!auth::Accounts::validUsername(newUsername)) throw business::InputError("invalid username");
            const QString currentPassword = passwordField(data, "current_password", false);
            sessions.allowAccountAction("change", principal.id);
            auth::Accounts(connection).changeUsername(principal, currentPassword, newUsername);
            return success(requestId, {{"username_changed", true}, {"login_required", true}});
        }
        if (op == "whoami") return success(requestId, {{"account", principal.json()}});
        if (op == "health") {
            if (principal.role != "admin") return success(requestId, {{"messages_available", true}, {"account", principal.json()}});
            QJsonObject status{{"server_available", true}, {"database_available", true}, {"scheduler", schedulerStats}};
            if (optionFlag(data, "include_backlog")) status.insert("due_backlog", business::Repository(connection).dueBacklog());
            return success(requestId, status);
        }
        if (op == "scheduler_stats") return success(requestId, schedulerStats);
        business::Repository repository(connection);
        if (op == "notice_stats") return success(requestId, repository.noticeStats());
        if (op == "list_players") return success(requestId, repository.playerPage(pageLimit(data, 50), beforeId(data), searchQuery(data)));
        if (op == "get_message") return success(requestId, repository.message(
            positiveId(data.value("message_id"), "message_id"), principal.role == "admin" ? std::nullopt : principal.playerId));
        // A connection is created, used, and destroyed on this worker thread only.
        if (op == QStringLiteral("create_notice")) {
            if (data.contains(QStringLiteral("request_id"))) {
                throw business::InputError("request_id belongs in the request envelope");
            }
            QJsonObject input = data;
            input.insert(QStringLiteral("request_id"), requestId);
            const auto parsed = business::parseCreateNotice(input);
            return success(requestId, repository.create(parsed, principal.creationOwner));
        }
        if (op == "get_creation_result") {
            fields(data, {"creation_request_id"});
            const auto id = business::canonicalRequestId(data.value("creation_request_id").toString());
            return success(requestId, repository.creationResult(id, principal.creationOwner));
        }
        if (op == QStringLiteral("get_notice") || op == QStringLiteral("cancel_notice")) {
            const quint64 id = positiveId(data.value(QStringLiteral("notice_id")), "notice_id");
            return success(requestId, op == QStringLiteral("get_notice")
                                          ? repository.get(id, true) : repository.cancel(id));
        }
        if (op == QStringLiteral("list_notices")) {
            const int limit = pageLimit(data, 50);
            const auto cursor = beforeId(data);
            QString status;
            if (data.contains("status")) {
                status = data.value("status").toString();
                static const QSet<QString> statuses{"scheduled", "executing", "succeeded", "failed", "canceled"};
                if (!data.value("status").isString() || !statuses.contains(status)) throw business::InputError("invalid status filter");
            }
            auto page = repository.listNotices(limit, cursor, searchQuery(data), status, optionFlag(data, "summary_only"));
            return success(requestId, fitPage(std::move(page), "notices"));
        }
        if (op == QStringLiteral("run_due")) {
            const int limit = pageLimit(data, 50);
            return success(requestId, repository.runDue(limit));
        }
        quint64 playerId = 0;
        if (principal.role == "admin") {
            if (op == "list_my_inbox") throw auth::AuthError("FORBIDDEN", "this account has no player inbox");
            playerId = positiveId(data.value("player_id"), "player_id");
        } else {
            playerId = principal.playerId.value();
            if (data.contains("player_id") && positiveId(data.value("player_id"), "player_id") != playerId) {
                throw auth::AuthError("FORBIDDEN", "only your own inbox is available");
            }
        }
        const int limit = pageLimit(data, 100);
        const auto cursor = beforeId(data);
        QJsonObject result = repository.inboxPage(playerId, limit, cursor, searchQuery(data), optionFlag(data, "preview_only"));
        if (principal.role != "admin") {
            QJsonArray messages;
            for (const auto& value : result.value("messages").toArray()) {
                auto message = value.toObject();
                message.remove("notice_id");
                messages.append(message);
            }
            result.insert("messages", messages);
        }
        return success(requestId, fitPage(std::move(result), "messages"));
    } catch (const auth::AuthError& error) {
        return failure(requestId, error.code(), QString::fromUtf8(error.what()));
    } catch (const business::BusinessError& error) {
        return failure(requestId,
                       QString::fromUtf8(error.code().data(), static_cast<int>(error.code().size())),
                       QString::fromUtf8(error.what()));
    } catch (const business::InputError& error) {
        return failure(requestId, QStringLiteral("INVALID_INPUT"), QString::fromUtf8(error.what()));
    } catch (const db::DbError&) {
        return failure(requestId, QStringLiteral("DATABASE_ERROR"),
                       QStringLiteral("database operation failed"));
    } catch (const std::invalid_argument&) {
        return failure(requestId, QStringLiteral("INVALID_INPUT"), QStringLiteral("invalid account fields or password length"));
    } catch (const std::exception&) {
        return failure(requestId, QStringLiteral("INTERNAL_ERROR"),
                       QStringLiteral("request failed"));
    }
}

}  // namespace gamenotify::server
