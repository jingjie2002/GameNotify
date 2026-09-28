#include "redis/client.h"

#include <QCoreApplication>
#include <iostream>

int main(int argc, char* argv[]) {
    QCoreApplication app(argc, argv);
    using namespace gamenotify::redis;
    int consumed = 0;
    if (encodeCommand({"ZADD", "key", "1", "42"}) !=
        "*4\r\n$4\r\nZADD\r\n$3\r\nkey\r\n$1\r\n1\r\n$2\r\n42\r\n") return 1;
    const QByteArray wire = "*2\r\n$2\r\n42\r\n$2\r\n43\r\n";
    for (int length = 0; length < wire.size(); ++length) {
        if (parseReply(wire.left(length), &consumed)) return 1;
    }
    const auto reply = parseReply(wire, &consumed);
    if (!reply || consumed != wire.size() || reply->elements.size() != 2 ||
        reply->elements.at(1).value != "43") return 1;
    if (!parseReply("$-1\r\n", &consumed) || !parseReply("-WRONGTYPE\r\n", &consumed)) return 1;
    for (const QByteArray bad : {QByteArray("$1048577\r\n"), QByteArray("$x\r\n"),
                               QByteArray("$1\r\nx!!"), QByteArray(1048577, 'a')}) {
        try { parseReply(bad, &consumed); return 1; } catch (const Error&) {}
    }
    std::cout << "PASS RESP commands, split arrays, nulls, errors and limits\n";
    return 0;
}
