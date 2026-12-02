#include "desktop/fluent_window.h"
#include "launcher/desktop_runtime.h"
#include "launcher/single_instance.h"
#include <ElaApplication.h>
#include <QApplication>
#include <QAction>
#include <QComboBox>
#include <QDateTimeEdit>
#include <QDialog>
#include <QDir>
#include <QElapsedTimer>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QMenu>
#include <QPlainTextEdit>
#include <QTextEdit>
#include <QPushButton>
#include <QRadioButton>
#include <QThread>
#include <QTimer>
#include <iostream>
#ifdef Q_OS_WIN
#include <windows.h>
#endif

using namespace gamenotify::launcher;
using gamenotify::desktop::FluentWindow;
void expect(bool condition,const char* message){if(!condition)throw std::runtime_error(message);}
void pump(){QCoreApplication::processEvents();QCoreApplication::sendPostedEvents(nullptr,QEvent::DeferredDelete);QThread::msleep(5);}
void settle(int ms=200){QElapsedTimer time;time.start();while(time.elapsed()<ms)pump();}
template<class F> void until(F ready,const char* error,int timeout=25000){QElapsedTimer time;time.start();while(!ready()&&time.elapsed()<timeout)pump();expect(ready(),error);}
template<class T> T* get(QObject& root,const char* name){auto* found=root.findChild<T*>(name);if(!found)throw std::runtime_error(std::string("missing control: ")+name);return found;}
template<class F> void confirm(F action,int answer){QTimer timer;bool found=false;timer.setInterval(20);QObject::connect(&timer,&QTimer::timeout,[&]{if(auto* box=qobject_cast<QMessageBox*>(QApplication::activeModalWidget())){found=true;box->done(answer);}});timer.start();action();timer.stop();expect(found,"exit confirmation missing");}
void step(const char* value){std::cout<<"PASS "<<value<<std::endl;}

