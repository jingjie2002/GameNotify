#pragma once

#include <QDateTime>
#include <QTimeZone>
#include <QVector>

namespace gamenotify::business {

// Return the UTC instants represented by a civil time. A missing or repeated hour has zero or two.
QVector<QDateTime> scheduledInstants(const QDate& date, const QTime& time, const QTimeZone& zone);

}  // namespace gamenotify::business
