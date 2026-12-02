#include "server/scheduler.h"
#include "server/service_log.h"

#include "business/repository.h"
#include "db/connection.h"

#include <QDateTime>
#include <QElapsedTimer>
#include <chrono>
#include <iostream>
#include <memory>

namespace gamenotify::server {
namespace {
int option(const char* name, int fallback, int low, int high) {
    bool valid = false;
    const int value = qEnvironmentVariable(name, QString::number(fallback)).toInt(&valid);
    if (!valid || value < low || value > high) throw std::runtime_error("invalid scheduler interval");
    return value;
}

qint64 scoreOf(const QJsonObject& notice) {
    const QString raw = notice.value(QStringLiteral("execute_at_utc")).toString();
    // MySQL returns microseconds; the Redis index uses milliseconds.
    const QDateTime time = QDateTime::fromString(raw.left(23) + QStringLiteral("Z"), Qt::ISODateWithMs);
    if (!time.isValid()) throw std::runtime_error("invalid notice timestamp");
    return time.toMSecsSinceEpoch();
}
}  // namespace

Scheduler::Scheduler() {
    configuredMode_ = qEnvironmentVariable("GAMENOTIFY_SCHEDULER", "redis");
    if (configuredMode_ != QStringLiteral("redis") && configuredMode_ != QStringLiteral("mysql")) {
        throw std::runtime_error("GAMENOTIFY_SCHEDULER must be mysql or redis");
    }
    if (configuredMode_ == QStringLiteral("redis")) redisConfig_ = redis::Config::fromEnvironment();
    tickMs_ = option("GAMENOTIFY_SCHEDULER_TICK_MS", 1000, 50, 60000);
    syncMs_ = option("GAMENOTIFY_SYNC_INTERVAL_MS", 5000, 100, 60000);
    retryMs_ = option("GAMENOTIFY_REDIS_RETRY_MS", 2000, 100, 60000);
    stats_.insert(QStringLiteral("mode"), QStringLiteral("starting"));
}

Scheduler::~Scheduler() { stop(); }
void Scheduler::start(quint16 port) {
    port_ = port;
    thread_ = std::thread([this] { run(); });
}
void Scheduler::stop() {
    { std::lock_guard<std::mutex> lock(mutex_); stop_ = true; }
    wake_.notify_one();
    if (thread_.joinable()) thread_.join();
}

void Scheduler::hint(const QJsonObject& notice) {
    if (configuredMode_ != QStringLiteral("redis")) return;
    bool valid = false;
    const quint64 id = notice.value(QStringLiteral("id")).toString().toULongLong(&valid);
    if (!valid || id == 0) return;
    const bool scheduled = notice.value(QStringLiteral("status")).toString() == QStringLiteral("scheduled");
    const Hint hint{id, scheduled ? scoreOf(notice) : 0, scheduled};
    { std::lock_guard<std::mutex> lock(mutex_);
      if (!stop_ && hints_.size() < 1024) hints_.append(hint); }
    // A lost or overflowed hint is repaired by the next complete MySQL sweep.
    wake_.notify_one();
}

QJsonObject Scheduler::stats() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return stats_;
}

