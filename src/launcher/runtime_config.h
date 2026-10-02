#pragma once
#include <QProcessEnvironment>
#include <QString>

namespace gamenotify::launcher {
struct ClientConfig {
    quint16 port = 45832;
    bool startLocalService = true;
    QString applicationDirectory;
    QString serviceExecutable;
    QString serviceConfig;
};

// These files are deliberately separate: a client-only installation has no DB secrets.
bool loadClientConfig(const QString& applicationDirectory, const QString& explicitFile,
                      ClientConfig* result, QString* error);
bool serviceEnvironment(const ClientConfig& config, QProcessEnvironment* result, QString* error);
void removeServerSecretsFromClientEnvironment();
} // namespace gamenotify::launcher
