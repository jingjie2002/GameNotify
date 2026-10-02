#pragma once

#include <QJsonObject>
#include "auth/sessions.h"

namespace gamenotify::server {

bool validEnvelope(const QJsonObject& request);
QJsonObject handleRequest(const QJsonObject& request, const QJsonObject& schedulerStats,
                         auth::Sessions& sessions, quint64 connectionId, quint64 generation);

}  // namespace gamenotify::server
