#include "launcher/single_instance.h"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QElapsedTimer>
#include <QLocalSocket>
#include <QTemporaryDir>
#include <QThread>
#include <QTimer>
#include <atomic>
#include <iostream>
#include <thread>

using gamenotify::launcher::SingleInstance;
void expect(bool condition,const char* message){if(!condition)throw std::runtime_error(message);}
SingleInstance::Result secondary(const QString& directory,quint16 port,const QString& version){
    std::atomic<int> result{-1};
    std::thread thread([&]{SingleInstance second;result=second.acquire(directory,port,version);});
    QElapsedTimer time;time.start();while(result<0&&time.elapsed()<6000){QCoreApplication::processEvents();QThread::msleep(2);}
    thread.join();return static_cast<SingleInstance::Result>(result.load());
}
int main(int argc,char** argv){
    QCoreApplication app(argc,argv);
    try{
        QTemporaryDir directory;expect(directory.isValid(),"temporary directory unavailable");
        SingleInstance primary;expect(primary.acquire(directory.path(),45832)==SingleInstance::Primary,"primary acquisition failed");
        int activations=0;QObject::connect(&primary,&SingleInstance::activationRequested,[&]{++activations;});
        expect(secondary(directory.path(),45832,gamenotify::kApplicationVersion)==SingleInstance::Activated,"same version did not activate");
        expect(activations==1,"same version activation absent");
        for(int repeat=0;repeat<32;++repeat)expect(secondary(directory.path(),45832,gamenotify::kApplicationVersion)==SingleInstance::Activated,"repeated same-version activation failed");
        expect(secondary(directory.path(),45832,"0.1.0")==SingleInstance::DifferentVersion,"different version was silently activated");
        expect(activations==33,"different version activated primary or same-version activation lost");
        const QString legacyDir=QDir(directory.path()).filePath("legacy/runtime");expect(QDir().mkpath(legacyDir),"legacy directory unavailable");
        QLockFile lock(QDir(legacyDir).filePath("45833.lock"));expect(lock.tryLock(0),"legacy lock unavailable");
        const QString key=QString::fromLatin1(QCryptographicHash::hash((QDir(legacyDir).absolutePath().toLower()+"/45833").toUtf8(),QCryptographicHash::Sha256).toHex().left(32));
        QLocalServer server;server.setSocketOptions(QLocalServer::UserAccessOption);expect(server.listen("GameNotify-"+key),"legacy endpoint unavailable");
        QObject::connect(&server,&QLocalServer::newConnection,[&]{while(auto* peer=server.nextPendingConnection()){
            QObject::connect(peer,&QLocalSocket::disconnected,peer,&QObject::deleteLater);
            QObject::connect(peer,&QLocalSocket::readyRead,[peer]{if(peer->canReadLine()){peer->readLine();peer->disconnectFromServer();}});
        }});
        expect(secondary(QDir(directory.path()).filePath("legacy"),45833,gamenotify::kApplicationVersion)==SingleInstance::DifferentVersion,"legacy protocol not recognized as old UI");
        const QString fragmentedDir=QDir(directory.path()).filePath("fragmented/runtime");expect(QDir().mkpath(fragmentedDir),"fragmented directory unavailable");
        QLockFile fragmentedLock(QDir(fragmentedDir).filePath("45834.lock"));expect(fragmentedLock.tryLock(0),"fragmented lock unavailable");
        const QString fragmentedKey=QString::fromLatin1(QCryptographicHash::hash((QDir(fragmentedDir).absolutePath().toLower()+"/45834").toUtf8(),QCryptographicHash::Sha256).toHex().left(32));
        QLocalServer fragmented;fragmented.setSocketOptions(QLocalServer::UserAccessOption);expect(fragmented.listen("GameNotify-"+fragmentedKey),"fragmented endpoint unavailable");
        QObject::connect(&fragmented,&QLocalServer::newConnection,[&]{while(auto* peer=fragmented.nextPendingConnection()){
            QObject::connect(peer,&QLocalSocket::disconnected,peer,&QObject::deleteLater);
            auto consume=[peer]{if(!peer->canReadLine())return;const auto command=peer->readLine();
                const QByteArray response=command=="version\n"?QByteArray("version:")+gamenotify::kApplicationVersion+"\n":QByteArray("ok\n");
                peer->write(response.left(1));peer->flush();
                QTimer::singleShot(40,peer,[peer,response]{peer->write(response.mid(1));peer->flush();peer->disconnectFromServer();});};
            QObject::connect(peer,&QLocalSocket::readyRead,consume);consume();
        }});
        expect(secondary(QDir(directory.path()).filePath("fragmented"),45834,gamenotify::kApplicationVersion)==SingleInstance::Activated,"fragmented same-version response rejected");
        std::cout<<"PASS same-version activation, different-version rejection, legacy detection and fragmented IPC replies\n";return 0;
    }catch(const std::exception& error){std::cerr<<error.what()<<std::endl;return 1;}
}
