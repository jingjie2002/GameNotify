#pragma once
#include "launcher/runtime_config.h"
#include "launcher/icon.h"
#include "launcher/service_job.h"
#include "protocol/frame.h"
#include <QElapsedTimer>
#include <QObject>
#include <QPointer>
#include <QProcess>
#include <QSystemTrayIcon>
#include <QTcpSocket>
#include <QTimer>

class QAction;
class QMenu;
namespace gamenotify::desktop { class FluentWindow; }

namespace gamenotify::launcher {
class DesktopRuntime : public QObject {
    Q_OBJECT
public:
    enum State { Idle, Probing, Starting, Ready, Failed, Stopping, Stopped };
    DesktopRuntime(ClientConfig config, desktop::FluentWindow* window, bool allowTray = true, QObject* parent = nullptr);
    ~DesktopRuntime() override;
    void start();
    void present();
    void requestExit(bool confirm = true);
    State state() const { return state_; }
    bool ownsService() const { return owned_ && process_.state() != QProcess::NotRunning; }
    qint64 servicePid() const { return process_.processId(); }
    bool trayAvailable() const { return trayAvailable_; }
signals:
    void ready(bool owned);
    void startupFailed(const QString& message);
    void exitReady();
private:
    void probe();
    void probeComplete(bool connected, bool matching, const QString& instance = {});
    void launch();
    void fail(const QString& message);
    void changeState(State state, const QString& text, bool error = false);
    void handleClose();
    void signalOwnedStop();
    void closeStopEvent();
    void finishExit();
    void recoverConnection();
    ClientConfig config_;
    QPointer<desktop::FluentWindow> window_;
    QProcess process_;
    ServiceJob serviceJob_;
    QTcpSocket probeSocket_;
    protocol::FrameDecoder decoder_;
    QTimer probeTimeout_, retryTimer_, killTimer_, exitPoll_, recoveryTimer_;
    QElapsedTimer startupClock_;
    QSystemTrayIcon tray_;
    QMenu* menu_ = nullptr;
    QAction* retryAction_ = nullptr;
    State state_ = Idle;
    bool owned_ = false, probeActive_ = false, probeConnected_ = false, trayAvailable_ = false, closing_ = false;
    bool wasReady_ = false, recovering_ = false;
    int recoveryAttempts_ = 0;
    QString instanceId_, probeRequest_, stopEventName_, statusText_;
    void* stopEvent_ = nullptr;
};
} // namespace gamenotify::launcher
