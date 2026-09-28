#pragma once

#include <QJsonObject>

namespace gamenotify::server {

QJsonObject handleRequest(const QJsonObject& request, const QJsonObject& schedulerStats = {});

}  // namespace gamenotify::server
