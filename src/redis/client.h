#pragma once

#include <QByteArray>
#include <QTcpSocket>
#include <QVector>

#include <optional>
#include <stdexcept>
#include <utility>

namespace gamenotify::redis {

class Error : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

struct Reply {
    char type = 0;
    QByteArray value;
    QVector<Reply> elements;
};

QByteArray encodeCommand(const QVector<QByteArray>& parts);
std::optional<Reply> parseReply(const QByteArray& wire, int* consumed);

struct Config {
    QString host = QStringLiteral("127.0.0.1");
    quint16 port = 6379;
    QByteArray password;
    int database = 0;
    int timeoutMs = 500;
    QByteArray key;
    static Config fromEnvironment();
};

// Construct and use on the scheduler thread; all waits have one total deadline.
class Client {
public:
    explicit Client(Config config) : config_(std::move(config)) {}
    void connect();
    void close();
    Reply command(const QVector<QByteArray>& parts);
    quint64 commands() const { return commands_; }

private:
    Config config_;
    QTcpSocket socket_;
    quint64 commands_ = 0;
};

}  // namespace gamenotify::redis
