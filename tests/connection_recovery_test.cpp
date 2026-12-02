#include "desktop/fluent_window.h"
#include "launcher/desktop_runtime.h"
#include <ElaApplication.h>
#include <QApplication>
#include <QElapsedTimer>
#include <QHostAddress>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QTcpServer>
#include <QTemporaryDir>
#include <QThread>
#include <iostream>

void expect(bool value,const char* error){if(!value)throw std::runtime_error(error);}
void pump(){QCoreApplication::processEvents();QCoreApplication::sendPostedEvents(nullptr,QEvent::DeferredDelete);QThread::msleep(5);}
template<class F> void until(F ready,const char* error,int ms=12000){QElapsedTimer clock;clock.start();while(!ready()&&clock.elapsed()<ms)pump();expect(ready(),error);}
template<class T> T* get(QObject& object,const char* name){auto* value=object.findChild<T*>(name);expect(value,"missing control");return value;}

int main(int argc,char** argv){
    QCoreApplication::setAttribute(Qt::AA_EnableHighDpiScaling);
    QApplication app(argc,argv);app.setQuitOnLastWindowClosed(false);eApp->init();
    try{
        QTemporaryDir prefs;expect(prefs.isValid(),"temporary preferences unavailable");qputenv("GAMENOTIFY_PREFS_DIR",prefs.path().toUtf8());
        QTcpServer server;expect(server.listen(QHostAddress::LocalHost,0),"listen failed");const auto port=server.serverPort();
        QVector<QPointer<QTcpSocket>> peers;QPointer<QTcpSocket> loginPeer;int guiHellos=0,loginCount=0;
        QObject::connect(&server,&QTcpServer::newConnection,[&]{
            auto* peer=server.nextPendingConnection();peers.append(peer);
            auto* decoder=new gamenotify::protocol::FrameDecoder;
            QObject::connect(peer,&QObject::destroyed,[decoder]{delete decoder;});
            QObject::connect(peer,&QTcpSocket::disconnected,peer,&QObject::deleteLater);
            QObject::connect(peer,&QTcpSocket::readyRead,[&,peer,decoder]{
                QString error;expect(decoder->append(peer->readAll(),&error),"invalid client framing");
                while(const auto payload=decoder->take(&error)){
                    const auto request=QJsonDocument::fromJson(*payload).object();const auto op=request.value("op").toString();
                    QJsonObject data;
                    if(op=="hello"){
                        if(request.contains("client_generation"))++guiHellos;
                        data={{"server","GameNotify"},{"protocol_version",2},{"account_flows",true},{"account_management_version",2},{"password_min_length",6}};
                    }else if(op=="login"){
                        ++loginCount;loginPeer=peer;
                        data={{"session_token",QString(43,'a')},{"expires_in_seconds",.2},{"account",QJsonObject{{"id","2"},{"username","player"},{"display_name","测试玩家"},{"role","player"},{"player_id","1001"}}}};
                    }
                    const QJsonObject reply{{"request_id",request.value("request_id")},{"client_generation",request.value("client_generation")},{"ok",true},{"code","OK"},{"data",data}};
                    peer->write(gamenotify::protocol::encodeFrame(QJsonDocument(reply).toJson(QJsonDocument::Compact)));
                }
            });
        });
        gamenotify::desktop::FluentWindow window;window.show();
        gamenotify::launcher::ClientConfig config;config.port=port;config.startLocalService=false;
        gamenotify::launcher::DesktopRuntime runtime(config,&window,false);
        using Runtime=gamenotify::launcher::DesktopRuntime;
        bool stopped=false;QObject::connect(&runtime,&Runtime::exitReady,[&]{stopped=true;});
        auto* login=get<QPushButton>(window,"loginButton");auto* signup=get<QPushButton>(window,"registerEntry");auto* retry=get<QPushButton>(window,"loginReconnect");
        runtime.start();until([&]{return runtime.state()==Runtime::Ready&&login->isEnabled();},"guest handshake failed");
        expect(login->text()==QStringLiteral("登录")&&signup->text()==QStringLiteral("注册玩家账号"),"login or registration action label missing");
        expect(signup->mapTo(&window,QPoint()).y()>login->mapTo(&window,QPoint()).y()&&!retry->isVisible(),"registration position or healthy retry visibility wrong");
        expect(!window.findChild<QLabel*>("accountHint"),"obsolete registration hint remains");
        for(auto* label:window.findChildren<QLabel*>())expect(!label->text().contains(QStringLiteral("系统会自动识别账号权限")),"obsolete login subtitle remains");
        std::cout<<"PASS simplified login layout and hidden healthy retry"<<std::endl;
        auto authenticate=[&]{get<QLineEdit>(window,"loginUsername")->setText("player");get<QLineEdit>(window,"loginPassword")->setText("fixture");login->click();until([&]{return !window.account().isEmpty();},"fixture authentication failed");};
        authenticate();const auto originalPeer=loginPeer;
        until([&]{return window.account().isEmpty();},"session expiry did not return to login");
        expect(originalPeer&&originalPeer->state()==QTcpSocket::ConnectedState&&login->isEnabled()&&!retry->isVisible(),"session expiry disconnected or exposed retry");
        authenticate();expect(loginPeer==originalPeer&&loginCount==2,"expired session did not re-login on same socket");
        until([&]{return window.account().isEmpty();},"second expiry failed");
        std::cout<<"PASS expired session clears private UI and re-login keeps the original connection"<<std::endl;
        const int helloBaseline=guiHellos;
        until([&]{return guiHellos>helloBaseline;},"guest heartbeat absent",28000);
        expect(login->isEnabled()&&!retry->isVisible(),"guest heartbeat changed healthy login state");
        std::cout<<"PASS unauthenticated heartbeat uses public hello"<<std::endl;
        server.close();for(auto peer:peers)if(peer)peer->abort();
        until([&]{return runtime.state()==Runtime::Probing;},"disconnect did not trigger recovery");
        expect(!retry->isVisible()&&!login->isEnabled(),"retry shown before recovery failed");
        until([&]{return runtime.state()==Runtime::Failed;},"recovery budget did not end",20000);
        expect(retry->isVisible()&&retry->text()==QStringLiteral("重试连接"),"failure retry missing");
        std::cout<<"PASS automatic recovery is bounded and retry appears only on failure"<<std::endl;
        expect(server.listen(QHostAddress::LocalHost,port),"server restart failed");retry->click();
        until([&]{return runtime.state()==Runtime::Ready&&login->isEnabled();},"manual retry after service restart failed");
        expect(!retry->isVisible()&&window.account().isEmpty()&&loginCount==2,"manual retry replayed credentials or retained failure control");
        std::cout<<"PASS retry restores connection without replaying credentials"<<std::endl;
        server.close();for(auto peer:peers)if(peer)peer->abort();
        until([&]{return runtime.state()==Runtime::Probing;},"second recovery absent");
        window.close();until([&]{return stopped;},"close during recovery failed");
        expect(server.listen(QHostAddress::LocalHost,port),"post-close listen failed");
        const int peersBefore=peers.size();QElapsedTimer pause;pause.start();while(pause.elapsed()<1500)pump();
        expect(runtime.state()==Runtime::Stopped&&peers.size()==peersBefore&&!window.isVisible(),"closed runtime reconnected in background");
        std::cout<<"PASS close cancels pending automatic recovery"<<std::endl;
        return 0;
    }catch(const std::exception& error){std::cerr<<"FAIL "<<error.what()<<std::endl;return 1;}
}
