#pragma once

#include <QJsonObject>

namespace gamenotify::server {

QJsonObject handleRequest(const QJsonObject& request);

}  // namespace gamenotify::server
