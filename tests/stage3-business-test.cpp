#include "business/notice_input.h"
#include "business/repository.h"
#include "db/connection.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QJsonArray>
#include <QUuid>
#include <mysql.h>

#include <chrono>
#include <future>
#include <iostream>
#include <stdexcept>
#include <thread>

namespace {

using gamenotify::business::Repository;
using gamenotify::db::Connection;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

quint64 makeDue(Repository& repository, const QString& title) {
    const QString when = QDateTime::currentDateTimeUtc().addSecs(-30).toString(
        QStringLiteral("yyyy-MM-ddTHH:mm:ss.zzz'Z'"));
    const QJsonObject raw{{QStringLiteral("request_id"), QUuid::createUuid().toString(QUuid::WithoutBraces)},
                          {QStringLiteral("title"), title},
                          {QStringLiteral("body"), QStringLiteral("阶段三租约与版本验证")},
                          {QStringLiteral("execute_at"), when},
                          {QStringLiteral("player_ids"), QJsonArray{QStringLiteral("1001")}}};
    bool ok = false;
    const quint64 id = repository.create(gamenotify::business::parseCreateNotice(raw))
                           .value(QStringLiteral("id")).toString().toULongLong(&ok);
    require(ok && id > 0, "create did not return a numeric ID");
    return id;
}

void expire(Connection& connection, quint64 id) {
    connection.execute("UPDATE notices SET lease_until=DATE_SUB(UTC_TIMESTAMP(6),INTERVAL 1 SECOND) "
                       "WHERE id=" + QByteArray::number(id) + " AND status='executing'");
    require(connection.affectedRows() == 1, "claim lease could not be expired");
}

int inboxCount(Connection& connection, quint64 id) {
    const auto rows = connection.query("SELECT COUNT(*) FROM inbox_messages WHERE notice_id=" +
                                       QByteArray::number(id));
    return rows.at(0).at(0).toInt();
}

void checkStaleWorker() {
    Connection first;
    Repository firstRepo(first);
    const quint64 id = makeDue(firstRepo, QStringLiteral("阶段三旧 Worker 验证"));
    const auto oldVersion = firstRepo.claim(id);
    require(oldVersion.has_value(), "first worker did not claim due notice");
    expire(first, id);

    // A fresh connection represents the recovery process after the first worker exits.
    Connection recovered;
    Repository recoveredRepo(recovered);
    require(recoveredRepo.recoverExpired(10) == 1, "expired lease was not recovered");
    require(!firstRepo.deliver(id, *oldVersion), "stale worker delivered after recovery");
    const auto newVersion = recoveredRepo.claim(id);
    require(newVersion && *newVersion > *oldVersion, "reclaimed version was not advanced");
    require(!firstRepo.deliver(id, *oldVersion), "stale worker delivered after reclaim");
    require(recoveredRepo.deliver(id, *newVersion), "new worker could not deliver");
    require(!firstRepo.deliver(id, *oldVersion), "stale worker delivered after completion");
    const auto notice = recoveredRepo.get(id);
    require(notice.value(QStringLiteral("status")).toString() == QStringLiteral("succeeded") &&
                notice.value(QStringLiteral("attempts")).toInt() == 2 && inboxCount(recovered, id) == 1,
            "recovered delivery did not produce one successful result");
    std::cout << "PASS stale worker rejected before and after reclaim; one inbox row\n";
}

void checkAttemptLimit() {
    Connection connection;
    Repository repository(connection);
    const quint64 id = makeDue(repository, QStringLiteral("阶段三次数上限验证"));
    for (int attempt = 1; attempt <= 3; ++attempt) {
        require(repository.claim(id).has_value(), "claim failed before attempt limit");
        expire(connection, id);
        require(repository.recoverExpired(10) == 1, "expired lease did not change state");
    }
    const auto notice = repository.get(id);
    require(notice.value(QStringLiteral("status")).toString() == QStringLiteral("failed") &&
                notice.value(QStringLiteral("attempts")).toInt() == 3 && inboxCount(connection, id) == 0,
            "three expired attempts did not fail without partial delivery");
    std::cout << "PASS third expired lease becomes failed without inbox rows\n";
}

void checkTwoClaimants() {
    Connection setup;
    Repository setupRepo(setup);
    const quint64 id = makeDue(setupRepo, QStringLiteral("阶段三双入口竞争"));
    std::promise<void> gate;
    const auto start = gate.get_future().share();
    auto contender = [id, start] {
        start.wait();
        Connection connection;
        Repository repository(connection);
        return repository.claim(id);
    };
    auto first = std::async(std::launch::async, contender);
    auto second = std::async(std::launch::async, contender);
    gate.set_value();
    const auto one = first.get();
    const auto two = second.get();
    require(one.has_value() != two.has_value(), "two schedulers claimed the same notice");
    require(setupRepo.deliver(id, one ? *one : *two), "winning scheduler did not deliver");
    require(inboxCount(setup, id) == 1, "two scheduler entries wrote duplicate inbox rows");
    std::cout << "PASS two synchronized scheduler claims produce one winner\n";
}

}  // namespace

