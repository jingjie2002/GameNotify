#include "business/notice_input.h"

#include <QCryptographicHash>
#include <QJsonArray>
#include <QRegularExpression>
#include <QStringList>

#include <algorithm>
#include <cmath>
#include <limits>

namespace gamenotify::business {

namespace {

void addPart(QByteArray& result, const QByteArray& part) {
    result += QByteArray::number(part.size());
    result += ':';
    result += part;
}

quint64 parsePlayerId(const QJsonValue& value) {
    if (value.isString()) {
        const QString raw = value.toString();
        if (!QRegularExpression(QStringLiteral("^[1-9][0-9]*$")).match(raw).hasMatch()) {
            throw InputError("player_ids must contain positive decimal IDs");
        }
        bool ok = false;
        const quint64 id = raw.toULongLong(&ok);
        if (!ok || id == 0) throw InputError("player ID is out of range");
        return id;
    }
    if (value.isDouble()) {
        const double number = value.toDouble();
        constexpr double kMaxExactJsonInteger = 9007199254740991.0;
        if (!std::isfinite(number) || number < 1 || number > kMaxExactJsonInteger ||
            std::floor(number) != number) {
            throw InputError("numeric player ID must be an exact positive integer");
        }
        return static_cast<quint64>(number);
    }
    throw InputError("player_ids must contain numbers or decimal strings");
}

}  // namespace

QString canonicalRequestId(const QString& value) {
    static const QRegularExpression uuidPattern(
        QStringLiteral("^[0-9a-f]{8}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{12}$"));
    const auto id = value.toLower();
    if (!uuidPattern.match(id).hasMatch()) throw InputError("invalid request_id UUID");
    return id;
}

CreateNoticeInput parseCreateNotice(const QJsonObject& object, const QDateTime& nowUtc) {
    const QStringList allowed = {QStringLiteral("request_id"), QStringLiteral("title"),
                                 QStringLiteral("body"), QStringLiteral("execute_at"),
                                 QStringLiteral("player_ids")};
    for (auto it = object.constBegin(); it != object.constEnd(); ++it) {
        if (!allowed.contains(it.key())) throw InputError("unknown create field");
    }
    if (!object.value(QStringLiteral("request_id")).isString() ||
        !object.value(QStringLiteral("title")).isString() ||
        !object.value(QStringLiteral("body")).isString() ||
        !object.value(QStringLiteral("execute_at")).isString() ||
        !object.value(QStringLiteral("player_ids")).isArray()) {
        throw InputError("create requires request_id, title, body, execute_at and player_ids");
    }

    CreateNoticeInput input;
    input.requestId = canonicalRequestId(object.value(QStringLiteral("request_id")).toString());

    input.title = object.value(QStringLiteral("title")).toString();
    input.body = object.value(QStringLiteral("body")).toString();
    if (input.title.trimmed().isEmpty() || input.title.toUcs4().size() > 120) {
        throw InputError("title must contain 1 to 120 Unicode characters");
    }
    if (input.body.trimmed().isEmpty() || input.body.toUtf8().size() > 4096) {
        throw InputError("body must contain 1 to 4096 UTF-8 bytes");
    }

    const QString when = object.value(QStringLiteral("execute_at")).toString();
    if (!QRegularExpression(QStringLiteral("^[0-9]{4}-[0-9]{2}-[0-9]{2}T[0-9]{2}:[0-9]{2}:[0-9]{2}\\.[0-9]{3}Z$"))
             .match(when).hasMatch()) {
        throw InputError("execute_at must be YYYY-MM-DDTHH:mm:ss.mmmZ");
    }
    input.executeAtUtc = QDateTime::fromString(when, Qt::ISODateWithMs);
    if (!input.executeAtUtc.isValid() || input.executeAtUtc.offsetFromUtc() != 0 ||
        input.executeAtUtc.date().year() < 1000) {
        throw InputError("invalid UTC execute_at");
    }
    input.executeAtUtc = input.executeAtUtc.toUTC();
    if (input.executeAtUtc > nowUtc.toUTC().addDays(30)) {
        throw InputError("execute_at may be at most 30 days in the future");
    }

    const QJsonArray targets = object.value(QStringLiteral("player_ids")).toArray();
    if (targets.isEmpty() || targets.size() > 1000) {
        throw InputError("player_ids must contain 1 to 1000 input entries");
    }
    for (const QJsonValue& value : targets) input.playerIds.append(parsePlayerId(value));
    std::sort(input.playerIds.begin(), input.playerIds.end());
    input.playerIds.erase(std::unique(input.playerIds.begin(), input.playerIds.end()),
                          input.playerIds.end());
    if (input.playerIds.size() > 100) {
        throw InputError("player_ids may contain at most 100 unique targets");
    }

    QByteArray canonical;
    addPart(canonical, input.title.toUtf8());
    addPart(canonical, input.body.toUtf8());
    addPart(canonical, input.executeAtUtc.toString(QStringLiteral("yyyy-MM-ddTHH:mm:ss.zzz'Z'")).toUtf8());
    addPart(canonical, QByteArray::number(input.playerIds.size()));
    for (quint64 id : input.playerIds) addPart(canonical, QByteArray::number(id));
    input.requestHashHex = QCryptographicHash::hash(canonical, QCryptographicHash::Sha256).toHex();
    return input;
}

QString mysqlUtc(const QDateTime& value) {
    return value.toUTC().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss.zzz000"));
}

}  // namespace gamenotify::business
