#include "launcher/single_instance.h"
#include <QCryptographicHash>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QLocalSocket>
#include <QThread>
#include <QTimer>
#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace gamenotify::launcher {
namespace {
bool sendLine(QLocalSocket& peer,const QByteArray& line) {
    if(peer.write(line)<0)return false;
    // A fast local write can finish before waitForBytesWritten is called.
    return peer.bytesToWrite()==0||peer.waitForBytesWritten(500);
}
QByteArray receiveLine(QLocalSocket& peer) {
    QElapsedTimer deadline;deadline.start();
    while(!peer.canReadLine()) {
        const int remaining=1500-static_cast<int>(deadline.elapsed());
        if(remaining<=0||peer.state()!=QLocalSocket::ConnectedState)return {};
        if(!peer.waitForReadyRead(remaining)&&!peer.canReadLine())QThread::msleep(1);
    }
    return peer.readLine(64);
}
}
SingleInstance::Result SingleInstance::acquire(const QString& preferenceDirectory, quint16 port, const QString& version) {
    const QString directory = QDir(preferenceDirectory).absoluteFilePath("runtime");
    if (!QDir().mkpath(directory)) return Unavailable;
    const QString key = QString::fromLatin1(QCryptographicHash::hash((directory.toLower()+"/"+QString::number(port)).toUtf8(),QCryptographicHash::Sha256).toHex().left(32));
    const QString endpoint = "GameNotify-"+key;
    lock_ = std::make_unique<QLockFile>(QDir(directory).filePath(QString::number(port)+".lock"));
    lock_->setStaleLockTime(0);
    if (!lock_->tryLock(0)) {
        qint64 pid = 0; QString host, app;
        if (lock_->getLockInfo(&pid, &host, &app)) {
#ifdef Q_OS_WIN
            AllowSetForegroundWindow(static_cast<DWORD>(pid));
#endif
        }
        QLocalSocket peer;
        peer.setReadBufferSize(64);
        peer.connectToServer(endpoint);
        if (!peer.waitForConnected(1500)) return Unavailable;
        if (!sendLine(peer,"version\n")) return Unavailable;
        const QByteArray response=receiveLine(peer);
        if (response.isEmpty())
            return peer.state() == QLocalSocket::UnconnectedState || peer.error() == QLocalSocket::PeerClosedError
                ? DifferentVersion : Unavailable;
        if (response != "version:" + version.toUtf8() + "\n") return DifferentVersion;
        peer.abort();peer.connectToServer(endpoint);
        if (!peer.waitForConnected(1500)) return Unavailable;
        if (!sendLine(peer,"activate:" + version.toUtf8() + "\n")) return Unavailable;
        return receiveLine(peer) == "ok\n" ? Activated : Unavailable;
    }
    QLocalServer::removeServer(endpoint); // We hold the live-instance lock before removing a stale endpoint.
    server_.setSocketOptions(QLocalServer::UserAccessOption);
    if (!server_.listen(endpoint)) { lock_->unlock(); return Unavailable; }
    connect(&server_, &QLocalServer::newConnection, this, [this, version] {
        while (auto* peer = server_.nextPendingConnection()) {
            peer->setReadBufferSize(32);
            connect(peer, &QLocalSocket::disconnected, peer, &QObject::deleteLater);
            auto consume = [this, peer, version] {
                if (!peer->canReadLine()) return;
                const QByteArray command = peer->readLine(32);
                if (command == "version\n") { peer->write("version:" + version.toUtf8() + "\n"); peer->flush(); }
                else if (command == "activate:" + version.toUtf8() + "\n") { peer->write("ok\n"); peer->flush(); emit activationRequested(); }
                peer->disconnectFromServer();
            };
            connect(peer, &QLocalSocket::readyRead, this, consume);
            QTimer::singleShot(3000, peer, [peer] { peer->disconnectFromServer(); });
            consume();
        }
    });
    return Primary;
}
} // namespace gamenotify::launcher
