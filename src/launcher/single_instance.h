#pragma once
#include "app_version.h"
#include <QLocalServer>
#include <QLockFile>
#include <QObject>
#include <memory>

namespace gamenotify::launcher {
class SingleInstance : public QObject {
    Q_OBJECT
public:
    enum Result { Primary, Activated, Unavailable, DifferentVersion };
    explicit SingleInstance(QObject* parent = nullptr) : QObject(parent) {}
    Result acquire(const QString& preferenceDirectory, quint16 port,
                   const QString& version = QString::fromLatin1(kApplicationVersion));
signals:
    void activationRequested();
private:
    QLocalServer server_;
    std::unique_ptr<QLockFile> lock_;
};
} // namespace gamenotify::launcher
