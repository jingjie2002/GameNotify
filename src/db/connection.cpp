#include "db/connection.h"

#include <QRegularExpression>

#include <cstdlib>

namespace gamenotify::db {
namespace { thread_local quint64 queryCount = 0; }

Connection::Connection() {
    const QByteArray user = qgetenv("GAMENOTIFY_DB_USER");
    if (user.isEmpty()) {
        throw DbError(0, "GAMENOTIFY_DB_USER is not set");
    }
    const QByteArray password = qgetenv("GAMENOTIFY_DB_PASSWORD");
    const QByteArray host = qEnvironmentVariable("GAMENOTIFY_DB_HOST", "127.0.0.1").toUtf8();
    const QByteArray database = qEnvironmentVariable("GAMENOTIFY_DB_NAME", "gamenotify").toUtf8();
    bool portOk = false;
    const unsigned int port = qEnvironmentVariable("GAMENOTIFY_DB_PORT", "3306").toUInt(&portOk);
    if (!portOk || port == 0 || port > 65535 ||
        !QRegularExpression(QStringLiteral("^[A-Za-z0-9_]+$")).match(QString::fromUtf8(database)).hasMatch()) {
        throw DbError(0, "invalid GameNotify database name or port");
    }

    handle_ = mysql_init(nullptr);
    if (!handle_) throw DbError(0, "mysql_init failed");
    const unsigned int timeout = 5;
    mysql_options(handle_, MYSQL_OPT_CONNECT_TIMEOUT, &timeout);
    mysql_options(handle_, MYSQL_OPT_READ_TIMEOUT, &timeout);
    mysql_options(handle_, MYSQL_OPT_WRITE_TIMEOUT, &timeout);
    if (!mysql_real_connect(handle_, host.constData(), user.constData(), password.constData(),
                            database.constData(), port, nullptr, 0)) {
        const unsigned int code = mysql_errno(handle_);
        const std::string message = mysql_error(handle_);
        mysql_close(handle_);
        handle_ = nullptr;
        throw DbError(code, message);
    }
    if (mysql_set_character_set(handle_, "utf8mb4") != 0) {
        const unsigned int code = mysql_errno(handle_);
        const std::string message = mysql_error(handle_);
        mysql_close(handle_);
        handle_ = nullptr;
        throw DbError(code, message);
    }
    try {
        execute("SET time_zone = '+00:00'");
        execute("SET SESSION innodb_lock_wait_timeout = 5");
    } catch (...) {
        mysql_close(handle_);
        handle_ = nullptr;
        throw;
    }
}

Connection::~Connection() {
    if (handle_) mysql_close(handle_);
}

void Connection::execute(const QByteArray& sql) {
    ++queryCount;
    if (mysql_real_query(handle_, sql.constData(), static_cast<unsigned long>(sql.size())) != 0) {
        throw DbError(mysql_errno(handle_), mysql_error(handle_));
    }
}

Rows Connection::query(const QByteArray& sql) {
    execute(sql);
    MYSQL_RES* result = mysql_store_result(handle_);
    if (!result) throw DbError(mysql_errno(handle_), mysql_error(handle_));
    Rows rows;
    const unsigned int fields = mysql_num_fields(result);
    MYSQL_ROW mysqlRow;
    while ((mysqlRow = mysql_fetch_row(result)) != nullptr) {
        const unsigned long* lengths = mysql_fetch_lengths(result);
        Row row;
        row.reserve(static_cast<int>(fields));
        for (unsigned int column = 0; column < fields; ++column) {
            row.append(mysqlRow[column]
                           ? QString::fromUtf8(mysqlRow[column], static_cast<int>(lengths[column]))
                           : QString());
        }
        rows.append(row);
    }
    const unsigned int fetchError = mysql_errno(handle_);
    const std::string fetchMessage = fetchError ? mysql_error(handle_) : std::string();
    mysql_free_result(result);
    if (fetchError) throw DbError(fetchError, fetchMessage);
    return rows;
}

QByteArray Connection::quote(const QString& value) const {
    const QByteArray bytes = value.toUtf8();
    QByteArray escaped(bytes.size() * 2 + 1, Qt::Uninitialized);
    const unsigned long size = mysql_real_escape_string_quote(handle_, escaped.data(),
        bytes.constData(), static_cast<unsigned long>(bytes.size()), '\'');
    if (size >= static_cast<unsigned long>(escaped.size())) {
        throw DbError(mysql_errno(handle_), "database string could not be escaped");
    }
    escaped.resize(static_cast<int>(size));
    return QByteArray("'") + escaped + "'";
}

unsigned long long Connection::insertId() const { return mysql_insert_id(handle_); }
unsigned long long Connection::affectedRows() const { return mysql_affected_rows(handle_); }
quint64 Connection::threadQueryCount() { return queryCount; }

Transaction::Transaction(Connection& connection) : connection_(connection) {
    connection_.execute("START TRANSACTION");
}

Transaction::~Transaction() {
    if (!committed_) {
        try { connection_.execute("ROLLBACK"); } catch (...) { /* Preserve the original error. */ }
    }
}

void Transaction::commit() {
    connection_.execute("COMMIT");
    committed_ = true;
}

}  // namespace gamenotify::db