int main(int argc, char* argv[]) {
    QCoreApplication app(argc, argv);
    if (mysql_library_init(0, nullptr, nullptr) != 0) return 1;
    try {
        if (app.arguments().size() == 2 && app.arguments().at(1) == QStringLiteral("--prepare-recovery")) {
            Connection connection;
            Repository repository(connection);
            const quint64 id = makeDue(repository, QStringLiteral("阶段三重启恢复"));
            require(repository.claim(id).has_value(), "crash simulation claim failed");
            expire(connection, id);
            std::cout << id << '\n';
        } else if (app.arguments().size() == 3 && app.arguments().at(1) == QStringLiteral("--prepare-backlog")) {
            bool valid = false;
            const int count = app.arguments().at(2).toInt(&valid);
            require(valid && count >= 1 && count <= 1000, "backlog count must be 1..1000");
            Connection connection;
            Repository repository(connection);
            for (int index = 0; index < count; ++index) {
                std::cout << makeDue(repository, QStringLiteral("阶段四积压补建")) << '\n';
            }
        } else if (app.arguments().size() == 4 && app.arguments().at(1) == QStringLiteral("--hold-lock")) {
            bool idOk = false;
            bool secondsOk = false;
            const quint64 id = app.arguments().at(2).toULongLong(&idOk);
            const auto duration = app.arguments().at(3);
            const bool controlled = duration == QStringLiteral("--until-released");
            const int seconds = duration.toInt(&secondsOk);
            require(idOk && id > 0 && (controlled || (secondsOk && seconds >= 1 && seconds <= 5)),
                    "hold-lock requires a positive notice ID and 1..5 seconds or --until-released");
            Connection connection;
            gamenotify::db::Transaction transaction(connection);
            const auto rows = connection.query("SELECT id FROM notices WHERE id=" +
                                                QByteArray::number(id) + " FOR UPDATE");
            require(rows.size() == 1, "notice to lock was not found");
            std::cout << "LOCKED" << std::endl;
            if (controlled) {
                std::string command;
                require(static_cast<bool>(std::getline(std::cin, command)) && command == "release",
                        "lock release was not requested");
            } else {
                std::this_thread::sleep_for(std::chrono::seconds(seconds));
            }
            transaction.commit();
        } else if (app.arguments().size() == 1) {
            checkStaleWorker();
            checkAttemptLimit();
            checkTwoClaimants();
        } else {
            throw std::runtime_error(
                "Usage: gamenotify_stage3_business_test [--prepare-recovery|--hold-lock ID SECONDS|--hold-lock ID --until-released]");
        }
    } catch (const std::exception& error) {
        std::cerr << "FAIL stage 3 business: " << error.what() << '\n';
        mysql_library_end();
        return 1;
    }
    mysql_library_end();
    return 0;
}
