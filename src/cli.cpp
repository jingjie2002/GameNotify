#include "business/notice_input.h"
#include "business/repository.h"
#include "db/connection.h"

#include <QCoreApplication>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>

#include <iostream>

namespace {

quint64 positiveId(const QString& input) {
    bool ok = false;
    const quint64 id = input.toULongLong(&ok);
    if (!ok || id == 0) throw gamenotify::business::InputError("expected a positive numeric ID");
    return id;
}

void printJson(const QJsonObject& value) {
    const QByteArray bytes = QJsonDocument(value).toJson(QJsonDocument::Indented);
    std::cout.write(bytes.constData(), bytes.size());
    std::cout.flush();
}

}  // namespace

int main(int argc, char* argv[]) {
    QCoreApplication app(argc, argv);
    const QStringList args = app.arguments();
    if (args.size() < 2) {
        std::cerr << "Usage: gamenotify_cli db-check|create JSON_FILE|get ID|cancel ID|inbox PLAYER_ID|run-due [LIMIT]\n";
        return 2;
    }
    try {
        const QString command = args.at(1);
        if (command == QStringLiteral("create")) {
            if (args.size() != 3) throw gamenotify::business::InputError("create requires one JSON file");
            QFile file(args.at(2));
            if (!file.open(QIODevice::ReadOnly)) throw gamenotify::business::InputError("cannot open create JSON file");
            QJsonParseError parseError;
            const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &parseError);
            if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
                throw gamenotify::business::InputError("create file must contain a JSON object");
            }
            const auto input = gamenotify::business::parseCreateNotice(document.object());
            gamenotify::db::Connection db;
            gamenotify::business::Repository repository(db);
            printJson(repository.create(input));
            return 0;
        }
        if (command == QStringLiteral("db-check")) {
            if (args.size() != 2) throw gamenotify::business::InputError("db-check takes no arguments");
            gamenotify::db::Connection db;
            const auto rows = db.query("SELECT 1");
            if (rows.size() != 1 || rows.at(0).at(0) != QStringLiteral("1")) {
                throw std::runtime_error("SELECT 1 did not return 1");
            }
            printJson({{QStringLiteral("ok"), true}, {QStringLiteral("mysql_select_1"), true}});
            return 0;
        }
        if ((command == QStringLiteral("get") || command == QStringLiteral("cancel") ||
             command == QStringLiteral("inbox")) && args.size() != 3) {
            throw gamenotify::business::InputError("command requires one positive numeric ID");
        }
        gamenotify::db::Connection db;
        gamenotify::business::Repository repository(db);
        if (command == QStringLiteral("get")) {
            printJson(repository.get(positiveId(args.at(2))));
        } else if (command == QStringLiteral("cancel")) {
            printJson(repository.cancel(positiveId(args.at(2))));
        } else if (command == QStringLiteral("inbox")) {
            printJson({{QStringLiteral("messages"), repository.inbox(positiveId(args.at(2)))}});
        } else if (command == QStringLiteral("run-due")) {
            if (args.size() > 3) throw gamenotify::business::InputError("run-due accepts only an optional limit");
            int limit = 50;
            if (args.size() == 3) {
                bool ok = false;
                limit = args.at(2).toInt(&ok);
                if (!ok) throw gamenotify::business::InputError("invalid run-due limit");
            }
            printJson(repository.runDue(limit));
        } else {
            throw gamenotify::business::InputError("unknown command");
        }
        return 0;
    } catch (const gamenotify::business::BusinessError& error) {
        printJson({{QStringLiteral("ok"), false},
                   {QStringLiteral("code"), QString::fromUtf8(error.code().data(), static_cast<int>(error.code().size()))},
                   {QStringLiteral("message"), QString::fromUtf8(error.what())}});
    } catch (const gamenotify::business::InputError& error) {
        printJson({{QStringLiteral("ok"), false}, {QStringLiteral("code"), QStringLiteral("INVALID_INPUT")},
                   {QStringLiteral("message"), QString::fromUtf8(error.what())}});
    } catch (const gamenotify::db::DbError& error) {
        printJson({{QStringLiteral("ok"), false}, {QStringLiteral("code"), QStringLiteral("DATABASE_ERROR")},
                   {QStringLiteral("mysql_code"), static_cast<int>(error.code())},
                   {QStringLiteral("message"), QString::fromUtf8(error.what())}});
    } catch (const std::exception& error) {
        printJson({{QStringLiteral("ok"), false}, {QStringLiteral("code"), QStringLiteral("INTERNAL_ERROR")},
                   {QStringLiteral("message"), QString::fromUtf8(error.what())}});
    }
    return 1;
}
