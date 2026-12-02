#include "launcher/desktop_runtime.h"
#include "desktop/fluent_window.h"
#include "auth/password.h"
#include <QAction>
#include <QApplication>
#include <QEvent>
#include <QFileInfo>
#include <QHostAddress>
#include <QJsonDocument>
#include <QMenu>
#include <QMessageBox>
#include <QPainter>
#include <QUuid>
#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace gamenotify::launcher {
namespace {
QString uuid() { return QUuid::createUuid().toString(QUuid::WithoutBraces); }
}

DesktopRuntime::DesktopRuntime(ClientConfig config, desktop::FluentWindow* window, bool allowTray, QObject* parent)
    : QObject(parent), config_(std::move(config)), window_(window) {
    window_->setWindowIcon(applicationIcon());
    window_->enableManagedRuntime([this]{start();}, [this]{handleClose();});
    connect(window_, &desktop::FluentWindow::connectionLost, this, [this]{
        if(closing_)return;
        if(state_==Failed){if(window_)window_->setLaunchStatus(statusText_,true);return;}
        if(state_==Starting||state_==Probing)return;
        if(wasReady_)recoverConnection();else fail(QStringLiteral("通知服务连接失败，请检查服务后重试。"));
    });
    connect(window_, &desktop::FluentWindow::connectionReady, this, [this]{
        if(closing_||state_==Failed)return;
        recoveryTimer_.stop();recoveryAttempts_=0;recovering_=false;wasReady_=true;
        if(window_)window_->setRetryAvailable(false);
    });
    connect(window_, &desktop::FluentWindow::connectionRejected, this, [this](const QString& message){if(!closing_)fail(message);});
    trayAvailable_ = allowTray && QSystemTrayIcon::isSystemTrayAvailable();
    menu_ = new QMenu;menu_->setObjectName("trayMenu");
    auto* show = menu_->addAction(QStringLiteral("打开 GameNotify")); show->setObjectName("trayShow");
    connect(show, &QAction::triggered, this, &DesktopRuntime::present);
    retryAction_ = menu_->addAction(QStringLiteral("重试")); retryAction_->setObjectName("trayReconnect");retryAction_->setVisible(false);
    connect(retryAction_, &QAction::triggered, this, &DesktopRuntime::start);
    menu_->addSeparator();
    auto* quit = menu_->addAction(QStringLiteral("退出应用")); quit->setObjectName("trayExit");
    connect(quit, &QAction::triggered, this, [this]{requestExit();});
    tray_.setIcon(applicationIcon()); tray_.setContextMenu(menu_); tray_.setToolTip(QStringLiteral("GameNotify · 正在启动"));
    connect(&tray_, &QSystemTrayIcon::activated, this, [this](QSystemTrayIcon::ActivationReason reason){if(reason==QSystemTrayIcon::Trigger||reason==QSystemTrayIcon::DoubleClick)present();});
    if (trayAvailable_) tray_.show();

    probeSocket_.setReadBufferSize(2*1024*1024);
    probeTimeout_.setSingleShot(true); retryTimer_.setSingleShot(true); killTimer_.setSingleShot(true);
    recoveryTimer_.setSingleShot(true);
    connect(&recoveryTimer_, &QTimer::timeout, this, [this]{if(!closing_){startupClock_.restart();probe();}});
    exitPoll_.setInterval(25);connect(&exitPoll_, &QTimer::timeout, this, &DesktopRuntime::finishExit);
    connect(&retryTimer_, &QTimer::timeout, this, &DesktopRuntime::probe);
    connect(&probeTimeout_, &QTimer::timeout, this, [this]{probeComplete(probeSocket_.state()==QTcpSocket::ConnectedState,false);});
    connect(&probeSocket_, &QTcpSocket::connected, this, [this]{
        probeConnected_=true;
        probeRequest_=uuid();
        const QJsonObject request{{"request_id",probeRequest_},{"op","hello"},{"data",QJsonObject{}}};
        probeSocket_.write(protocol::encodeFrame(QJsonDocument(request).toJson(QJsonDocument::Compact)));
    });
    connect(&probeSocket_, QOverload<QAbstractSocket::SocketError>::of(&QTcpSocket::error), this,
            [this](QAbstractSocket::SocketError){if(probeActive_)probeComplete(probeConnected_,false);});
    connect(&probeSocket_, &QTcpSocket::readyRead, this, [this]{
        QString error;
        if (!decoder_.append(probeSocket_.readAll(),&error)) {probeComplete(true,false);return;}
        const auto wire=decoder_.take(&error);
        if (!error.isEmpty()) {probeComplete(true,false);return;}
        if (!wire) return;
        QJsonParseError parse;
        const auto reply=QJsonDocument::fromJson(*wire,&parse).object();
        const auto data=reply.value("data").toObject();
        const bool valid=parse.error==QJsonParseError::NoError&&reply.value("ok").toBool()&&
            reply.value("request_id")==probeRequest_&&data.value("server")=="GameNotify"&&data.value("protocol_version").toInt()==2;
        if(valid&&(!data.value("account_flows").toBool()||data.value("account_management_version").toInt()!=2||data.value("password_min_length").toInt()!=auth::kMinimumPasswordCharacters)){
            fail(QStringLiteral("检测到旧版本通知服务。请完全退出旧版 GameNotify 和它的服务，再点击重试。"));return;
        }
        probeComplete(true,valid,data.value("instance_id").toString());
    });
    connect(&process_, &QProcess::readyReadStandardOutput, this, [this]{process_.readAllStandardOutput();});
    connect(&process_, &QProcess::readyReadStandardError, this, [this]{process_.readAllStandardError();}); // Never relay database diagnostics or secrets.
    connect(&process_, &QProcess::started, this, [this]{if(!closing_)probe();else signalOwnedStop();});
    connect(&process_, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error){
        if(error!=QProcess::FailedToStart)return;
        serviceJob_.clear();closeStopEvent();owned_=false;
        if(closing_)finishExit();
        else fail(QStringLiteral("通知服务无法启动。请使用完整运行目录，检查 service 下的程序与依赖文件。"));
    });
    connect(&process_, QOverload<int,QProcess::ExitStatus>::of(&QProcess::finished), this, [this](int code,QProcess::ExitStatus){
        killTimer_.stop();closeStopEvent();owned_=false;
        if(closing_){finishExit();return;}
        serviceJob_.clear();
        if(state_==Failed)return;
        if(wasReady_&&code!=20&&code!=21&&code!=23){recoverConnection();return;}
        if(code==20)fail(QStringLiteral("数据库无法连接。请检查 MySQL 是否运行，以及服务目录中的数据库配置。"));
        else if(code==21)fail(QStringLiteral("数据库结构未准备好。请检查 005、006 迁移及运行账号权限。"));
        else if(code==23)fail(QStringLiteral("尚未创建管理员。请按发行说明使用本机账号工具创建，然后重试。"));
        else fail(QStringLiteral("通知服务已停止或启动失败。可以检查配置后点击重试；已有通知将在恢复后继续处理。"));
    });
    connect(&killTimer_, &QTimer::timeout, this, [this]{serviceJob_.terminate();if(ownsService())process_.kill();});
