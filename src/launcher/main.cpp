#include "desktop/fluent_window.h"
#include "desktop/appearance.h"
#include "launcher/desktop_runtime.h"
#include "launcher/single_instance.h"
#include <ElaApplication.h>
#include <QApplication>
#include <QCommandLineParser>
#include <QMessageBox>
#include <QTimer>

int main(int argc,char* argv[]) {
    QCoreApplication::setAttribute(Qt::AA_EnableHighDpiScaling);
    QCoreApplication::setAttribute(Qt::AA_UseHighDpiPixmaps);
    QApplication app(argc,argv);
    QCoreApplication::setOrganizationName("GameNotify");
    QCoreApplication::setApplicationName("GameNotify");
    QCoreApplication::setApplicationVersion(QString::fromLatin1(gamenotify::kApplicationVersion));
    QApplication::setQuitOnLastWindowClosed(false);
    gamenotify::launcher::removeServerSecretsFromClientEnvironment();
    eApp->init();
    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("GameNotify 本机活动通知桌面"));
    parser.addHelpOption();parser.addVersionOption();
    parser.addOption({"client-config",QStringLiteral("指定客户端 JSON（不含数据库凭据）"),"file"});
    parser.addOption({"self-check",QStringLiteral("检查真实启动与服务就绪后退出")});
    parser.addOption({"smoke",QStringLiteral("只检查 GUI 依赖加载")});
    parser.addOption({"capture-startup",QStringLiteral("开发验收：保存服务就绪后的启动窗口"),"file"});
    parser.process(app);
    gamenotify::desktop::FluentWindow window;
    window.setWindowIcon(gamenotify::launcher::applicationIcon());
    if(parser.isSet("smoke")){window.show();QTimer::singleShot(300,&app,&QApplication::quit);return app.exec();}
    gamenotify::launcher::ClientConfig config;QString error;
    if(!gamenotify::launcher::loadClientConfig(QCoreApplication::applicationDirPath(),parser.value("client-config"),&config,&error)){
        window.show();window.setLaunchStatus(error,true);
        if(parser.isSet("self-check"))return 3;
        // Leave the readable failure visible. Repair client.json and reopen this entry.
        QObject::connect(&app,&QGuiApplication::lastWindowClosed,&app,&QApplication::quit);
        return app.exec();
    }
    gamenotify::desktop::AppearanceStore preferences;
    gamenotify::launcher::SingleInstance instance;
    const auto ownership=instance.acquire(preferences.directory(),config.port);
    if(ownership==gamenotify::launcher::SingleInstance::Activated)return 0;
    if(ownership==gamenotify::launcher::SingleInstance::DifferentVersion){
        if(!parser.isSet("self-check"))QMessageBox::information(nullptr,QStringLiteral("打开新版 GameNotify"),QStringLiteral("其他版本仍在后台运行。请先退出该版本，再重新打开这个新版入口；旧版关闭窗口可能只会收至托盘。"));
        return 5;
    }
    if(ownership!=gamenotify::launcher::SingleInstance::Primary){
        if(!parser.isSet("self-check"))QMessageBox::information(nullptr,QStringLiteral("GameNotify"),QStringLiteral("此用户的 GameNotify 已在启动或运行，暂时无法激活。请稍后从托盘打开。"));
        return 4;
    }
    gamenotify::launcher::DesktopRuntime runtime(config,&window);
    QObject::connect(&instance,&gamenotify::launcher::SingleInstance::activationRequested,&runtime,&gamenotify::launcher::DesktopRuntime::present);
    int result=0;
    QObject::connect(&runtime,&gamenotify::launcher::DesktopRuntime::exitReady,&app,&QApplication::quit);
    if(parser.isSet("self-check")){
        QObject::connect(&runtime,&gamenotify::launcher::DesktopRuntime::ready,&app,[&]{
            if(!parser.isSet("capture-startup")){runtime.requestExit(false);return;}
            QTimer::singleShot(1500,&app,[&]{if(!window.grab().save(parser.value("capture-startup")))result=6;runtime.requestExit(false);});
        });
        QObject::connect(&runtime,&gamenotify::launcher::DesktopRuntime::startupFailed,&app,[&](const QString&){result=3;runtime.requestExit(false);});
    }
    window.show();QTimer::singleShot(0,&runtime,&gamenotify::launcher::DesktopRuntime::start);
    app.exec();
    return result;
}
