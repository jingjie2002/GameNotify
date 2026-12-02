#pragma once

#include <QByteArray>
#include <QDateTime>
#include <QJsonObject>
#include <QString>
#include <QVector>

#include <stdexcept>

namespace gamenotify::business {

class InputError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

struct CreateNoticeInput {
    QString requestId;
    QString title;
    QString body;
    QDateTime executeAtUtc;
    QVector<quint64> playerIds;
    QByteArray requestHashHex;
};

CreateNoticeInput parseCreateNotice(const QJsonObject& object,
                                    const QDateTime& nowUtc = QDateTime::currentDateTimeUtc());
QString canonicalRequestId(const QString& value);
QString mysqlUtc(const QDateTime& value);

}  // namespace gamenotify::business
