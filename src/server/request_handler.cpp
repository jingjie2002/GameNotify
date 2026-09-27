#include "server/request_handler.h"

#include "business/notice_input.h"
#include "business/repository.h"
#include "db/connection.h"

#include <QJsonArray>
#include <QRegularExpression>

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

}  // namespace

QJsonObject handleRequest(const QJsonObject& request) {
    const QString requestId = request.value(QStringLiteral("request_id")).toString();
    static const QRegularExpression uuidPattern(
        QStringLiteral("^[0-9a-fA-F]{8}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{12}$"));
    if (!uuidPattern.match(requestId).hasMatch()) {
        return failure(requestId, QStringLiteral("INVALID_REQUEST"),
                       QStringLiteral("request_id must be a UUID"));
    }
    if (!request.value(QStringLiteral("op")).isString() ||
        !request.value(QStringLiteral("data")).isObject()) {
        return failure(requestId, QStringLiteral("INVALID_REQUEST"),
                       QStringLiteral("op and data object are required"));
    }

    const QString op = request.value(QStringLiteral("op")).toString();
    const QJsonObject data = request.value(QStringLiteral("data")).toObject();
    if (op != QStringLiteral("create_notice") && op != QStringLiteral("get_notice") &&
        op != QStringLiteral("cancel_notice") && op != QStringLiteral("list_inbox")) {
        return failure(requestId, QStringLiteral("UNKNOWN_OP"), QStringLiteral("unknown operation"));
    }

    try {
        // A connection is created, used, and destroyed on this worker thread only.
        if (op == QStringLiteral("create_notice")) {
            if (data.contains(QStringLiteral("request_id"))) {
                throw business::InputError("request_id belongs in the request envelope");
            }
            QJsonObject input = data;
            input.insert(QStringLiteral("request_id"), requestId);
            const auto parsed = business::parseCreateNotice(input);
            db::Connection connection;
            business::Repository repository(connection);
            return success(requestId, repository.create(parsed));
        }
        if (op == QStringLiteral("get_notice") || op == QStringLiteral("cancel_notice")) {
            const quint64 id = positiveId(data.value(QStringLiteral("notice_id")), "notice_id");
            db::Connection connection;
            business::Repository repository(connection);
            return success(requestId, op == QStringLiteral("get_notice")
                                          ? repository.get(id) : repository.cancel(id));
        }
        const quint64 playerId = positiveId(data.value(QStringLiteral("player_id")), "player_id");
        int limit = 100;
        if (data.contains(QStringLiteral("limit"))) {
            const QJsonValue value = data.value(QStringLiteral("limit"));
            if (!value.isDouble() || value.toDouble() != static_cast<double>(value.toInt()) ||
                value.toInt() < 1 || value.toInt() > 100) {
                throw business::InputError("limit must be an integer from 1 to 100");
            }
            limit = value.toInt();
        }
        db::Connection connection;
        business::Repository repository(connection);
        return success(requestId, {{QStringLiteral("messages"), repository.inbox(playerId, limit)}});
    } catch (const business::BusinessError& error) {
        return failure(requestId,
                       QString::fromUtf8(error.code().data(), static_cast<int>(error.code().size())),
                       QString::fromUtf8(error.what()));
    } catch (const business::InputError& error) {
        return failure(requestId, QStringLiteral("INVALID_INPUT"), QString::fromUtf8(error.what()));
    } catch (const db::DbError&) {
        return failure(requestId, QStringLiteral("DATABASE_ERROR"),
                       QStringLiteral("database operation failed"));
    } catch (const std::exception&) {
        return failure(requestId, QStringLiteral("INTERNAL_ERROR"),
                       QStringLiteral("request failed"));
    }
}

}  // namespace gamenotify::server
