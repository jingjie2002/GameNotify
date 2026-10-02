#include "desktop/desktop_window.h"
#include <QApplication>
#include <QComboBox>
#include <QDateTimeEdit>
#include <QElapsedTimer>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QProcess>
#include <QPushButton>
#include <QTableWidget>
#include <QTabWidget>
#include <QThread>
#include <QTimer>
#include <QUuid>
#include <iostream>

void expect(bool condition, const char* message) { if (!condition) throw std::runtime_error(message); }
template<class F> void wait(F ready) {
    QElapsedTimer timer; timer.start();
    while (!ready() && timer.elapsed() < 12000) { QCoreApplication::processEvents(); QThread::msleep(10); }
    expect(ready(), "native authentication flow timed out");
}
int main(int argc, char** argv) {
    QApplication app(argc, argv);
    try {
        expect(app.arguments().size() == 2, "PORT is required");
        gamenotify::desktop::DesktopWindow window;
        window.show();
        auto line = [&](const char* name) {
            auto* value = window.findChild<QLineEdit*>(name);
            if (!value) throw std::runtime_error(std::string("missing line control: ") + name);
            return value;
        };
        auto button = [&](const char* name) {
            auto* value = window.findChild<QPushButton*>(name);
            if (!value) throw std::runtime_error(std::string("missing button control: ") + name);
            return value;
        };
        auto* role = window.findChild<QComboBox*>("accountRole");
        auto* status = window.findChild<QLabel*>("statusLabel");
        auto* tabs = window.findChild<QTabWidget*>("mainTabs");
        auto* tasks = window.findChild<QTableWidget*>("noticesTable");
        auto* inbox = window.findChild<QTableWidget*>("inboxTable");
        auto* detail = window.findChild<QPlainTextEdit*>("noticeDetail");
        auto* message = window.findChild<QPlainTextEdit*>("messageBody");
        expect(role && status && tabs && tasks && inbox && detail && message && line("accountUsername") && line("accountPassword"), "native controls missing");
        expect(!tabs->isTabEnabled(0) && !tabs->isTabEnabled(1), "guest business pages enabled");
        window.connectToServer(static_cast<quint16>(app.arguments()[1].toUInt()));
        wait([&] { return status->text().contains(QStringLiteral("已连接，请登录")); });
        line("accountUsername")->setText(qEnvironmentVariable("GAMENOTIFY_TEST_APP_USERNAME"));
        line("accountPassword")->setText(qEnvironmentVariable("GAMENOTIFY_TEST_APP_PASSWORD"));
        role->setCurrentIndex(0); button("loginButton")->click();
        wait([&] { return status->text() == QStringLiteral("任务列表已更新"); });
        std::cout << "NATIVE_STEP admin login" << std::endl;
        expect(tabs->isTabEnabled(0) && line("accountPassword")->text().isEmpty(), "admin activation/password clearing failed");
        const QString title = QStringLiteral("Qt5B-") + QUuid::createUuid().toString(QUuid::WithoutBraces);
        line("titleEdit")->setText(title);
        window.findChild<QPlainTextEdit*>("bodyEdit")->setPlainText(QStringLiteral("Qt 真实角色验证"));
        line("playersEdit")->setText(qEnvironmentVariable("GAMENOTIFY_TEST_PLAYER_ID"));
        line("createRequestId")->setText(qEnvironmentVariable("GAMENOTIFY_TEST_NOTICE_REQUEST_ID"));
        window.findChild<QDateTimeEdit*>("executeAtEdit")->setDateTime(QDateTime::currentDateTimeUtc().addSecs(-1));
        std::cout << "NATIVE_STEP creation form filled" << std::endl;
        button("createButton")->click();
        std::cout << "NATIVE_STEP creation submitted" << std::endl;
        wait([&] { return !line("noticeIdEdit")->text().isEmpty(); });
        // Avoid passing std::string across the bundled Qt DLL boundary in diagnostics.
        std::cout << "CREATED_NOTICE " << line("noticeIdEdit")->text().toULongLong() << std::endl;
        QTimer refresh;
        refresh.setInterval(200);
        QObject::connect(&refresh, &QTimer::timeout, [&] { button("refreshNoticesButton")->click(); });
        refresh.start();
        wait([&] {
            for (int i = 0; i < tasks->rowCount(); ++i) if (tasks->item(i, 1)->text() == title && tasks->item(i, 2)->text() == "succeeded") return true;
            return false;
        });
        refresh.stop();
        std::cout << "NATIVE_STEP automatic delivery" << std::endl;
        button("logoutButton")->click();
        expect(tasks->rowCount() == 0 && inbox->rowCount() == 0 && detail->toPlainText().isEmpty() && line("titleEdit")->text().isEmpty(), "logout retained private content");
        line("accountUsername")->setText(qEnvironmentVariable("GAMENOTIFY_TEST_PLAYER_USERNAME"));
        line("accountPassword")->setText(qEnvironmentVariable("GAMENOTIFY_TEST_PLAYER_PASSWORD"));
        role->setCurrentIndex(1); button("loginButton")->click();
        wait([&] { return status->text() == QStringLiteral("信箱已加载"); });
        std::cout << "NATIVE_STEP player login" << std::endl;
        expect(!tabs->isTabEnabled(0) && tabs->currentIndex() == 1 && line("inboxPlayerId")->isReadOnly() && inbox->isColumnHidden(1), "player role controls incorrect");
        expect(line("inboxPlayerId")->text() == qEnvironmentVariable("GAMENOTIFY_TEST_PLAYER_ID"), "player binding incorrect");
        bool found = false;
        for (int i = 0; i < inbox->rowCount(); ++i) if (inbox->item(i, 2)->text() == title) { inbox->cellClicked(i, 2); found = true; break; }
        expect(found && message->toPlainText() == QStringLiteral("Qt 真实角色验证"), "player did not read actual message");
        std::cout << "NATIVE_STEP player reading" << std::endl;
        QProcess accountTool;
        const QString executable = QCoreApplication::applicationDirPath() + "/gamenotify_accounts.exe";
        const QString username = qEnvironmentVariable("GAMENOTIFY_TEST_PLAYER_USERNAME");
        accountTool.start(executable, {"disable", "--username", username});
        expect(accountTool.waitForFinished(10000) && accountTool.exitCode() == 0, "QA account disable failed");
        std::cout << "NATIVE_STEP account disabled" << std::endl;
        button("loadInboxButton")->click();
        wait([&] { return status->text().contains(QStringLiteral("会话失效")); });
        expect(inbox->rowCount() == 0 && message->toPlainText().isEmpty() && !tabs->isTabEnabled(0) && !tabs->isTabEnabled(1), "invalid session retained private widgets");
        accountTool.start(executable, {"enable", "--username", username});
        expect(accountTool.waitForFinished(10000) && accountTool.exitCode() == 0, "QA account enable failed");
        std::cout << "PASS native login controls, admin auto delivery, player reading, logout and invalid-session clearing\n";
        return 0;
    } catch (const std::exception& error) { std::cerr << "FAIL native auth " << error.what() << '\n'; return 1; }
}
