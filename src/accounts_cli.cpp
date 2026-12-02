#include "auth/accounts.h"

#include <QCommandLineParser>
#include <QCoreApplication>
#include <QFile>
#include <QJsonDocument>
#include <mysql.h>

#include <iostream>

int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);
    QCommandLineParser parser;
    parser.setApplicationDescription("GameNotify local account administration. Use manage-accounts.ps1 to enter passwords without displaying them.");
    parser.addHelpOption();
    parser.addPositionalArgument("command", "migrate | create | reset-password | enable | disable");
    parser.addOptions({{{"u", "username"}, "Application username", "username"},
                       {"display-name", "Display name", "name"}, {"role", "admin or player", "role"},
                       {"player-id", "Bound player ID", "id"}});
    parser.process(app);
    const auto args = parser.positionalArguments();
    if (args.size() != 1) parser.showHelp(2);
    if (mysql_library_init(0, nullptr, nullptr) != 0) return 1;
    int result = 0;
    try {
        gamenotify::db::Connection connection;
        gamenotify::auth::Accounts accounts(connection);
        const QString command = args.at(0), username = parser.value("username");
        if (command == "migrate") {
            for (const auto* migration : {"005-accounts", "006-creation-recovery"}) {
                QFile source(QStringLiteral(":/migrations/") + QString::fromLatin1(migration) + ".sql");
                if (!source.open(QIODevice::ReadOnly)) throw std::runtime_error("migration resource unavailable");
                QByteArray sql;
                for (const auto& line : source.readAll().split('\n')) {
                    if (!line.trimmed().startsWith("--")) sql += line + '\n';
                }
                for (const auto& statement : sql.split(';')) {
                    if (!statement.trimmed().isEmpty()) connection.execute(statement.trimmed());
                }
                std::cout << "Migration " << migration << " applied; existing business data retained.\n";
            }
        } else if (command == "create" || command == "reset-password") {
            QByteArray passwordBytes = qgetenv("GAMENOTIFY_ACCOUNT_PASSWORD");
            qunsetenv("GAMENOTIFY_ACCOUNT_PASSWORD");
            const QString password = QString::fromUtf8(passwordBytes);
            passwordBytes.fill('\0');
            if (command == "reset-password") {
                accounts.resetPassword(username, password);
                std::cout << "Password updated; previous sessions will be rejected.\n";
            } else {
                std::optional<quint64> playerId;
                if (parser.isSet("player-id")) {
                    bool ok = false;
                    const auto value = parser.value("player-id").toULongLong(&ok);
                    if (!ok || !value) throw std::invalid_argument("player-id must be positive");
                    playerId = value;
                }
                const auto account = accounts.create(username, parser.value("display-name"), parser.value("role"), playerId, password);
                std::cout << QJsonDocument(account).toJson(QJsonDocument::Compact).constData() << '\n';
            }
        } else if (command == "enable" || command == "disable") {
            accounts.setEnabled(username, command == "enable");
            std::cout << "Account state updated; previous sessions will be rejected.\n";
        } else throw std::invalid_argument("unknown account command");
    } catch (const gamenotify::auth::AuthError& error) {
        std::cerr << error.code().toUtf8().constData() << ": " << error.what() << '\n';
        result = 1;
    } catch (const gamenotify::db::DbError& error) {
        std::cerr << "Database operation failed (code " << error.code() << "). Migration requires a schema administrator.\n";
        result = 1;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        result = 2;
    }
    mysql_library_end();
    return result;
}
