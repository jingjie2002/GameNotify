#include "business/scheduled_time.h"

#include <QSet>

#include <algorithm>

namespace gamenotify::business {

QVector<QDateTime> scheduledInstants(const QDate& date, const QTime& time, const QTimeZone& zone) {
    const QDateTime civil(date, time, Qt::UTC);
    if (!civil.isValid() || !zone.isValid()) return {};
    const auto start = civil.addDays(-2);
    const auto end = civil.addDays(2);
    // Qt 5 on Windows can compute these offsets even when it exposes no transition list.
    QSet<int> offsets{zone.offsetFromUtc(start), zone.offsetFromUtc(civil), zone.offsetFromUtc(end)};
    for (const auto& transition : zone.transitions(start, end)) offsets.insert(transition.offsetFromUtc);

    QVector<QDateTime> instants;
    for (const auto offset : offsets) {
        const auto instant = civil.addSecs(-offset);
        const auto local = instant.toTimeZone(zone);
        if (local.date() == date && local.time() == time) instants.append(instant);
    }
    std::sort(instants.begin(), instants.end());
    return instants;
}

}  // namespace gamenotify::business