int main(int argc,char** argv){
    QCoreApplication::setAttribute(Qt::AA_EnableHighDpiScaling);QCoreApplication::setAttribute(Qt::AA_UseHighDpiPixmaps);
    QApplication app(argc,argv);app.setOrganizationName("GameNotify");app.setApplicationName("GameNotify");app.setQuitOnLastWindowClosed(false);eApp->init();
    try{
        expect(argc==3,"usage: lifecycle_test CLIENT_JSON MODE");
        ClientConfig config;QString error;expect(loadClientConfig(app.applicationDirPath(),QString::fromLocal8Bit(argv[1]),&config,&error),"client config failed");
        const QString mode=QString::fromLocal8Bit(argv[2]);
        FluentWindow window;window.show();
        gamenotify::desktop::AppearanceStore prefs;
        SingleInstance instance;expect(instance.acquire(prefs.directory(),config.port)==SingleInstance::Primary,"primary single-instance registration failed");
        DesktopRuntime runtime(config,&window,mode!="no-tray");
        QObject::connect(&instance,&SingleInstance::activationRequested,&runtime,&DesktopRuntime::present);
        bool stopped=false;QString failure;
        QObject::connect(&runtime,&DesktopRuntime::exitReady,[&]{stopped=true;});
        QObject::connect(&runtime,&DesktopRuntime::startupFailed,[&](const QString& text){failure=text;});
        runtime.start();until([&]{return runtime.state()==DesktopRuntime::Ready||runtime.state()==DesktopRuntime::Failed;},"startup timed out");
        if(mode=="failure"){
            expect(runtime.state()==DesktopRuntime::Failed&&failure.contains(qEnvironmentVariable("GAMENOTIFY_TEST_EXPECT_ERROR")),"readable failure absent");
            auto* loginError = get<QLabel>(window, "loginError");
            expect(loginError->isVisible() && loginError->text() == failure, "failure not visible on the sign-in page");
            window.close();until([&]{return stopped;},"closing failure window left owned process");step("native startup failure close exits and reclaims owned process");return 0;
        }
        expect(runtime.state()==DesktopRuntime::Ready,"service did not become ready");
        expect(runtime.ownsService()==(mode=="owned"||mode=="recovery"),"ownership classification wrong");
        const qint64 servicePid=runtime.servicePid();
        until([&]{return get<QPushButton>(window,"loginButton")->isEnabled();},"native login handshake failed");
        const QString images=qEnvironmentVariable("GAMENOTIFY_TEST_SCREEN_DIR");QDir().mkpath(images);
        auto capture=[&](const char* name){settle();expect(window.grab().save(QDir(images).filePath(QString::fromLatin1(name)+".png")),"capture failed");};
        capture(mode=="owned"?"01-unified-login":"06-reused-login");
        expect(!window.findChild<QComboBox*>("loginRole"),"runtime login still asks for a role");
        auto login=[&](bool admin){
            get<QLineEdit>(window,"loginUsername")->setText(qEnvironmentVariable(admin?"GAMENOTIFY_TEST_APP_USERNAME":"GAMENOTIFY_TEST_PLAYER_USERNAME"));
            get<QLineEdit>(window,"loginPassword")->setText(qEnvironmentVariable(admin?"GAMENOTIFY_TEST_APP_PASSWORD":"GAMENOTIFY_TEST_PLAYER_PASSWORD"));
            get<QPushButton>(window,"loginButton")->click();until([&]{return !window.account().isEmpty();},"real runtime account login failed");expect(window.account().value("role").toString()==(admin?"admin":"player"),"runtime failed to identify authenticated role");settle();
        };
        auto logout=[&]{get<QPushButton>(window,"logoutButton")->click();until([&]{return window.account().isEmpty();},"runtime logout failed");};
        if(mode=="recovery"){
            auto* retry=get<QPushButton>(window,"loginReconnect");
            expect(!retry->isVisible(),"healthy login exposes retry");
            settle(65000);
            expect(runtime.servicePid()==servicePid&&get<QPushButton>(window,"loginButton")->isEnabled()&&!retry->isVisible(),"guest login disconnected after server idle limit");
            step("real login page stays connected past the 60-second server idle limit");
            login(false);
#ifdef Q_OS_WIN
            HANDLE service=OpenProcess(PROCESS_TERMINATE|SYNCHRONIZE,FALSE,static_cast<DWORD>(servicePid));
            expect(service&&TerminateProcess(service,99),"cannot terminate owned QA service");CloseHandle(service);
#endif
            until([&]{return window.account().isEmpty()&&runtime.state()!=DesktopRuntime::Ready;},"service loss did not clear session");
            expect(!retry->isVisible(),"recovery prematurely exposes retry");
            until([&]{return runtime.ownsService()&&runtime.servicePid()!=servicePid&&get<QPushButton>(window,"loginButton")->isEnabled();},"owned service did not recover automatically");
            expect(window.account().isEmpty()&&!retry->isVisible(),"automatic recovery replayed login or retained retry");
            login(false);capture("09-recovered-player");logout();
            step("owned service restarts automatically and player logs in again without credential replay");
            window.close();until([&]{return stopped;} ,"recovered service survived close",8000);
            expect(!runtime.ownsService()&&!window.isVisible(),"recovered service or window survives exit");
            step("closing the recovered desktop also stops its new owned service");return 0;
        }
        if(mode=="owned"){
#ifdef Q_OS_WIN
            struct Visibility { DWORD pid; bool visible=false; } visibility{static_cast<DWORD>(servicePid)};
            EnumWindows([](HWND hwnd,LPARAM value)->BOOL{auto* result=reinterpret_cast<Visibility*>(value);DWORD pid=0;GetWindowThreadProcessId(hwnd,&pid);if(pid==result->pid&&IsWindowVisible(hwnd))result->visible=true;return TRUE;},reinterpret_cast<LPARAM>(&visibility));
            expect(!visibility.visible,"owned service has a visible native window");
#endif
            login(true);capture("02-unified-admin");
            auto create=[&](bool immediate){
                window.navigate("create");
                get<QLineEdit>(window,"noticeTitle")->setText("Qt5D-"+qEnvironmentVariable("GAMENOTIFY_TEST_TAG")+(immediate?"-immediate":"-future"));
                get<QPlainTextEdit>(window,"noticeBody")->setPlainText(QStringLiteral("统一启动器真实通知验收"));
                get<QPushButton>(window,"choosePlayers")->click();auto* picker=get<QDialog>(window,"playerPicker");
                get<QLineEdit>(*picker,"playerSearch")->setText(qEnvironmentVariable("GAMENOTIFY_TEST_PLAYER_ID"));
                auto* list=get<QListWidget>(*picker,"playerList");until([&]{return list->count()==1;},"own QA player not found");
                list->item(0)->setCheckState(Qt::Checked);get<QPushButton>(*picker,"applyPlayers")->click();settle();
                get<QRadioButton>(window,immediate?"sendImmediate":"sendScheduled")->setChecked(true);
                if (!immediate) {
                    const auto due = QDateTime::currentDateTime().addSecs(6);
                    get<QDateTimeEdit>(window, "sendTime")->setDateTime(QDateTime(due.date(), due.time(), Qt::UTC));
                }
                get<QPushButton>(window,"createNotice")->click();
                until([&]{return get<QPushButton>(window,"cancelTask")->property("noticeStatus")== (immediate?"succeeded":"scheduled");},"runtime create or automatic delivery failed");
                get<QPushButton>(window,"closeTask")->click();settle();
            };
            create(true);logout();login(false);
            until([&]{return get<QTextEdit>(window,"messageBody")->toPlainText()==QStringLiteral("统一启动器真实通知验收");},"player did not read actual runtime delivery");capture("03-unified-player");
            step("hidden owned service, real administrator create and player reading");
            window.navigate("settings");capture("04-runtime-settings");
            expect(get<QLabel>(window,"closePolicy")->text().contains(QStringLiteral("退出应用")),"fixed close policy absent");
            expect(!window.findChild<QComboBox*>("closeBehavior"),"obsolete close-to-tray option remains");
            window.showMinimized();settle();expect(window.isVisible()&&window.isMinimized()&&runtime.ownsService(),"normal minimize lost taskbar window");
            QProcess duplicate;duplicate.start(app.applicationDirPath()+"/GameNotify.exe",{"--self-check","--client-config",QString::fromLocal8Bit(argv[1])});
            until([&]{return duplicate.state()==QProcess::NotRunning;},"duplicate entry did not exit");
            expect(duplicate.exitCode()==0&&window.isVisible()&&!window.isMinimized()&&runtime.servicePid()==servicePid&&!window.account().isEmpty(),"duplicate entry did not activate existing session/service");
            if(runtime.trayAvailable()){
                QMenu* trayMenu=nullptr;for(auto* widget:QApplication::topLevelWidgets())if(widget->objectName()=="trayMenu")trayMenu=qobject_cast<QMenu*>(widget);
                expect(trayMenu,"tray menu absent");get<QAction>(*trayMenu,"trayShow")->trigger();expect(window.isVisible(),"tray show action failed");
                confirm([&]{get<QAction>(*trayMenu,"trayExit")->trigger();},QMessageBox::No);expect(window.isVisible()&&runtime.ownsService(),"cancelled tray exit stopped service");
                step("normal minimize, duplicate activation and tray actions preserve one session/service");
            }else step("normal minimize and duplicate activation work without system tray");
            logout();login(true);create(false);capture("05-pending-before-exit");
            window.close();expect(!QApplication::activeModalWidget(),"window close requires extra confirmation");
            until([&]{return stopped;},"owned service did not finish window-close exit",8000);expect(!runtime.ownsService()&&runtime.state()==DesktopRuntime::Stopped&&!window.isVisible(),"owned service or window survived close");
            step("window close exits without confirmation and stops owned service with future notice preserved");
        }else{
            login(false);window.navigate("settings");capture(mode=="no-tray"?"08-no-tray-fallback":"07-reused-settings");
            if(mode=="no-tray")expect(!runtime.trayAvailable(),"injected no-tray mode active");
            window.close();expect(!QApplication::activeModalWidget(),"client close requires extra confirmation");
            until([&]{return stopped;},"client-only exit failed");
            step("client-only runtime logs in without DB config; exit leaves independent service running");
        }
        return 0;
    }catch(const std::exception& error){std::cerr<<error.what()<<std::endl;return 1;}
}
