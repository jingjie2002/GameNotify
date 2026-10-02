#include "auth/password.h"
#include "auth/sessions.h"
#include <QCoreApplication>
#include <iostream>

using namespace gamenotify::auth;
void expect(bool condition, const char* message) { if (!condition) throw std::runtime_error(message); }
template<class F> void error(F operation, const QString& code) {
    try { operation(); } catch (const AuthError& e) { expect(e.code() == code, "wrong auth error"); return; }
    throw std::runtime_error("expected auth rejection");
}
int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);
    try {
        // Independently computed with Python hashlib.pbkdf2_hmac, SHA256, 600000 rounds.
        const QString vector = QStringLiteral("pbkdf2-sha256$600000$00112233445566778899aabbccddeeff$7c0123695eb46911838d4c16fa259d7280c59060c6031130b8269b624faacd02");
        expect(verifyPassword("correct horse battery staple", vector), "PBKDF2 reference vector mismatch");
        expect(!verifyPassword("wrong password", vector), "wrong password accepted");
        const QString first = hashPassword("测试密码-password-2026"), second = hashPassword("测试密码-password-2026");
        expect(first != second && verifyPassword("测试密码-password-2026", first), "salt uniqueness or Unicode password failed");
        expect(!verifyPassword("anything", "pbkdf2-sha256$1$x$x"), "unsafe hash accepted");
        bool rejected = false;
        try { hashPassword("short"); } catch (const std::invalid_argument&) { rejected = true; }
        expect(rejected, "short new password accepted");
        const QString six = hashPassword("a1b2c3");
        expect(verifyPassword("a1b2c3", six) && !verifyPassword("a1b2c", six), "six-character password boundary failed");
        std::cout << "PASS PBKDF2 reference vector, wrong password, independent salts, Unicode and parameter validation\n";
        qint64 now = 1000;
        Sessions sessions(1000, [&] { return now; });
        Principal admin{1, "admin", "Administrator", "admin", std::nullopt, 1};
        Principal player{2, "player", "Player", "player", 1001, 1};
        sessions.open(10); sessions.open(20);
        error([&] { sessions.authorize(10, 0, {}); }, "AUTH_REQUIRED");
        const auto epoch = sessions.beginLogin(10);
        const auto loggedIn = sessions.activate(10, epoch, admin);
        const QString token = loggedIn.value("session_token").toString();
        expect(token.size() == 43 && sessions.authorize(10, epoch, token).role == "admin", "session activation failed");
        error([&] { sessions.authorize(20, 0, token); }, "AUTH_REQUIRED");
        error([&] { sessions.authorize(10, epoch, QString(43, 'x')); }, "AUTH_INVALID");
        sessions.logout(10, epoch, token);
        error([&] { sessions.authorize(10, epoch, token); }, "AUTH_INVALID");
        const auto old = sessions.beginLogin(10), next = sessions.beginLogin(10);
        error([&] { sessions.activate(10, old, admin); }, "AUTH_INVALID");
        const auto playerLogin = sessions.activate(10, next, player);
        const auto playerToken = playerLogin.value("session_token").toString();
        expect(playerToken != token && sessions.authorize(10, next, playerToken).playerId == 1001, "role switch failed");
        now += 1000;
        error([&] { sessions.authorize(10, next, playerToken); }, "AUTH_EXPIRED");
        const auto canceled = sessions.beginLogin(20);
        sessions.logout(20, canceled, {});
        error([&] { sessions.activate(20, canceled, admin); }, "AUTH_INVALID");
        const auto closed = sessions.beginLogin(20);
        sessions.close(20);
        error([&] { sessions.activate(20, closed, admin); }, "AUTH_INVALID");
        expect(!admin.json().contains("password_hash") && !admin.json().contains("auth_version"), "private profile fields leaked");
        std::cout << "PASS connection/token binding, logout, stale login, account switch, expiry and disconnected login\n";
        for (int i = 0; i < 5; ++i) sessions.allowLogin("limited");
        error([&] { sessions.allowLogin("limited"); }, "AUTH_RATE_LIMITED");
        sessions.allowLogin("another");
        sessions.loginSucceeded("limited");
        sessions.allowLogin("limited");
        now += 60001;
        sessions.allowLogin("limited");
        std::cout << "PASS bounded login attempt window, success reset and timeout reset\n";
        return 0;
    } catch (const std::exception& e) { std::cerr << "FAIL " << e.what() << '\n'; return 1; }
}
