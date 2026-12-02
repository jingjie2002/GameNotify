#include "client/notice_client.h"
#include "protocol/frame.h"
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QHostAddress>
#include <QJsonDocument>
#include <QPointer>
#include <QTcpServer>
#include <QThread>
#include <QUuid>
#include <iostream>

void expect(bool condition, const char* message) { if (!condition) throw std::runtime_error(message); }
template<class F> void wait(F ready) {
    QElapsedTimer timer; timer.start();
    while (!ready() && timer.elapsed() < 4000) { QCoreApplication::processEvents(); QThread::msleep(5); }
    expect(ready(), "client event timed out");
}

int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);
    try {
        QTcpServer server;
        expect(server.listen(QHostAddress::LocalHost, 0), "fake service listen failed");
        QPointer<QTcpSocket> peer;
        QVector<QJsonObject> requests;
        QObject::connect(&server, &QTcpServer::newConnection, [&] {
            auto* socket = server.nextPendingConnection(); peer = socket;
            auto* decoder = new gamenotify::protocol::FrameDecoder;
            QObject::connect(socket, &QObject::destroyed, [decoder] { delete decoder; });
            QObject::connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
            QObject::connect(socket, &QTcpSocket::readyRead, [&, socket, decoder] {
                QString error;
                expect(decoder->append(socket->readAll(), &error), "fake service frame rejected");
                while (const auto payload = decoder->take(&error)) requests.append(QJsonDocument::fromJson(*payload).object());
            });
        });
        auto reply = [&](const QJsonObject& request, QJsonObject data, const QString& code = "OK") {
            QJsonObject response{{"request_id", request.value("request_id")}, {"client_generation", request.value("client_generation")},
                                 {"ok", code == "OK"}, {"code", code}, {"data", data}};
            expect(peer && peer->write(gamenotify::protocol::encodeFrame(QJsonDocument(response).toJson(QJsonDocument::Compact))) >= 0,
                   "fake response send failed");
        };
        auto loginData = [](const QString& role, char token, double lifetime = 1800) {
            return QJsonObject{{"session_token", QString(43, token)}, {"expires_in_seconds", lifetime},
                {"account", QJsonObject{{"id", role == "admin" ? "1" : "2"}, {"username", role}, {"display_name", role},
                                        {"role", role}, {"player_id", role == "player" ? QJsonValue("1001") : QJsonValue(QJsonValue::Null)}}}};
        };
        gamenotify::client::NoticeClient client;
        QVector<QJsonObject> responses;
        int logins = 0, endings = 0;
        QObject::connect(&client, &gamenotify::client::NoticeClient::authenticated, [&](const QJsonObject& profile) {
            expect(!profile.contains("session_token"), "token exposed in profile signal"); ++logins;
        });
        using gamenotify::client::SessionEnd;
        SessionEnd lastEnd = SessionEnd::Connecting;
        QObject::connect(&client, &gamenotify::client::NoticeClient::sessionEnded,
                         [&](SessionEnd reason) { lastEnd = reason; ++endings; });
        QObject::connect(&client, &gamenotify::client::NoticeClient::response, [&](const QString&, const QJsonObject& response) {
            responses.append(response);
        });
        client.connectToServer(server.serverPort());
        wait([&] { return client.isConnected() && peer; });
        expect(client.request("list_my_inbox").isEmpty(), "guest request was sent");
        expect(client.login("admin", "public unit fixture"), "login was not sent");
        wait([&] { return requests.size() == 1; });
        reply(requests[0], loginData("admin", 'a'));
        wait([&] { return client.isAuthenticated(); });
        expect(logins == 1 && responses.isEmpty(), "raw bearer login reply was exposed");
        expect(client.request("login", {{"username", "player"}}).isEmpty(), "generic request bypassed the account-switch boundary");
        const QString repeatedId = QUuid::createUuid().toString(QUuid::WithoutBraces);
        expect(!client.request("list_notices", {}, repeatedId).isEmpty(), "admin query was not sent");
        wait([&] { return requests.size() == 2; });
        const auto oldRequest = requests[1];
        client.logout();
        expect(!client.isAuthenticated() && client.account().isEmpty() && lastEnd == SessionEnd::LoggedOut,
               "logout did not immediately clear account or report the correct cause");
        expect(client.login("player", "public unit fixture"), "second login was not sent");
        wait([&] { return requests.size() == 4; });
        reply(requests[3], loginData("player", 'b'));
        wait([&] { return client.isAuthenticated(); });
        expect(client.account().value("role") == "player", "new account was not applied");
        expect(!client.request("list_my_inbox", {}, repeatedId).isEmpty(), "new query with reused ID was not sent");
        wait([&] { return requests.size() == 5; });
        reply(oldRequest, {{"private_admin_data", true}});
        reply(requests[2], {{"logged_out", true}});
        QCoreApplication::processEvents();
        expect(responses.isEmpty(), "old account response was delivered");
        reply(requests[4], {{"own_message", true}});
        wait([&] { return responses.size() == 1; });
        expect(responses[0].value("data").toObject().value("own_message").toBool(), "new account response lost");
        expect(!client.request("list_my_inbox").isEmpty(), "ownership query was not sent");
        wait([&] { return requests.size() == 6; });
        reply(requests[5], {}, "AUTH_INVALID");
        wait([&] { return !client.isAuthenticated(); });
        expect(client.account().isEmpty() && responses.size() == 1 && lastEnd == SessionEnd::Invalidated,
               "invalid session exposed stale data or had the wrong cause");
        std::cout << "PASS login profile, guest gate, immediate logout, reused-ID late reply isolation and invalid session\n";
        const int before = requests.size();
        expect(client.login("player", "public unit fixture"), "expiry login not sent");
        wait([&] { return requests.size() == before + 1; });
        reply(requests.last(), loginData("player", 'c', .1));
        wait([&] { return logins == 3; });
        const auto expiryPeer=peer;
        wait([&] { return !client.isAuthenticated(); });
        expect(client.account().isEmpty() && lastEnd == SessionEnd::Expired && endings >= 4 &&
               client.isConnected() && peer==expiryPeer, "expiry lost the healthy connection or retained private data");
        const int afterExpiry=requests.size();
        expect(client.login("player", "public unit fixture"), "login after expiry was not sent");
        wait([&] { return requests.size()==afterExpiry+1; });
        reply(requests.last(),loginData("player",'d'));
        wait([&] { return logins==4; });
        expect(peer==expiryPeer && client.isAuthenticated(), "re-login after expiry replaced the TCP connection");
        expect(!client.request("whoami").isEmpty(), "server expiry probe was not sent");
        wait([&] { return requests.size() == afterExpiry + 2; });
        reply(requests.last(), {}, "AUTH_EXPIRED");
        wait([&] { return !client.isAuthenticated(); });
        expect(lastEnd == SessionEnd::Expired && client.isConnected(), "server expiry did not preserve the connection");
        std::cout << "PASS client and server expiry clear private data on the healthy connection\n";
        return 0;
    } catch (const std::exception& e) { std::cerr << "FAIL client " << e.what() << '\n'; return 1; }
}
