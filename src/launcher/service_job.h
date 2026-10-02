#pragma once
#include <QProcess>
#include <memory>

namespace gamenotify::launcher {
// The application owns the only inheritable-free handle; Windows also cleans up on a crash.
class ServiceJob {
public:
    ServiceJob();
    ~ServiceJob();
    bool prepare();
#ifdef Q_OS_WIN
    void configure(QProcess::CreateProcessArguments* arguments);
#endif
    bool empty() const;
    void terminate();
    void clear();
private:
    struct State;
    std::unique_ptr<State> state_;
};
}
