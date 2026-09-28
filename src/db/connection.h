#pragma once

#include <QByteArray>
#include <QString>
#include <QVector>
#include <mysql.h>

#include <stdexcept>

namespace gamenotify::db {

class DbError : public std::runtime_error {
public:
    DbError(unsigned int code, const std::string& message) : std::runtime_error(message), code_(code) {}
    unsigned int code() const { return code_; }

private:
    unsigned int code_;
};

using Row = QVector<QString>;
using Rows = QVector<Row>;

class Connection {
public:
    Connection();
    ~Connection();
    Connection(const Connection&) = delete;
    Connection& operator=(const Connection&) = delete;

    void execute(const QByteArray& sql);
    Rows query(const QByteArray& sql);
    QByteArray quote(const QString& value) const;
    unsigned long long insertId() const;
    unsigned long long affectedRows() const;
    static quint64 threadQueryCount();

private:
    MYSQL* handle_ = nullptr;
};

class Transaction {
public:
    explicit Transaction(Connection& connection);
    ~Transaction();
    Transaction(const Transaction&) = delete;
    Transaction& operator=(const Transaction&) = delete;
    void commit();

private:
    Connection& connection_;
    bool committed_ = false;
};

}  // namespace gamenotify::db
