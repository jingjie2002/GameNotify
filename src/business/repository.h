#pragma once

#include "business/notice_input.h"
#include "db/connection.h"

#include <QJsonArray>
#include <QJsonObject>

#include <optional>

namespace gamenotify::business {

class BusinessError : public std::runtime_error {
public:
    BusinessError(const std::string& code, const std::string& message)
        : std::runtime_error(message), code_(code) {}
    const std::string& code() const { return code_; }

private:
    std::string code_;
};

class Repository {
public:
    struct ScheduledNotice { quint64 id; qint64 executeAtMs; };
    explicit Repository(db::Connection& connection) : connection_(connection) {}

    QJsonObject create(const CreateNoticeInput& input, const QByteArray& owner = {});
    QJsonObject creationResult(const QString& requestId, const QByteArray& owner);
    QJsonObject get(quint64 noticeId, bool includeDetail = false);
    QJsonObject listNotices(int limit = 50, std::optional<quint64> beforeId = std::nullopt,
                            const QString& query = {}, const QString& status = {}, bool summaryOnly = false);
    QJsonObject noticeStats();
    QJsonObject dueBacklog();
    QJsonObject playerPage(int limit, std::optional<quint64> beforeId, const QString& query);
    QJsonObject message(quint64 messageId, std::optional<quint64> owner = std::nullopt);
    QJsonObject cancel(quint64 noticeId);
    QJsonArray inbox(quint64 playerId, int limit = 100);
    QJsonObject inboxPage(quint64 playerId, int limit = 100,
                          std::optional<quint64> beforeId = std::nullopt, const QString& query = {},
                          bool previewOnly = false);
    QJsonObject runDue(int limit = 50);

    // Both schedulers use these MySQL gates.
    int recoverExpired(int limit);
    std::optional<quint64> claim(quint64 noticeId);
    bool deliver(quint64 noticeId, quint64 executionVersion);
    quint64 scheduleUpperId();
    QVector<ScheduledNotice> scheduledPage(quint64 afterId, quint64 upperId, int limit);

private:
    void addEvent(quint64 noticeId, const QByteArray& type, quint64 version,
                  const QString& detail = {});

    db::Connection& connection_;
};

}  // namespace gamenotify::business
