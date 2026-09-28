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

}  // namespace

QJsonObject handleRequest(const QJsonObject& request, const QJsonObject& schedulerStats) {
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
        op != QStringLiteral("cancel_notice") && op != QStringLiteral("list_inbox") &&
        op != QStringLiteral("list_notices") && op != QStringLiteral("run_due") &&
        op != QStringLiteral("scheduler_stats")) {
        return failure(requestId, QStringLiteral("UNKNOWN_OP"), QStringLiteral("unknown operation"));
    }

    try {
        if (op == QStringLiteral("scheduler_stats")) return success(requestId, schedulerStats);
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
        if (op == QStringLiteral("list_notices")) {
            const int limit = pageLimit(data, 50);
            const auto cursor = beforeId(data);
            db::Connection connection;
            business::Repository repository(connection);
            return success(requestId, repository.listNotices(limit, cursor));
        }
        if (op == QStringLiteral("run_due")) {
            const int limit = pageLimit(data, 50);
            db::Connection connection;
            business::Repository repository(connection);
            return success(requestId, repository.runDue(limit));
        }
        const quint64 playerId = positiveId(data.value(QStringLiteral("player_id")), "player_id");
        const int limit = pageLimit(data, 100);
        const auto cursor = beforeId(data);
        db::Connection connection;
        business::Repository repository(connection);
        return success(requestId, repository.inboxPage(playerId, limit, cursor));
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