void Scheduler::run() {
    redis::Client client(redisConfig_);  // Socket never leaves this thread.
    QElapsedTimer clock;
    clock.start();
    bool healthy = false;
    bool indexReady = false;
    bool syncing = false;
    quint64 cursor = 0;
    quint64 upper = 0;
    qint64 nextSync = 0;
    qint64 nextProbe = 0;
    quint64 ticks = 0, fallbackTicks = 0, pages = 0, delivered = 0;
    QString previousMode, previousIndexState, transitionUtc, lastDbErrorUtc, lastDeliveryUtc;
    unsigned int dbError = 0;
    while (true) {
        QVector<Hint> hints;
        { std::lock_guard<std::mutex> lock(mutex_);
          if (stop_) break;
          hints.swap(hints_); }
        ++ticks;
        bool openedDatabase = false;
        const qint64 now = clock.elapsed();
        const auto deliveredBeforeTick = delivered;
        try {
            std::unique_ptr<db::Connection> connection;
            std::unique_ptr<business::Repository> repository;
            auto repo = [&]() -> business::Repository& {
                if (!connection) {
                    openedDatabase = true;
                    connection = std::make_unique<db::Connection>();
                    repository = std::make_unique<business::Repository>(*connection);
                }
                return *repository;
            };
            if (configuredMode_ == QStringLiteral("redis")) {
                try {
                    if (!healthy && now >= nextProbe) {
                        client.connect();
                        healthy = true;
                        indexReady = false;
                        syncing = false;
                        nextSync = 0;
                    }
                    if (healthy) {
                        for (const auto& hint : hints) {
                            if (hint.scheduled) client.command({"ZADD", redisConfig_.key,
                                QByteArray::number(hint.score), QByteArray::number(hint.id)});
                            else client.command({"ZREM", redisConfig_.key, QByteArray::number(hint.id)});
                        }
                        if (syncing || now >= nextSync) {
                            if (!syncing) {
                                if (indexReady) repo().recoverExpired(100);
                                upper = repo().scheduleUpperId();
                                cursor = 0;
                                syncing = true;
                            }
                            const auto batch = repo().scheduledPage(cursor, upper, 200);
                            if (!batch.isEmpty()) {
                                QVector<QByteArray> command{"ZADD", redisConfig_.key};
                                for (const auto& notice : batch) {
                                    command.append(QByteArray::number(notice.executeAtMs));
                                    command.append(QByteArray::number(notice.id));
                                }
                                client.command(command);
                                cursor = batch.last().id;
                            }
                            ++pages;
                            if (batch.size() < 200) {
                                syncing = false;
                                indexReady = true;
                                nextSync = now + syncMs_;
                            }
                        }
                    }
                    if (indexReady) {
                        const auto due = client.command({"ZRANGEBYSCORE", redisConfig_.key, "-inf",
                            QByteArray::number(QDateTime::currentMSecsSinceEpoch()), "LIMIT", "0", "100"});
                        if (due.type != '*') throw redis::Error("invalid Redis due list");
                        for (const auto& member : due.elements) {
                            bool valid = false;
                            const quint64 id = member.value.toULongLong(&valid);
                            if (valid && id > 0) {
                                const auto version = repo().claim(id);
                                if (version) {
                                    if (repo().deliver(id, *version)) ++delivered;
                                } else {
                                    try {
                                        const auto notice = repo().get(id);
                                        if (notice.value(QStringLiteral("status")).toString() == QStringLiteral("scheduled")) {
                                            // A stale score must not make a postponed notice execute early.
                                            client.command({"ZADD", redisConfig_.key,
                                                QByteArray::number(scoreOf(notice)), member.value});
                                            continue;
                                        }
                                    } catch (const business::BusinessError& error) {
                                        if (error.code() != "NOT_FOUND") throw;
                                    }
                                }
                            }
                            client.command({"ZREM", redisConfig_.key, member.value});
                        }
                    }
                } catch (const redis::Error&) {
                    healthy = false;
                    indexReady = false;
                    syncing = false;
                    nextProbe = now + retryMs_;
                    client.close();
                }
            }
            if (!indexReady) {
                if (configuredMode_ == QStringLiteral("redis")) ++fallbackTicks;
                delivered += static_cast<quint64>(repo().runDue(100).value(QStringLiteral("succeeded")).toInt());
            }
            if (openedDatabase && dbError) {
                dbError = 0;
                logServiceEvent(port_, QStringLiteral("Scheduler database connection restored"));
            }
        } catch (const db::DbError& error) {
            const auto code = error.code() == 0 ? 1 : error.code();
            if (dbError != code) {
                const auto message = QStringLiteral("Scheduler database error %1").arg(error.code());
                std::cerr << message.toStdString() << '\n';
                logServiceEvent(port_, message);
            }
            dbError = code;
            lastDbErrorUtc = QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
        } catch (const std::exception& error) {
            std::cerr << "scheduler error: " << error.what() << '\n';
        }
        if (delivered != deliveredBeforeTick) lastDeliveryUtc = QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
        const QString mode = configuredMode_ == "mysql" ? QStringLiteral("mysql")
            : indexReady ? QStringLiteral("redis") : QStringLiteral("mysql_fallback");
        const QString indexState = configuredMode_ == "mysql" ? QStringLiteral("disabled")
            : indexReady ? QStringLiteral("ready") : healthy ? QStringLiteral("rebuilding") : QStringLiteral("unavailable");
        if (mode != previousMode || indexState != previousIndexState) {
            transitionUtc = QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
            const auto message = QStringLiteral("Scheduler mode: %1, Redis index: %2").arg(mode, indexState);
            std::cout << message.toStdString() << std::endl;
            logServiceEvent(port_, message);
            previousMode = mode;
            previousIndexState = indexState;
        }
        { std::lock_guard<std::mutex> lock(mutex_);
          stats_ = {{QStringLiteral("mode"), mode},
                    {QStringLiteral("redis_index"), indexState},
                    {QStringLiteral("transition_at_utc"), transitionUtc},
                    {QStringLiteral("database_error"), static_cast<double>(dbError)},
                    {QStringLiteral("last_database_error_at_utc"), lastDbErrorUtc},
                    {QStringLiteral("last_delivery_at_utc"), lastDeliveryUtc},
                    {QStringLiteral("ticks"), QString::number(ticks)},
                    {QStringLiteral("mysql_statements"), QString::number(db::Connection::threadQueryCount())},
                    {QStringLiteral("redis_commands"), QString::number(client.commands())},
                    {QStringLiteral("sync_pages"), QString::number(pages)},
                    {QStringLiteral("fallback_ticks"), QString::number(fallbackTicks)},
                    {QStringLiteral("delivered"), QString::number(delivered)}};
          if (indexState == "rebuilding" && syncing) {
              stats_.insert("redis_rebuild", QJsonObject{{"last_id", QString::number(cursor)}, {"through_id", QString::number(upper)}});
          }
        }
        std::unique_lock<std::mutex> lock(mutex_);
        wake_.wait_for(lock, std::chrono::milliseconds(tickMs_), [this] { return stop_ || !hints_.isEmpty(); });
    }
    client.close();
}
}  // namespace gamenotify::server
