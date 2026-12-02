#pragma once

#include <QString>

namespace gamenotify::server {

void logServiceEvent(quint16 port, const QString& message);

}  // namespace gamenotify::server
