#include "redis/client.h"

#include <QElapsedTimer>

namespace gamenotify::redis {
namespace {
constexpr int kMaxReply = 1024 * 1024;

bool readReply(const QByteArray& wire, int& position, Reply& reply, int depth) {
    if (depth > 4) throw Error("RESP nesting limit exceeded");
    if (position >= wire.size()) return false;
    reply.type = wire.at(position++);
    const int end = wire.indexOf("\r\n", position);
    if (end < 0) return false;
    const QByteArray line = wire.mid(position, end - position);
    position = end + 2;
    if (reply.type == '+' || reply.type == '-' || reply.type == ':') {
        reply.value = line;
        if (reply.type == ':') {
            bool valid = false;
            line.toLongLong(&valid);
            if (!valid) throw Error("invalid RESP integer");
        }
        return true;
    }
    bool valid = false;
    const qint64 count = line.toLongLong(&valid);
    if (!valid || count < -1) throw Error("invalid RESP length");
    if (reply.type == '$') {
        if (count == -1) return true;
        if (count > kMaxReply) throw Error("RESP bulk length exceeds limit");
        if (wire.size() - position < count + 2) return false;
        if (wire.mid(position + static_cast<int>(count), 2) != "\r\n") {
            throw Error("invalid RESP bulk terminator");
        }
        reply.value = wire.mid(position, static_cast<int>(count));
        position += static_cast<int>(count) + 2;
        return true;
    }
    if (reply.type == '*') {
        if (count > 10000) throw Error("RESP array exceeds limit");
        for (qint64 index = 0; index < count; ++index) {
            Reply child;
            if (!readReply(wire, position, child, depth + 1)) return false;
            reply.elements.append(std::move(child));
        }
        return true;
    }
    throw Error("unsupported RESP reply type");
}

int environmentInt(const char* name, int fallback, int minimum, int maximum) {
    bool valid = false;
    const int value = qEnvironmentVariable(name, QString::number(fallback)).toInt(&valid);
    if (!valid || value < minimum || value > maximum) throw Error("invalid Redis configuration");
    return value;
}
}  // namespace

QByteArray encodeCommand(const QVector<QByteArray>& parts) {
    QByteArray wire = "*" + QByteArray::number(parts.size()) + "\r\n";
    for (const auto& part : parts) {
        wire += "$" + QByteArray::number(part.size()) + "\r\n" + part + "\r\n";
    }
    return wire;
}

std::optional<Reply> parseReply(const QByteArray& wire, int* consumed) {
    if (wire.size() > kMaxReply) throw Error("RESP response exceeds limit");
    int position = 0;
    Reply reply;
    if (!readReply(wire, position, reply, 0)) return std::nullopt;
    *consumed = position;
    return reply;
}

Config Config::fromEnvironment() {
    Config result;
    result.host = qEnvironmentVariable("GAMENOTIFY_REDIS_HOST", "127.0.0.1");
    result.port = static_cast<quint16>(environmentInt("GAMENOTIFY_REDIS_PORT", 6379, 1, 65535));
    result.password = qgetenv("GAMENOTIFY_REDIS_PASSWORD");
    result.database = environmentInt("GAMENOTIFY_REDIS_DB", 0, 0, 15);
    result.timeoutMs = environmentInt("GAMENOTIFY_REDIS_TIMEOUT_MS", 500, 50, 5000);
    result.key = qEnvironmentVariable("GAMENOTIFY_REDIS_KEY",
        "gamenotify:" + qEnvironmentVariable("GAMENOTIFY_DB_NAME", "gamenotify") + ":due").toUtf8();
    if (result.key.isEmpty() || result.key.size() > 200) throw Error("invalid Redis key");
    return result;
}

void Client::connect() {
    socket_.abort();
    socket_.connectToHost(config_.host, config_.port);
    if (!socket_.waitForConnected(config_.timeoutMs)) {
        socket_.abort();
        throw Error("Redis connection failed");
    }
    if (!config_.password.isEmpty()) command({"AUTH", config_.password});
    if (config_.database != 0) command({"SELECT", QByteArray::number(config_.database)});
    const Reply pong = command({"PING"});
    if (pong.type != '+' || pong.value != "PONG") throw Error("invalid Redis PING response");
}

void Client::close() { socket_.abort(); }

Reply Client::command(const QVector<QByteArray>& parts) {
    ++commands_;
    QElapsedTimer deadline;
    deadline.start();
    auto remaining = [&] { return config_.timeoutMs - static_cast<int>(deadline.elapsed()); };
    try {
        if (socket_.state() != QAbstractSocket::ConnectedState ||
            socket_.write(encodeCommand(parts)) < 0) throw Error("Redis send failed");
        while (socket_.bytesToWrite() > 0) {
            const int left = remaining();
            if (left <= 0 || !socket_.waitForBytesWritten(left)) throw Error("Redis send timed out");
        }
        QByteArray wire;
        while (true) {
            wire += socket_.readAll();
            int consumed = 0;
            const auto reply = parseReply(wire, &consumed);
            if (reply) {
                if (consumed != wire.size()) throw Error("unexpected trailing RESP data");
                if (reply->type == '-') throw Error("Redis command rejected");
                return *reply;
            }
            const int left = remaining();
            if (left <= 0 || !socket_.waitForReadyRead(left)) throw Error("Redis read timed out");
        }
    } catch (...) {
        socket_.abort();
        throw;
    }
}
}  // namespace gamenotify::redis
