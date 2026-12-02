#pragma once

#include "redis/client.h"

#include <QJsonObject>
#include <condition_variable>
#include <mutex>
#include <thread>

namespace gamenotify::server {

class Scheduler {
public:
    Scheduler();
    ~Scheduler();
    void start(quint16 port);
    void stop();
    void hint(const QJsonObject& notice);
    QJsonObject stats() const;

private:
    struct Hint { quint64 id; qint64 score; bool scheduled; };
    void run();
    QString configuredMode_;
    quint16 port_ = 0;
    redis::Config redisConfig_;
    int tickMs_ = 1000;
    int syncMs_ = 5000;
    int retryMs_ = 2000;
    mutable std::mutex mutex_;
    std::condition_variable wake_;
    std::thread thread_;
    bool stop_ = false;
    QVector<Hint> hints_;
    QJsonObject stats_;
};
}  // namespace gamenotify::server
