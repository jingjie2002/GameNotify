#include "launcher/runtime_config.h"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSet>

namespace gamenotify::launcher {
namespace {
bool objectFile(const QString& path, QJsonObject* result, QString* error) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        *error = QStringLiteral("无法读取配置文件：%1").arg(QDir::toNativeSeparators(path));
        return false;
    }
    if (file.size() > 64 * 1024) { *error = QStringLiteral("配置文件过大，请检查 JSON 内容。"); return false; }
    QJsonParseError parse;
    const auto value = QJsonDocument::fromJson(file.readAll(), &parse);
    if (parse.error != QJsonParseError::NoError || !value.isObject()) {
        *error = QStringLiteral("配置文件不是有效的 JSON 对象：%1").arg(QDir::toNativeSeparators(path));
        return false;
    }
    *result = value.object();
    return true;
}
bool integer(const QJsonObject& value, const char* name, int fallback, int minimum, int maximum, int* result) {
    if (!value.contains(name)) { *result = fallback; return true; }
    const auto number = value.value(name);
    if (!number.isDouble() || number.toDouble() != number.toInt() || number.toInt() < minimum || number.toInt() > maximum) return false;
    *result = number.toInt();
    return true;
}
bool stringField(const QJsonObject& value, const char* name, const QString& fallback, QString* result) {
    if (!value.contains(name)) { *result = fallback; return true; }
    if (!value.value(name).isString()) return false;
    *result = value.value(name).toString();
    return !result->contains(QChar(0)) && result->size() <= 4096;
}

bool serverSecretKey(const QString& name) {
    return name.startsWith("GAMENOTIFY_DB_", Qt::CaseInsensitive) ||
           name.startsWith("GAMENOTIFY_REDIS_", Qt::CaseInsensitive) ||
           name.compare("GAMENOTIFY_ACCOUNT_PASSWORD", Qt::CaseInsensitive) == 0;
}
}

bool loadClientConfig(const QString& applicationDirectory, const QString& explicitFile, ClientConfig* result, QString* error) {
    result->applicationDirectory = QDir(applicationDirectory).absolutePath();
    const QDir app(result->applicationDirectory);
    const bool packaged = QFileInfo::exists(app.filePath("service/gamenotify_server.exe"));
    result->serviceExecutable = app.filePath(packaged ? "service/gamenotify_server.exe" : "gamenotify_server.exe");
    result->serviceConfig = app.filePath(packaged ? "service/config/db.json" : "../local-config/db.json");
    QString file = explicitFile;
    if (file.isEmpty()) {
        file = app.filePath("config/client.json");
        if (!QFileInfo::exists(file)) file = app.filePath("../local-config/client.json");
        if (!QFileInfo::exists(file)) return true; // Developer checkout defaults; service config is checked only if needed.
    }
    QJsonObject value;
    if (!objectFile(file, &value, error)) return false;
    const QSet<QString> allowed{"server_port", "start_local_service"};
    for (auto it = value.begin(); it != value.end(); ++it) {
        if (!allowed.contains(it.key())) { *error = QStringLiteral("客户端配置仅支持 server_port 与 start_local_service；数据库配置请放在服务目录。"); return false; }
    }
    int port;
    if (!integer(value, "server_port", 45832, 1, 65535, &port) ||
        (value.contains("start_local_service") && !value.value("start_local_service").isBool())) {
        *error = QStringLiteral("server_port 需为 1—65535 的整数，start_local_service 需为 true 或 false。"); return false;
    }
    result->port = static_cast<quint16>(port);
    result->startLocalService = value.value("start_local_service").toBool(true);
    return true;
}

bool serviceEnvironment(const ClientConfig& config, QProcessEnvironment* result, QString* error) {
    QJsonObject value;
    if (!objectFile(config.serviceConfig, &value, error)) return false;
    QString user, password, host, database, redisHost, redisPassword;
    int port, redisPort, redisDatabase;
    if (!stringField(value, "db_user", {}, &user) || user.trimmed().isEmpty() ||
        !stringField(value, "db_password", {}, &password) || password.isEmpty() || password == "REPLACE_LOCALLY" ||
        !stringField(value, "db_host", "127.0.0.1", &host) || host.isEmpty() ||
        !stringField(value, "db_name", "gamenotify", &database) || !QRegularExpression("^[A-Za-z0-9_]+$").match(database).hasMatch() ||
        !integer(value, "db_port", 3306, 1, 65535, &port) ||
        !stringField(value, "redis_host", "127.0.0.1", &redisHost) || redisHost.isEmpty() ||
        !stringField(value, "redis_password", {}, &redisPassword) ||
        !integer(value, "redis_port", 6379, 1, 65535, &redisPort) ||
        !integer(value, "redis_db", 0, 0, 15, &redisDatabase)) {
        *error = QStringLiteral("服务配置字段缺失或格式错误。请检查数据库、Redis 和端口设置。");
        return false;
    }
    QString scheduler;
    if (!stringField(value, "scheduler", "redis", &scheduler) || (scheduler != "redis" && scheduler != "mysql")) {
        *error = QStringLiteral("scheduler 仅支持 redis 或 mysql。");
        return false;
    }
    auto environment = QProcessEnvironment::systemEnvironment();
    for (const auto& key : environment.keys()) {
        if (serverSecretKey(key) || key.startsWith("GAMENOTIFY_TEST_", Qt::CaseInsensitive)) environment.remove(key);
    }
    environment.insert("GAMENOTIFY_DB_USER", user);
    environment.insert("GAMENOTIFY_DB_PASSWORD", password);
    environment.insert("GAMENOTIFY_DB_HOST", host);
    environment.insert("GAMENOTIFY_DB_PORT", QString::number(port));
    environment.insert("GAMENOTIFY_DB_NAME", database);
    environment.insert("GAMENOTIFY_SCHEDULER", scheduler);
    environment.insert("GAMENOTIFY_REDIS_HOST", redisHost);
    environment.insert("GAMENOTIFY_REDIS_PORT", QString::number(redisPort));
    environment.insert("GAMENOTIFY_REDIS_DB", QString::number(redisDatabase));
    environment.insert("GAMENOTIFY_REDIS_PASSWORD", redisPassword);
    environment.insert("PATH", config.applicationDirectory + ";" + environment.value("PATH"));
    *result = environment;
    return true;
}
void removeServerSecretsFromClientEnvironment() {
    for (const auto& key : QProcessEnvironment::systemEnvironment().keys()) {
        if (serverSecretKey(key)) qunsetenv(key.toLocal8Bit().constData());
    }
}
} // namespace gamenotify::launcher
