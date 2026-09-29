#include "desktop/desktop_window.h"

#include <QApplication>
#include <QDateTimeEdit>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTableWidget>
#include <QTabWidget>
#include <QThread>
#include <QUuid>

#include <functional>
#include <iostream>

namespace {

bool waitUntil(const std::function<bool()>& ready, int timeoutMs = 10000) {
    QElapsedTimer timer;
    timer.start();
    while (!ready() && timer.elapsed() < timeoutMs) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
        QThread::msleep(10);
    }
    return ready();
}

int findTitle(QTableWidget* table, const QString& title) {
    for (int row = 0; row < table->rowCount(); ++row) {
        if (table->item(row, 1) && table->item(row, 1)->text() == title) return row;
    }
    return -1;
}

bool expect(bool condition, const char* message) {
    if (!condition) std::cerr << "FAIL desktop: " << message << '\n';
    return condition;
}

}  // namespace

int main(int argc, char* argv[]) {
    QApplication app(argc, argv);
    bool parsed = false;
    const uint port = app.arguments().size() == 2 ? app.arguments().at(1).toUInt(&parsed) : 0;
    if (!parsed || port == 0 || port > 65535) {
        std::cerr << "Usage: gamenotify_desktop_flow_test PORT\n";
        return 2;
    }
    gamenotify::desktop::DesktopWindow window;
    window.show();
    auto* status = window.findChild<QLabel*>(QStringLiteral("statusLabel"));
    auto* title = window.findChild<QLineEdit*>(QStringLiteral("titleEdit"));
    auto* body = window.findChild<QPlainTextEdit*>(QStringLiteral("bodyEdit"));
    auto* players = window.findChild<QLineEdit*>(QStringLiteral("playersEdit"));
    auto* executeAt = window.findChild<QDateTimeEdit*>(QStringLiteral("executeAtEdit"));
    auto* notices = window.findChild<QTableWidget*>(QStringLiteral("noticesTable"));
    auto* noticeId = window.findChild<QLineEdit*>(QStringLiteral("noticeIdEdit"));
    auto* detail = window.findChild<QPlainTextEdit*>(QStringLiteral("noticeDetail"));
    auto* playerId = window.findChild<QLineEdit*>(QStringLiteral("inboxPlayerId"));
    auto* inbox = window.findChild<QTableWidget*>(QStringLiteral("inboxTable"));
    auto* tabs = window.findChild<QTabWidget*>(QStringLiteral("mainTabs"));
    auto* messageBody = window.findChild<QPlainTextEdit*>(QStringLiteral("messageBody"));
    auto button = [&window](const char* name) {
        return window.findChild<QPushButton*>(QString::fromLatin1(name));
    };
    if (!expect(status && title && body && players && executeAt && notices && noticeId &&
                detail && playerId && inbox && messageBody && tabs && button("createButton") &&
                button("getNoticeButton") && button("cancelNoticeButton") &&
                button("runDueButton") && button("loadInboxButton"), "required controls")) return 1;
    if (!expect(window.thread() == QThread::currentThread() && notices->thread() == window.thread(),
                "widgets remain on GUI thread")) return 1;

    window.connectToServer(static_cast<quint16>(port));
    if (!expect(waitUntil([&] { return status->text().contains(QStringLiteral("已连接，请登录")); }), "connection ready")) return 1;
    const QString username = qEnvironmentVariable("GAMENOTIFY_TEST_APP_USERNAME");
    const QString password = qEnvironmentVariable("GAMENOTIFY_TEST_APP_PASSWORD");
    if (!expect(!username.isEmpty() && !password.isEmpty() && window.login(username, password, "admin"), "application login sent")) return 1;
    if (!expect(waitUntil([&] { return status->text().contains(QStringLiteral("任务列表已更新")); }),
                "connect and load persisted notices")) return 1;

    const QString suffix = QUuid::createUuid().toString(QUuid::WithoutBraces).left(8);
    const QString futureTitle = QStringLiteral("桌面取消验证-") + suffix;
    title->setText(futureTitle);
    body->setPlainText(QStringLiteral("界面创建并取消"));
    players->setText(QStringLiteral("1001"));
    executeAt->setDateTime(QDateTime::currentDateTimeUtc().addSecs(3600));
    button("createButton")->click();
    if (!expect(waitUntil([&] { return findTitle(notices, futureTitle) >= 0; }),
                "create appears in task list")) return 1;
    const int futureRow = findTitle(notices, futureTitle);
    const QString futureId = notices->item(futureRow, 0)->text();
    noticeId->setText(futureId);
    button("getNoticeButton")->click();
    if (!expect(waitUntil([&] { return status->text() == QStringLiteral("操作成功：get_notice") &&
                                      detail->toPlainText().contains(futureId); }),
                "query shows notice details")) return 1;
    button("cancelNoticeButton")->click();
    if (!expect(waitUntil([&] { return detail->toPlainText().contains(QStringLiteral("canceled")); }),
                "cancel updates notice status")) return 1;

    const QString dueTitle = QStringLiteral("桌面信箱验证-") + suffix;
    title->setText(dueTitle);
    body->setPlainText(QStringLiteral("界面手动到期投递"));
    executeAt->setDateTime(QDateTime::currentDateTimeUtc().addSecs(-10));
    button("createButton")->click();
    if (!expect(waitUntil([&] { return findTitle(notices, dueTitle) >= 0; }),
                "due notice appears in task list")) return 1;
    button("runDueButton")->click();
    if (!expect(waitUntil([&] {
            const int row = findTitle(notices, dueTitle);
            return row >= 0 && notices->item(row, 2) &&
                notices->item(row, 2)->text() == QStringLiteral("succeeded");
        }, 15000), "manual due delivery updates task status")) return 1;
    tabs->setCurrentIndex(1);
    if (!expect(inbox->isVisible(), "inbox tab is visible when selected")) return 1;
    playerId->setText(QStringLiteral("1001"));
    button("loadInboxButton")->click();
    if (!expect(waitUntil([&] {
            for (int row = 0; row < inbox->rowCount(); ++row) {
                if (inbox->item(row, 2) && inbox->item(row, 2)->text() == dueTitle) return true;
            }
            return false;
        }), "delivered notice appears in player inbox")) return 1;
    for (int row = 0; row < inbox->rowCount(); ++row) {
        if (inbox->item(row, 2) && inbox->item(row, 2)->text() == dueTitle) {
            inbox->cellClicked(row, 2);
            break;
        }
    }
    if (!expect(messageBody->toPlainText().contains(QStringLiteral("界面手动到期投递")),
                "inbox shows message body")) return 1;

    tabs->setCurrentIndex(0);
    noticeId->setText(QStringLiteral("0"));
    button("getNoticeButton")->click();
    if (!expect(waitUntil([&] { return status->text().contains(QStringLiteral("INVALID_INPUT")); }),
                "business error is visible")) return 1;
    window.connectToServer(static_cast<quint16>(port));
    if (!expect(waitUntil([&] { return status->text().contains(QStringLiteral("已连接，请登录")); }), "reconnection ready")) return 1;
    if (!expect(window.login(username, password, "admin"), "login again after reconnect")) return 1;
    if (!expect(waitUntil([&] { return status->text() == QStringLiteral("任务列表已更新") &&
                                      findTitle(notices, futureTitle) >= 0 &&
                                      findTitle(notices, dueTitle) >= 0; }),
                "reconnect reloads persisted task list")) return 1;
    const QString screenshotDir = qEnvironmentVariable("GAMENOTIFY_DESKTOP_SCREENSHOT_DIR");
    if (!screenshotDir.isEmpty()) {
        if (!expect(window.grab().save(screenshotDir + QStringLiteral("/notices.png")),
                    "save notices screenshot")) return 1;
        tabs->setCurrentIndex(1);
        QCoreApplication::processEvents();
        if (!expect(window.grab().save(screenshotDir + QStringLiteral("/inbox.png")),
                    "save inbox screenshot")) return 1;
    }
    std::cout << "PASS Qt desktop create/get/cancel/list/run-due/inbox/error/reconnect flow\n";
    return 0;
}
