#include "business/repository.h"

#include <QJsonValue>

#include <algorithm>

namespace gamenotify::business {

namespace {

QByteArray number(quint64 value) { return QByteArray::number(value); }

quint64 uintAt(const db::Row& row, int index) {
    bool ok = false;
    const quint64 value = row.at(index).toULongLong(&ok);
    if (!ok) throw std::runtime_error("unexpected numeric database value");
    return value;
}

int intAt(const db::Row& row, int index) {
    bool ok = false;
    const int value = row.at(index).toInt(&ok);
    if (!ok) throw std::runtime_error("unexpected integer database value");
    return value;
}

QJsonObject noticeJson(const db::Row& row) {
    return {
        {QStringLiteral("id"), row.at(0)},
        {QStringLiteral("request_id"), row.at(1)},
        {QStringLiteral("title"), row.at(2)},
        {QStringLiteral("body"), row.at(3)},
        {QStringLiteral("execute_at_utc"), row.at(4)},
        {QStringLiteral("status"), row.at(5)},
        {QStringLiteral("attempts"), intAt(row, 6)},
        {QStringLiteral("execution_version"), row.at(7)},
        {QStringLiteral("target_count"), intAt(row, 8)},
        {QStringLiteral("created_at_utc"), row.at(9)},
        {QStringLiteral("last_error"), row.at(10)}
    };
}

QByteArray noticeSelect(bool summaryOnly = false) {
    return QByteArray("SELECT n.id,n.request_id,n.title,") + (summaryOnly ? "NULL," : "n.body,") +
        "DATE_FORMAT(n.execute_at,'%Y-%m-%dT%H:%i:%s.%fZ'),n.status,n.attempts,n.execution_version,"
        "(SELECT COUNT(*) FROM notice_targets t WHERE t.notice_id=n.id),"
        "DATE_FORMAT(n.created_at,'%Y-%m-%dT%H:%i:%s.%fZ'),COALESCE(n.last_error,'') FROM notices n ";
}

}  // namespace

void Repository::addEvent(quint64 noticeId, const QByteArray& type, quint64 version,
                          const QString& detail) {
    connection_.execute("INSERT INTO notice_events (notice_id,event_type,execution_version,detail) VALUES (" +
        number(noticeId) + "," + connection_.quote(QString::fromLatin1(type)) + "," + number(version) +
        "," + (detail.isEmpty() ? QByteArray("NULL") : connection_.quote(detail)) + ")");
}

QJsonObject Repository::create(const CreateNoticeInput& input, const QByteArray& owner) {
    bool duplicateRequest = false;
    quint64 createdId = 0;
    {
        db::Transaction transaction(connection_);
        const QByteArray insert = "INSERT INTO notices "
            "(request_id,request_hash,title,body,execute_at,status) VALUES (" +
            connection_.quote(input.requestId) + "," +
            connection_.quote(QString::fromLatin1(input.requestHashHex)) + "," +
            connection_.quote(input.title) + "," + connection_.quote(input.body) + "," +
            connection_.quote(mysqlUtc(input.executeAtUtc)) + ",'scheduled')";
        try {
            connection_.execute(insert);
        } catch (const db::DbError& error) {
            if (error.code() != 1062) throw;
            duplicateRequest = true;
        }
        if (!duplicateRequest) {
            createdId = connection_.insertId();
            try {
                for (quint64 playerId : input.playerIds) {
                    connection_.execute("INSERT INTO notice_targets (notice_id,player_id) VALUES (" +
                                        number(createdId) + "," + number(playerId) + ")");
                }
            } catch (const db::DbError& error) {
                if (error.code() == 1452 || error.code() == 1216) {
                    throw BusinessError("UNKNOWN_PLAYER", "one or more target players do not exist");
                }
                throw;
            }
            addEvent(createdId, "created", 0);
            if (!owner.isEmpty()) {
                connection_.execute("INSERT INTO notice_creation_receipts(notice_id,owner_tag) VALUES (" +
                    number(createdId) + "," + connection_.quote(QString::fromLatin1(owner)) + ")");
            }
            transaction.commit();
        }
    }

    if (duplicateRequest) {
        const QByteArray sql = owner.isEmpty()
            ? QByteArray("SELECT id,request_hash,'' FROM notices WHERE request_id=")
            : QByteArray("SELECT n.id,n.request_hash,COALESCE(r.owner_tag,'') FROM notices n "
                         "LEFT JOIN notice_creation_receipts r ON r.notice_id=n.id WHERE n.request_id=");
        const auto rows = connection_.query(sql + connection_.quote(input.requestId));
        if (rows.size() != 1) throw std::runtime_error("duplicate request was not found after rollback");
        if (!rows.at(0).at(2).isEmpty() && rows.at(0).at(2).toLatin1() != owner) {
            throw BusinessError("REQUEST_CONFLICT", "request_id belongs to another creation");
        }
        if (rows.at(0).at(1).toLatin1() != input.requestHashHex) {
            throw BusinessError("REQUEST_CONFLICT", "request_id was previously used with different content");
        }
        createdId = uintAt(rows.at(0), 0);
    }
    QJsonObject result = get(createdId);
    result.insert(QStringLiteral("duplicate_request"), duplicateRequest);
    return result;
}

QJsonObject Repository::creationResult(const QString& requestId, const QByteArray& owner) {
    const auto rows = connection_.query(
        "SELECT n.id FROM notices n JOIN notice_creation_receipts r ON n.id=r.notice_id WHERE n.request_id=" +
        connection_.quote(requestId) + " AND r.owner_tag=" + connection_.quote(QString::fromLatin1(owner)));
    if (rows.isEmpty()) throw BusinessError("NOT_FOUND", "no creation receipt for this account");
    return {{"notice_id", rows.first().at(0)}};
}

QJsonObject Repository::get(quint64 noticeId, bool includeDetail) {
    const db::Rows rows = connection_.query(
        noticeSelect() + "WHERE n.id=" + number(noticeId));
    if (rows.isEmpty()) throw BusinessError("NOT_FOUND", "notice not found");
    QJsonObject result = noticeJson(rows.at(0));
    if (includeDetail) {
        QJsonArray targets;
        for (const auto& row : connection_.query(
            "SELECT p.id,p.display_name FROM notice_targets t JOIN players p ON p.id=t.player_id WHERE t.notice_id=" +
            number(noticeId) + " ORDER BY p.id")) {
            targets.append(QJsonObject{{"id", row.at(0)}, {"display_name", row.at(1)}});
        }
        QJsonArray events;
        for (const auto& row : connection_.query(
            "SELECT id,event_type,execution_version,COALESCE(detail,''),DATE_FORMAT(created_at,'%Y-%m-%dT%H:%i:%s.%fZ') "
            "FROM notice_events WHERE notice_id=" + number(noticeId) + " ORDER BY id LIMIT 100")) {
            events.append(QJsonObject{{"id", row.at(0)}, {"event_type", row.at(1)}, {"execution_version", row.at(2)},
                                     {"detail", row.at(3)}, {"created_at_utc", row.at(4)}});
        }
        result.insert("players", targets);
        result.insert("events", events);
    }
    return result;
}

QJsonObject Repository::listNotices(int limit, std::optional<quint64> beforeId,
                                   const QString& query, const QString& status, bool summaryOnly) {
    if (limit < 1 || limit > 100) throw BusinessError("INVALID_LIMIT", "notice limit must be 1..100");
    QByteArray sql = noticeSelect(summaryOnly);
    sql += "WHERE 1=1 ";
    if (beforeId) sql += "AND n.id<" + number(*beforeId) + ' ';
    if (!query.isEmpty()) sql += "AND LOCATE(" + connection_.quote(query) + ",n.title)>0 ";
    if (!status.isEmpty()) sql += "AND n.status=" + connection_.quote(status) + ' ';
    sql += "ORDER BY n.id DESC LIMIT " + QByteArray::number(limit + 1);
    const db::Rows rows = connection_.query(sql);
    QJsonArray notices;
    const int count = rows.size() < limit ? rows.size() : limit;
    for (int index = 0; index < count; ++index) {
        auto notice = noticeJson(rows.at(index));
        if (summaryOnly) notice.remove("body");
        notices.append(notice);
    }
    const bool hasMore = rows.size() > limit;
    return {{QStringLiteral("notices"), notices}, {QStringLiteral("has_more"), hasMore},
            {QStringLiteral("next_before_id"), hasMore
                ? QJsonValue(rows.at(limit - 1).at(0)) : QJsonValue(QJsonValue::Null)}};
}

QJsonObject Repository::cancel(quint64 noticeId) {
    {
        db::Transaction transaction(connection_);
        const db::Rows rows = connection_.query(
            "SELECT status,execution_version FROM notices WHERE id=" + number(noticeId) + " FOR UPDATE");
        if (rows.isEmpty()) throw BusinessError("NOT_FOUND", "notice not found");
        const QString status = rows.at(0).at(0);
        if (status != QStringLiteral("scheduled")) {
            throw BusinessError(status == QStringLiteral("executing") ? "ALREADY_EXECUTING" : "NOT_CANCELABLE",
                                "notice is no longer scheduled");
        }
        const quint64 version = uintAt(rows.at(0), 1);
        connection_.execute("UPDATE notices SET status='canceled',lease_until=NULL WHERE id=" + number(noticeId));
        addEvent(noticeId, "canceled", version);
        transaction.commit();
    }
    return get(noticeId);
}

QJsonArray Repository::inbox(quint64 playerId, int limit) {
    return inboxPage(playerId, limit).value(QStringLiteral("messages")).toArray();
}

QJsonObject Repository::inboxPage(quint64 playerId, int limit,
                                  std::optional<quint64> beforeId, const QString& query, bool previewOnly) {
    if (limit < 1 || limit > 100) throw BusinessError("INVALID_LIMIT", "inbox limit must be 1..100");
    QByteArray sql = QByteArray("SELECT id,notice_id,title,") + (previewOnly ? "LEFT(body,160)," : "body,") +
        "DATE_FORMAT(created_at,'%Y-%m-%dT%H:%i:%s.%fZ') "
        "FROM inbox_messages WHERE player_id=" + number(playerId);
    if (beforeId) sql += " AND id<" + number(*beforeId);
    if (!query.isEmpty()) sql += " AND LOCATE(" + connection_.quote(query) + ",title)>0";
    sql += " ORDER BY id DESC LIMIT " + QByteArray::number(limit + 1);
    const db::Rows rows = connection_.query(sql);
    QJsonArray result;
    const int count = rows.size() < limit ? rows.size() : limit;
    for (int index = 0; index < count; ++index) {
        const db::Row& row = rows.at(index);
        result.append(QJsonObject{
            {QStringLiteral("id"), row.at(0)},
            {QStringLiteral("notice_id"), row.at(1)},
            {QStringLiteral("title"), row.at(2)},
            {QStringLiteral("body"), row.at(3)},
            {QStringLiteral("created_at_utc"), row.at(4)}
        });
    }
    const bool hasMore = rows.size() > limit;
    return {{QStringLiteral("messages"), result}, {QStringLiteral("has_more"), hasMore},
            {QStringLiteral("next_before_id"), hasMore
                ? QJsonValue(rows.at(limit - 1).at(0)) : QJsonValue(QJsonValue::Null)}};
}

QJsonObject Repository::noticeStats() {
    QJsonObject result{{"all", 0}, {"scheduled", 0}, {"executing", 0}, {"succeeded", 0}, {"failed", 0}, {"canceled", 0}};
    double total = 0;
    for (const auto& row : connection_.query("SELECT status,COUNT(*) FROM notices GROUP BY status")) {
        const double count = row.at(1).toDouble();
        result.insert(row.at(0), count);
        total += count;
    }
    result.insert("all", total);
    return result;
}

QJsonObject Repository::dueBacklog() {
    const auto rows = connection_.query(
        "SELECT COUNT(*),COALESCE(TIMESTAMPDIFF(SECOND,MIN(execute_at),UTC_TIMESTAMP(6)),0) "
        "FROM notices WHERE status IN ('scheduled','executing') AND execute_at<=UTC_TIMESTAMP(6)");
    const auto& row = rows.at(0);
    return {{"pending", row.at(0)}, {"oldest_seconds", row.at(1)}};
}

QJsonObject Repository::playerPage(int limit, std::optional<quint64> beforeId, const QString& query) {
    QByteArray sql = "SELECT id,display_name FROM players WHERE 1=1";
    if (beforeId) sql += " AND id<" + number(*beforeId);
    if (!query.isEmpty()) sql += " AND (LOCATE(" + connection_.quote(query) + ",display_name)>0 OR LOCATE(" +
                                connection_.quote(query) + ",CAST(id AS CHAR))>0)";
    sql += " ORDER BY id DESC LIMIT " + QByteArray::number(limit + 1);
    const auto rows = connection_.query(sql);
    QJsonArray players;
    const int count = rows.size() < limit ? rows.size() : limit;
    for (int i = 0; i < count; ++i) {
        players.append(QJsonObject{{"id", rows.at(i).at(0)}, {"display_name", rows.at(i).at(1)}});
    }
    const bool more = rows.size() > limit;
    return {{"players", players}, {"has_more", more}, {"next_before_id", more
        ? QJsonValue(rows.at(limit - 1).at(0)) : QJsonValue(QJsonValue::Null)}};
}

QJsonObject Repository::message(quint64 id, std::optional<quint64> owner) {
    QByteArray sql = "SELECT id,notice_id,player_id,title,body,DATE_FORMAT(created_at,'%Y-%m-%dT%H:%i:%s.%fZ') FROM inbox_messages WHERE id=" + number(id);
    if (owner) sql += " AND player_id=" + number(*owner);
    const auto rows = connection_.query(sql);
    if (rows.isEmpty()) throw BusinessError("NOT_FOUND", "message not found");
    const auto& row = rows.at(0);
    QJsonObject result{{"id", row.at(0)}, {"title", row.at(3)}, {"body", row.at(4)}, {"created_at_utc", row.at(5)}};
    if (!owner) { result.insert("notice_id", row.at(1)); result.insert("player_id", row.at(2)); }
    return result;
}

int Repository::recoverExpired(int limit) {
    const db::Rows candidates = connection_.query(
        "SELECT id FROM notices WHERE status='executing' AND lease_until<=UTC_TIMESTAMP(6) "
        "ORDER BY lease_until,id LIMIT " + QByteArray::number(limit));
    int recovered = 0;
    for (const db::Row& candidate : candidates) {
        const quint64 id = uintAt(candidate, 0);
        db::Transaction transaction(connection_);
        const db::Rows rows = connection_.query(
            "SELECT status,attempts,execution_version,lease_until<=UTC_TIMESTAMP(6) "
            "FROM notices WHERE id=" + number(id) + " FOR UPDATE");
        if (rows.isEmpty() || rows.at(0).at(0) != QStringLiteral("executing") ||
            intAt(rows.at(0), 3) != 1) continue;
        const bool exhausted = intAt(rows.at(0), 1) >= 3;
        const quint64 version = uintAt(rows.at(0), 2);
        connection_.execute("UPDATE notices SET status='" + QByteArray(exhausted ? "failed" : "scheduled") +
            "',lease_until=NULL,last_error='execution lease expired' WHERE id=" + number(id));
        addEvent(id, exhausted ? "failed" : "lease_expired", version, QStringLiteral("execution lease expired"));
        transaction.commit();
        ++recovered;
    }
    return recovered;
}

quint64 Repository::scheduleUpperId() {
    return uintAt(connection_.query("SELECT COALESCE(MAX(id),0) FROM notices").at(0), 0);
}

QVector<Repository::ScheduledNotice> Repository::scheduledPage(quint64 afterId, quint64 upperId,
                                                              int limit) {
    if (limit < 1 || limit > 1000) throw BusinessError("INVALID_LIMIT", "sync limit must be 1..1000");
    const auto rows = connection_.query(
        "SELECT id,TIMESTAMPDIFF(MICROSECOND,'1970-01-01',execute_at) DIV 1000 FROM notices "
        "WHERE status='scheduled' AND id>" + number(afterId) + " AND id<=" + number(upperId) +
        " ORDER BY id LIMIT " + QByteArray::number(limit));
    QVector<ScheduledNotice> result;
    for (const auto& row : rows) {
        bool valid = false;
        const qint64 score = row.at(1).toLongLong(&valid);
        if (!valid) throw std::runtime_error("invalid schedule timestamp");
        result.append({uintAt(row, 0), score});
    }
    return result;
}

std::optional<quint64> Repository::claim(quint64 noticeId) {
    db::Transaction transaction(connection_);
    const db::Rows rows = connection_.query(
        "SELECT status,execute_at<=UTC_TIMESTAMP(6),attempts,execution_version "
        "FROM notices WHERE id=" + number(noticeId) + " FOR UPDATE");
    if (rows.isEmpty() || rows.at(0).at(0) != QStringLiteral("scheduled") ||
        intAt(rows.at(0), 1) != 1) return std::nullopt;
    const int attempts = intAt(rows.at(0), 2);
    const quint64 version = uintAt(rows.at(0), 3);
    if (attempts >= 3) {
        connection_.execute("UPDATE notices SET status='failed',last_error='maximum attempts reached' WHERE id=" +
                            number(noticeId));
        addEvent(noticeId, "failed", version, QStringLiteral("maximum attempts reached"));
        transaction.commit();
        return std::nullopt;
    }
    connection_.execute(
        "UPDATE notices SET status='executing',attempts=attempts+1,"
        "execution_version=execution_version+1,lease_until=DATE_ADD(UTC_TIMESTAMP(6),INTERVAL 30 SECOND),"
        "last_error=NULL WHERE id=" + number(noticeId));
    addEvent(noticeId, "claimed", version + 1);
    transaction.commit();
    return version + 1;
}

bool Repository::deliver(quint64 noticeId, quint64 executionVersion) {
    db::Transaction transaction(connection_);
    const db::Rows rows = connection_.query(
        "SELECT status,execution_version,lease_until>UTC_TIMESTAMP(6),"
        "(SELECT COUNT(*) FROM notice_targets WHERE notice_id=" + number(noticeId) + ") "
        "FROM notices WHERE id=" + number(noticeId) + " FOR UPDATE");
    if (rows.isEmpty() || rows.at(0).at(0) != QStringLiteral("executing") ||
        uintAt(rows.at(0), 1) != executionVersion || intAt(rows.at(0), 2) != 1) {
        return false;
    }
    const int targetCount = intAt(rows.at(0), 3);
    connection_.execute(
        "INSERT IGNORE INTO inbox_messages (notice_id,player_id,title,body) "
        "SELECT n.id,t.player_id,n.title,n.body FROM notices n "
        "JOIN notice_targets t ON t.notice_id=n.id WHERE n.id=" + number(noticeId));
    const db::Rows counts = connection_.query(
        "SELECT COUNT(*) FROM inbox_messages WHERE notice_id=" + number(noticeId));
    if (counts.isEmpty() || intAt(counts.at(0), 0) != targetCount) {
        throw std::runtime_error("inbox rows do not match target count; delivery rolled back");
    }
    connection_.execute("UPDATE notices SET status='succeeded',lease_until=NULL,last_error=NULL WHERE id=" +
                        number(noticeId));
    addEvent(noticeId, "succeeded", executionVersion);
    transaction.commit();
    return true;
}

QJsonObject Repository::runDue(int limit) {
    if (limit < 1 || limit > 100) throw BusinessError("INVALID_LIMIT", "run-due limit must be 1..100");
    const int recovered = recoverExpired(limit);
    const db::Rows candidates = connection_.query(
        "SELECT id FROM notices WHERE status='scheduled' AND execute_at<=UTC_TIMESTAMP(6) "
        "ORDER BY execute_at,id LIMIT " + QByteArray::number(limit));
    int claimed = 0;
    int succeeded = 0;
    for (const db::Row& row : candidates) {
        const quint64 id = uintAt(row, 0);
        const std::optional<quint64> version = claim(id);
        if (!version) continue;
        ++claimed;
        if (deliver(id, *version)) ++succeeded;
    }
    return {
        {QStringLiteral("recovered"), recovered},
        {QStringLiteral("claimed"), claimed},
        {QStringLiteral("succeeded"), succeeded}
    };
}

}  // namespace gamenotify::business
