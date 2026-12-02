#include "server/service_log.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMutex>
#include <QStandardPaths>

namespace gamenotify::server {

void logServiceEvent(quint16 port, const QString& message) {
    auto root = qEnvironmentVariable("GAMENOTIFY_PREFS_DIR");
    if (root.isEmpty()) root = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    if (root.isEmpty()) return;
    const QDir directory(QDir(root).filePath("logs"));
    const auto record = (QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs) + " " + message + "\n").toUtf8();
    const auto file = directory.filePath(QStringLiteral("service-%1.log").arg(port));
    constexpr int logBytes = 128 * 1024;

    static QMutex mutex;
    const QMutexLocker lock(&mutex);
    if (!QDir().mkpath(directory.path())) return;
    if (QFileInfo(file).size() > logBytes - record.size()) {
        const auto previous = file + ".1";
        if (QFile::exists(previous) && !QFile::remove(previous)) return;
        if (!QFile::rename(file, previous)) return;
    }
    QFile output(file);
    if (output.open(QIODevice::WriteOnly | QIODevice::Append)) output.write(record);
}

}  // namespace gamenotify::server