#ifdef Q_OS_WIN
    process_.setCreateProcessArgumentsModifier([this](QProcess::CreateProcessArguments* args){serviceJob_.configure(args);});
#endif
}

DesktopRuntime::~DesktopRuntime() {
    closing_=true;QObject::disconnect(&process_,nullptr,this,nullptr);
    recoveryTimer_.stop();probeActive_=false;probeSocket_.abort();retryTimer_.stop();probeTimeout_.stop();
    if(ownsService()){signalOwnedStop();if(!process_.waitForFinished(1500)){process_.kill();process_.waitForFinished(1500);}}
    serviceJob_.clear();exitPoll_.stop();
    closeStopEvent();tray_.hide();delete menu_;
    if(window_)window_->enableManagedRuntime({},{});
}
void DesktopRuntime::changeState(State value,const QString& text,bool error) {
    state_=value;statusText_=text;retryAction_->setEnabled(!closing_&&value!=Starting&&value!=Probing);retryAction_->setVisible(value==Failed);
    tray_.setToolTip(QStringLiteral("GameNotify · ")+text);
    if(window_)window_->setLaunchStatus(text,error);
    if(window_)window_->setRetryAvailable(value==Failed);
}
void DesktopRuntime::start() {
    if(closing_||state_==Starting||state_==Probing)return;
    if(process_.state()!=QProcess::NotRunning&&state_==Failed)return;
    recoveryTimer_.stop();recoveryAttempts_=0;recovering_=false;wasReady_=false;
    startupClock_.restart();
    changeState(Probing,QStringLiteral("正在检查本机通知服务…"));probe();
}
void DesktopRuntime::recoverConnection() {
    if(closing_||state_==Failed||recoveryTimer_.isActive())return;
    probeActive_=false;probeTimeout_.stop();retryTimer_.stop();probeSocket_.abort();
    recovering_=true;
    if(recoveryAttempts_>=3){fail(QStringLiteral("自动恢复连接失败，请检查服务和数据库后点击重试。"));return;}
    const int delay=1000<<recoveryAttempts_++;
    changeState(Probing,QStringLiteral("连接中断，正在自动恢复（%1/3）…").arg(recoveryAttempts_));
    recoveryTimer_.start(delay);
}
void DesktopRuntime::probe() {
    if(closing_||probeActive_)return;
    probeSocket_.abort();probeActive_=true;probeConnected_=false;decoder_=protocol::FrameDecoder{};probeRequest_.clear();probeTimeout_.start(2500);
    probeSocket_.connectToHost(QHostAddress::LocalHost,config_.port);
}
void DesktopRuntime::probeComplete(bool connected,bool matching,const QString& instance) {
    if(!probeActive_||closing_)return;
    probeActive_=false;probeTimeout_.stop();probeSocket_.abort();
    if(matching){
        if(!owned_&&config_.startLocalService){fail(QStringLiteral("已有独立运行的通知服务。请先退出它，再重新打开本机完整程序，以确保关闭窗口时后台一起退出。"));return;}
        if(owned_&&instance!=instanceId_){fail(QStringLiteral("端口上的服务与本次启动不一致。请检查端口配置后重试。"));return;}
        changeState(Ready,owned_?QStringLiteral("本地服务由本应用管理；关闭窗口会退出应用并停止后台服务。"):
            QStringLiteral("已连接现有通知服务；退出应用后该服务继续运行。"));
        if(window_)window_->connectToServer(config_.port);
        emit ready(owned_);return;
    }
    if(connected){fail(QStringLiteral("该端口未响应有效的 GameNotify 协议。请检查 server_port，或关闭占用端口的其他程序。"));return;}
    if(owned_){
        if(startupClock_.elapsed()>=20000){fail(QStringLiteral("本地服务启动超时。请检查数据库、配置和运行文件后重试。"));return;}
        retryTimer_.start(350);return;
    }
    if(!config_.startLocalService){
        if(recovering_){recoverConnection();return;}
        fail(QStringLiteral("通知服务尚未启动。此目录仅连接已有本机服务，请先启动服务后重试。"));return;
    }
    launch();
}
void DesktopRuntime::launch() {
    if(!QFileInfo::exists(config_.serviceExecutable)){fail(QStringLiteral("服务程序缺失。请使用完整本地运行包，或设置仅连接模式。"));return;}
    QProcessEnvironment environment;QString error;
    if(!serviceEnvironment(config_,&environment,&error)){fail(error);return;}
    if(!serviceJob_.prepare()){fail(QStringLiteral("无法创建后台进程退出保护。请检查系统环境后重新打开。"));return;}
    instanceId_=uuid();stopEventName_="Local\\GameNotify-stop-"+uuid();
#ifdef Q_OS_WIN
    stopEvent_=CreateEventW(nullptr,TRUE,FALSE,reinterpret_cast<LPCWSTR>(stopEventName_.utf16()));
    if(!stopEvent_){serviceJob_.clear();fail(QStringLiteral("无法建立本地服务退出通道，请检查当前用户权限。"));return;}
#endif
    environment.insert("GAMENOTIFY_INSTANCE_ID",instanceId_);
    process_.setProcessEnvironment(environment);
    process_.setWorkingDirectory(QFileInfo(config_.serviceExecutable).absolutePath());
    changeState(Starting,QStringLiteral("正在启动本地服务并检查数据库…"));owned_=true;
    process_.start(config_.serviceExecutable,{QString::number(config_.port),"--stop-event",stopEventName_,"--parent-pid",QString::number(QCoreApplication::applicationPid())});
}
void DesktopRuntime::signalOwnedStop() {
#ifdef Q_OS_WIN
    if(owned_&&stopEvent_)SetEvent(static_cast<HANDLE>(stopEvent_));
#endif
}
void DesktopRuntime::closeStopEvent() {
#ifdef Q_OS_WIN
    if(stopEvent_){CloseHandle(static_cast<HANDLE>(stopEvent_));stopEvent_=nullptr;}
#endif
}
void DesktopRuntime::fail(const QString& message) {
    recoveryTimer_.stop();probeActive_=false;probeTimeout_.stop();retryTimer_.stop();probeSocket_.abort();
    changeState(Failed,message,true);
    if(ownsService()){signalOwnedStop();killTimer_.start(5000);}else{owned_=false;closeStopEvent();serviceJob_.clear();}
    emit startupFailed(message);
}
void DesktopRuntime::present() {
    if(!window_||closing_)return;
    window_->setWindowState(window_->windowState()&~Qt::WindowMinimized);
    window_->show();window_->raise();window_->activateWindow();
}
void DesktopRuntime::handleClose() {
    if(closing_)return;
    requestExit(false);
}
void DesktopRuntime::requestExit(bool confirm) {
    if(closing_)return;
    if(confirm&&window_){
        present();
        const QString text=ownsService()?QStringLiteral("退出应用会停止本次启动的通知服务；未到期任务将在下次启动后继续。退出会清除本次登录与未保存草稿。"):
            QStringLiteral("确认退出 GameNotify？已有通知服务继续运行；退出会清除本次登录与未保存草稿。");
        QMessageBox box(QMessageBox::Question,QStringLiteral("退出应用"),text,QMessageBox::Yes|QMessageBox::No,window_);
        box.setObjectName("exitConfirm");box.setButtonText(QMessageBox::Yes,QStringLiteral("退出"));box.setButtonText(QMessageBox::No,QStringLiteral("返回"));box.setDefaultButton(QMessageBox::No);
        if(box.exec()!=QMessageBox::Yes)return;
    }
    closing_=true;recoveryTimer_.stop();probeActive_=false;probeSocket_.abort();retryTimer_.stop();probeTimeout_.stop();
    changeState(Stopping,QStringLiteral("正在保存并退出…"));tray_.hide();
    if(window_)window_->setEnabled(false);
    if(owned_&&process_.state()!=QProcess::NotRunning){signalOwnedStop();killTimer_.start(5000);}
    else finishExit();
}
void DesktopRuntime::finishExit() {
    if(!closing_||state_==Stopped||process_.state()!=QProcess::NotRunning)return;
    if(!serviceJob_.empty()){serviceJob_.terminate();exitPoll_.start();return;}
    exitPoll_.stop();killTimer_.stop();serviceJob_.clear();closeStopEvent();owned_=false;
    if(window_)window_->hide();
    changeState(Stopped,QStringLiteral("已退出"));emit exitReady();
}
} // namespace gamenotify::launcher
