#include "business/notice_input.h"

#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonObject>

#include <iostream>

using gamenotify::business::CreateNoticeInput;
using gamenotify::business::InputError;
using gamenotify::business::parseCreateNotice;

namespace {

int failures = 0;

void expect(bool condition, const char* name) {
    if (!condition) {
        ++failures;
        std::cerr << "FAIL " << name << '\n';
    }
}

template <typename Action>
void expectInvalid(Action action, const char* name) {
    try {
        action();
        expect(false, name);
    } catch (const InputError&) {
        expect(true, name);
    }
}

}  // namespace

int main(int argc, char* argv[]) {
    QCoreApplication app(argc, argv);
    const QDateTime now = QDateTime::fromString(QStringLiteral("2026-09-27T12:00:00.000Z"), Qt::ISODateWithMs);
    QJsonObject request{
        {QStringLiteral("request_id"), QStringLiteral("550e8400-e29b-41d4-a716-446655440000")},
        {QStringLiteral("title"), QStringLiteral("活动提醒")},
        {QStringLiteral("body"), QStringLiteral("今晚开始")},
        {QStringLiteral("execute_at"), QStringLiteral("2026-09-27T12:00:00.000Z")},
        {QStringLiteral("player_ids"), QJsonArray{1002, 1001, 1001}}
    };
    const CreateNoticeInput first = parseCreateNotice(request, now);
    expect(first.playerIds.size() == 2 && first.playerIds.at(0) == 1001, "target normalization");
    expect(first.requestHashHex.size() == 64, "SHA-256 digest");

    request[QStringLiteral("player_ids")] = QJsonArray{1001, 1002};
    const CreateNoticeInput reordered = parseCreateNotice(request, now);
    expect(first.requestHashHex == reordered.requestHashHex, "target order does not change request hash");
    request[QStringLiteral("body")] = QStringLiteral("明晚开始");
    expect(first.requestHashHex != parseCreateNotice(request, now).requestHashHex,
           "changed content changes request hash");

    request[QStringLiteral("request_id")] = QStringLiteral("bad");
    expectInvalid([&] { parseCreateNotice(request, now); }, "reject invalid UUID");
    request[QStringLiteral("request_id")] = first.requestId;
    request[QStringLiteral("execute_at")] = QStringLiteral("2026-11-01T12:00:00.000Z");
    expectInvalid([&] { parseCreateNotice(request, now); }, "reject beyond 30 days");
    request[QStringLiteral("execute_at")] = QStringLiteral("2026-09-27 12:00:00");
    expectInvalid([&] { parseCreateNotice(request, now); }, "reject timezone-free time");
    request[QStringLiteral("execute_at")] = QStringLiteral("2026-09-27T12:00:00.000Z");
    request[QStringLiteral("player_ids")] = QJsonArray{0};
    expectInvalid([&] { parseCreateNotice(request, now); }, "reject zero player ID");
    QJsonArray repeatedTargets;
    for (int index = 0; index < 101; ++index) repeatedTargets.append(1001);
    request[QStringLiteral("player_ids")] = repeatedTargets;
    expect(parseCreateNotice(request, now).playerIds.size() == 1,
           "deduplicate before enforcing unique target limit");

    if (failures == 0) std::cout << "PASS notice input validation and canonical request hash\n";
    return failures == 0 ? 0 : 1;
}
