#include "desktop/fluent_window.h"
#include <ElaApplication.h>
#include <ElaToggleSwitch.h>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDateTimeEdit>
#include <QDialog>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QHeaderView>
#include <QInputMethodEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPainter>
#include <QPlainTextEdit>
#include <QTabWidget>
#include <QTableWidget>
#include <QTextEdit>
#include <QTest>
#include <QProcess>
#include <QPushButton>
#include <QRadioButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QScreen>
#include <QSlider>
#include <QStackedWidget>
#include <QTableView>
#include <QThread>
#include <QTimer>
#include <QWheelEvent>
#include <iostream>

using gamenotify::desktop::FluentWindow;
void expect(bool condition,const char* message){if(!condition)throw std::runtime_error(message);}
void pump(){QCoreApplication::processEvents();QCoreApplication::sendPostedEvents(nullptr,QEvent::DeferredDelete);QThread::msleep(5);}
void settle(int ms=250){QElapsedTimer timer;timer.start();while(timer.elapsed()<ms)pump();}
template<class F>void waitFor(F ready,const char* message,int timeout=14000){QElapsedTimer timer;timer.start();while(!ready()&&timer.elapsed()<timeout)pump();expect(ready(),message);}
template<class T>T* control(QObject& root,const char* name){auto* value=root.findChild<T*>(name);if(!value)throw std::runtime_error(std::string("missing control: ")+name);return value;}
void step(const char* value){std::cout<<"PASS "<<value<<std::endl;}
QDateTime civilFields(const QDateTime& local) {
    return QDateTime(local.date(), local.time(), Qt::UTC);
}
void choose(QComboBox* box,const QString& value){const int index=box->findData(value);expect(index>=0,"combo choice missing");box->setCurrentIndex(index);settle(120);}
void confirmClick(QPushButton* button,int answer=QMessageBox::Yes){QTimer timer;bool handled=false;timer.setInterval(20);QObject::connect(&timer,&QTimer::timeout,[&]{if(auto* box=qobject_cast<QMessageBox*>(QApplication::activeModalWidget())){handled=true;box->done(answer);}});timer.start();button->click();timer.stop();expect(handled,"confirmation dialog did not open");}
class InputWindowWatch : public QObject {
public:
    int shows = 0;
    bool eventFilter(QObject* object, QEvent* event) override {
        if (event->type() == QEvent::Show) {
            if (auto* input = qobject_cast<QLineEdit*>(object); input && input->isWindow()) ++shows;
        }
        return QObject::eventFilter(object, event);
    }
};
int main(int argc,char** argv){
    QCoreApplication::setAttribute(Qt::AA_EnableHighDpiScaling);QCoreApplication::setAttribute(Qt::AA_UseHighDpiPixmaps);
    QApplication app(argc,argv);app.setOrganizationName("GameNotify");app.setApplicationName("GameNotify-QA");eApp->init();
    try{
        expect(app.arguments().size()>=2,"PORT required");const quint16 port=static_cast<quint16>(app.arguments()[1].toUInt());
        const bool layoutOnly=app.arguments().contains("--layout-only");
        const bool fallbackOnly=app.arguments().contains("--fallback-only");
        const bool retryOnly=app.arguments().contains("--retry-only");
        const bool expiryRetry=app.arguments().contains("--expiry-retry");
        const bool materialsOnly=app.arguments().contains("--materials-only");
        const QString journalAction = qEnvironmentVariable("GAMENOTIFY_TEST_JOURNAL_ACTION");
        const QString tag=qEnvironmentVariable("GAMENOTIFY_TEST_TAG"),playerId=qEnvironmentVariable("GAMENOTIFY_TEST_PLAYER_ID");
        const QString imageDir=qEnvironmentVariable("GAMENOTIFY_TEST_SCREEN_DIR");QDir().mkpath(imageDir);
        gamenotify::desktop::AppearanceStore store;store.settings().remove("window/geometry");
        InputWindowWatch inputWatch;app.installEventFilter(&inputWatch);
        FluentWindow window;
        expect(inputWatch.shows == 0, "startup displayed standalone input windows");
        window.show();
        if (!layoutOnly) window.resize(1100, 760);
        settle();
        auto line=[&](const char* name){return control<QLineEdit>(window,name);};auto button=[&](const char* name){return control<QPushButton>(window,name);};auto label=[&](const char* name){return control<QLabel>(window,name);};
        expect(!window.findChild<QComboBox*>("loginRole"),"login still asks for a role");auto* stack=control<QStackedWidget>(window,"pageStack");auto* tasks=control<QTableView>(window,"taskTable");auto* messages=control<QListWidget>(window,"messageList");auto* message=control<QTextEdit>(window,"messageBody");auto* body=control<QPlainTextEdit>(window,"noticeBody");
        expect(window.thread() == QThread::currentThread() && tasks->thread() == window.thread(),
               "the desktop controls left the Qt GUI thread");
        auto snapshot=[&](const char* name){settle(300);expect(window.grab().save(QDir(imageDir).filePath(QString::fromLatin1(name)+".png")),"screenshot write failed");};
        auto login=[&](const QString& user,const QString& password,const QString& expectedRole){waitFor([&]{return button("loginButton")->isEnabled();},"login service not ready");line("loginUsername")->setText(user);line("loginPassword")->setText(password);button("loginButton")->click();waitFor([&]{return !window.account().isEmpty();},"real login did not complete");expect(window.account().value("role").toString()==expectedRole,"account role was not detected automatically");settle();expect(line("loginPassword")->text().isEmpty(),"password retained after login");};
        auto loginAdmin=[&]{login(qEnvironmentVariable("GAMENOTIFY_TEST_APP_USERNAME"),qEnvironmentVariable("GAMENOTIFY_TEST_APP_PASSWORD"),"admin");};
        auto loginPlayer=[&]{login(qEnvironmentVariable("GAMENOTIFY_TEST_PLAYER_USERNAME"),qEnvironmentVariable("GAMENOTIFY_TEST_PLAYER_PASSWORD"),"player");};
        auto logout=[&]{button("logoutButton")->click();waitFor([&]{return window.account().isEmpty();},"logout incomplete");expect(tasks->model()->rowCount()==0&&messages->count()==0&&message->toPlainText().isEmpty()&&body->toPlainText().isEmpty(),"private content survived logout");expect(!stack->property("transitionActive").toBool(),"private animation survived logout");};
        auto* theme=control<QComboBox>(window,"themeChoice");auto* background=control<QComboBox>(window,"backgroundChoice");auto* material=control<QComboBox>(window,"materialChoice");
        const auto picker = [&](bool single) {
            button(single ? "chooseDiagnosticPlayer" : "choosePlayers")->click();
            QPointer<QDialog> dialog;
            waitFor([&] {
                for (auto* candidate : window.findChildren<QDialog*>("playerPicker")) {
                    if (!candidate->isVisible()) continue;
                    dialog = candidate;
                    return true;
                }
                return false;
            }, "a visible picker did not open");
            auto* search = control<QLineEdit>(*dialog, "playerSearch");
            search->setText(playerId);
            auto* list = control<QListWidget>(*dialog, "playerList");
            const auto playerReady = [&] {
                return dialog && list->count() == 1 && list->item(0)->data(Qt::UserRole).toString() == playerId;
            };
            waitFor(playerReady, "player search did not return the actual player in the open dialog");
            auto* apply = control<QPushButton>(*dialog, "applyPlayers");
            if (single) {
                list->setCurrentRow(0);
                expect(apply->isEnabled(), "matching diagnostic player could not be confirmed");
                search->setText(tag + "-unmatched");
                expect(list->count() == 0 && !apply->isEnabled(), "search edit left the old diagnostic player selectable");
                search->setText(playerId);
                waitFor(playerReady, "diagnostic player did not return after editing search");
                list->setCurrentRow(0);
            } else {
                list->item(0)->setCheckState(Qt::Checked);
            }
            apply->click();
            settle();
        };
        window.connectToServer(port);waitFor([&]{return button("loginButton")->isEnabled();},"hello verification failed");
        if(materialsOnly){
            auto* surface=control<QWidget>(window,"backgroundSurface");const auto baseline=surface->grab().toImage().pixelColor(4,100);
            for(const auto& entry:{qMakePair(QString("system-mica"),ElaApplicationType::Mica),qMakePair(QString("system-acrylic"),ElaApplicationType::Acrylic)}){
                eApp->setWindowDisplayMode(entry.second);settle(600);
                expect(surface->grab().toImage().pixelColor(4,100)==baseline,"system material changed opaque local background unexpectedly");
                const auto capture=window.screen()->grabWindow(window.winId());expect(!capture.isNull()&&capture.save(QDir(imageDir).filePath(entry.first+".png")),"system backdrop native capture failed");
            }
            eApp->setWindowDisplayMode(ElaApplicationType::Normal);settle();snapshot("system-normal-fallback");window.close();step("Mica and Acrylic attempted on native Windows; opaque local background retained; ordinary fallback usable");return 0;
        }
        expect(!window.navigate("tasks"),"guest entered business page");snapshot(layoutOnly?"dpi-login":"01-login-light");
        if (!layoutOnly && !fallbackOnly && !retryOnly && !expiryRetry && journalAction.isEmpty()) {
            auto* user = line("loginUsername");
            auto* password = line("loginPassword");
            auto* show = control<QCheckBox>(window, "showPassword");
            user->setFocus();
            QTest::keyClick(user, Qt::Key_Tab);
            expect(password->hasFocus(), "Tab did not move from account to password");
            QTest::keyClick(password, Qt::Key_Tab);
            expect(show->hasFocus(), "Tab did not reach the show-password checkbox");
            QTest::keyClick(show, Qt::Key_Space);
            expect(password->echoMode() == QLineEdit::Normal, "Space did not show the password");
            QTest::keyClick(show, Qt::Key_Space);
            expect(password->echoMode() == QLineEdit::Password, "Space did not hide the password again");
            QTest::keyClick(show, Qt::Key_Tab, Qt::ShiftModifier);
            expect(password->hasFocus(), "Shift+Tab did not return to password");
            step("native sign-in keyboard order and password visibility");
        }
        if (!journalAction.isEmpty()) {
            loginAdmin();
            expect(window.navigate("create"), "journal fixture cannot open composer");
            const auto title = "Qt5C-" + tag + "-journal";
            const auto contents = QStringLiteral("待确认恢复验证，通知正文仅供合成数据使用。");
            auto* state = label("createState");
            auto* check = button("checkCreation");
            const auto recovered = [&] {
                return line("noticeTitle")->text() == title && body->toPlainText() == contents && check->isVisible();
            };
            if (journalAction == "invisible" || journalAction == "committed") {
                expect(line("noticeTitle")->text().isEmpty() && body->toPlainText().isEmpty() &&
                       !check->isVisible(), "private or confirmed journal appeared in a fresh session");
                window.close();
                step("no dormant content appeared after authentication");
                return 0;
            }
            if (journalAction == "lookup" || journalAction == "lookup-timeout" || journalAction == "retry") {
                expect(recovered(), "original submission was not restored in a new process");
                snapshot("journal-restored");
                check->click();
                if (journalAction == "lookup-timeout") {
                    waitFor([&] { return state->text().contains(QStringLiteral("暂时无法核对")); },
                            "lookup timeout did not retain recovery", 22000);
                    expect(recovered(), "lookup timeout removed original content");
                    check->click();
                }
                if (journalAction == "retry") {
                    waitFor([&] { return state->text().contains(QStringLiteral("暂未查到")); },
                            "missing receipt did not display a retry action");
                    expect(recovered(), "lookup miss removed original content");
                    button("createNotice")->click();
                }
                waitFor([&] { return label("detailTitle")->text() == title; }, "journal did not resolve to original task");
                window.close();
                step("restored submission resolved to its original notice");
                return 0;
            }
            line("noticeTitle")->setText(title);
            body->setPlainText(contents);
            picker(false);
            control<QRadioButton>(window, "sendImmediate")->setChecked(true);
            if (journalAction == "draft") {
                window.close();
                step("closed an unsent draft");
                return 0;
            }
            button("createNotice")->click();
            if (journalAction == "blocked") {
                expect(state->text().contains(QStringLiteral("本次未发送")), "unavailable journal did not block sending");
                window.close();
                step("unavailable or corrupt local state did not send");
                return 0;
            }
            if (journalAction == "compatibility") {
                waitFor([&] { return label("detailTitle")->text() == title; }, "legacy service could not accept a new client");
                window.close();
                step("legacy service accepted creation from the new desktop");
                return 0;
            }
            if (journalAction == "terminate") {
                waitFor([] { return false; }, "test parent did not terminate this window", 25000);
            }
            const auto marker = qEnvironmentVariable("GAMENOTIFY_TEST_JOURNAL_MARKER");
            waitFor([&] { return QFile::exists(marker); }, "test did not observe outbound submission");
            if (journalAction == "logout") {
                confirmClick(button("logoutButton"));
                expect(window.account().isEmpty() && body->toPlainText().isEmpty(), "logout left draft visible");
                loginAdmin();
                expect(recovered(), "same account could not restore after explicit logout");
                step("logout cleared private widgets and original login restored the pending submission");
            }
            if (journalAction == "credentials") {
                const auto user = qEnvironmentVariable("GAMENOTIFY_TEST_RENAMED_ADMIN");
                const auto oldPass = qEnvironmentVariable("GAMENOTIFY_TEST_APP_PASSWORD");
                const auto newPass = qEnvironmentVariable("GAMENOTIFY_TEST_NEW_PASSWORD");
                window.navigate("profile");
                line("newUsername")->setText(user);
                line("usernamePassword")->setText(oldPass);
                button("changeUsernameButton")->click();
                waitFor([&] { return window.account().isEmpty(); }, "rename did not invalidate active session");
                expect(body->toPlainText().isEmpty(), "rename left private draft visible");
                login(user, oldPass, "admin");
                expect(recovered(), "pending creation did not follow original account after rename");
                window.navigate("profile");
                line("oldPassword")->setText(oldPass);
                line("newPassword")->setText(newPass);
                line("confirmPassword")->setText(newPass);
                button("changePasswordButton")->click();
                waitFor([&] { return window.account().isEmpty(); }, "password change did not invalidate active session");
                expect(body->toPlainText().isEmpty(), "password change left private draft visible");
                step("renaming and changing credentials invalidated UI sessions without losing private recovery");
            }
            window.close();
            step("closed the native window with the creation response still held");
            return 0;
        }
        if(!layoutOnly&&!fallbackOnly&&!retryOnly&&!expiryRetry){
            line("loginUsername")->setText(qEnvironmentVariable("GAMENOTIFY_TEST_APP_USERNAME"));line("loginPassword")->setText("wrong-password");button("loginButton")->click();waitFor([&]{return label("loginError")->text().contains(QStringLiteral("账号或密码"));},"wrong password feedback absent");expect(window.account().isEmpty(),"bad password authenticated");snapshot("02-login-error");
            loginPlayer();expect(!window.navigate("tasks")&&!window.navigate("create"),"player entered administrator pages");logout();step("native login failure and automatic player role recognition");
        }
        loginAdmin();const QString adminId=window.account().value("id").toString();waitFor([&]{return tasks->model()->rowCount()>0;},"task list not loaded");
        if (expiryRetry) {
            const QString title = "Qt5C-" + tag + "-expiry";
            window.navigate("create");
            line("noticeTitle")->setText(title);
            body->setPlainText(QStringLiteral("真实提交已落库，登录过期后用相同的通知内容继续确认。"));
            picker(false);
            auto* timeEdit = control<QDateTimeEdit>(window, "sendTime");
            const auto executeAt = QDateTime::currentDateTime().addSecs(11);
            timeEdit->setDateTime(civilFields(executeAt));
            button("createNotice")->click();
            waitFor([&] { return window.account().isEmpty() && label("loginError")->text().contains(QStringLiteral("过期")); },
                    "local expiry did not return to login on the healthy socket");
            expect(line("noticeTitle")->text().isEmpty() && body->toPlainText().isEmpty() &&
                       tasks->model()->rowCount() == 0 && messages->count() == 0,
                   "expired account left draft or list data visible");
            expect(button("loginButton")->isEnabled(), "healthy connection required manual reconnect");
            step("local expiry hid private data without a transport reconnect");
            loginAdmin();
            expect(line("noticeTitle")->text() == title, "same-account expiry lost the pending creation");
            expect(timeEdit->dateTime() == civilFields(executeAt), "same-account expiry changed the scheduled fields");
            button("createNotice")->click();
            waitFor([&] { return label("detailTitle")->text() == title; }, "retry did not confirm the original saved notice");
            snapshot("retry-same-tcp-expiry");
            window.close();
            step("same account recovered the frozen submission and confirmed the saved notice");
            return 0;
        }
        if(retryOnly){
            const QString title="Qt5C-"+tag+"-retry";window.navigate("create");line("noticeTitle")->setText(title);body->setPlainText(QStringLiteral("创建已提交，但响应丢失时的同账号重连重试。"));picker(false);control<QRadioButton>(window,"sendScheduled")->setChecked(true);const auto time=civilFields(QDateTime::currentDateTime().addSecs(3600));control<QDateTimeEdit>(window,"sendTime")->setDateTime(time);
            button("createNotice")->click();waitFor([&]{return window.account().isEmpty()&&label("loginError")->text().contains(QStringLiteral("断开"));},"dropped committed response did not clear private view");expect(line("noticeTitle")->text().isEmpty()&&body->toPlainText().isEmpty(),"disconnect left draft visible");button("loginReconnect")->click();loginAdmin();waitFor([&]{return line("noticeTitle")->text()==title;},"same-account retry draft not restored");expect(control<QRadioButton>(window,"sendScheduled")->isChecked()&&control<QDateTimeEdit>(window,"sendTime")->dateTime().toMSecsSinceEpoch()==time.toMSecsSinceEpoch(),"scheduled retry changed frozen time/mode");
            line("noticeTitle")->setText(title+"-changed");confirmClick(button("createNotice"),QMessageBox::No);expect(line("noticeTitle")->text()==title+"-changed","declined new operation unexpectedly submitted");line("noticeTitle")->setText(title);button("createNotice")->click();waitFor([&]{return label("detailTitle")->text()==title&&button("cancelTask")->property("noticeStatus")=="scheduled";},"idempotent recovery did not return original notice");snapshot("retry-reconnected-draft");window.close();step("committed response loss clears view; same-account scheduled retry preserves request/content and confirms original notice");return 0;
        }
        if(fallbackOnly){
            button("healthButton")->click();auto* health=control<QDialog>(window,"healthDialog");auto* text=control<QLabel>(*health,"healthText");
            waitFor([&]{return text->text().contains(QStringLiteral("Redis 加速"));},"Redis healthy mode not visible");expect(health->grab().save(QDir(imageDir).filePath("redis-healthy.png")),"Redis status capture failed");
            QFile signal(qEnvironmentVariable("GAMENOTIFY_TEST_REDIS_STOP_FILE"));expect(signal.open(QIODevice::WriteOnly),"Redis stop marker unavailable");signal.write("ready");signal.close();
            QTimer poll;poll.setInterval(300);QObject::connect(&poll,&QTimer::timeout,[&]{control<QPushButton>(*health,"healthRefresh")->click();});poll.start();waitFor([&]{return text->text().contains(QStringLiteral("MySQL 接管"));},"Redis outage mode not visible");poll.stop();expect(health->grab().save(QDir(imageDir).filePath("redis-fallback.png")),"fallback status capture failed");control<QPushButton>(*health,"healthClose")->click();settle();
            const QString title="Qt5C-"+tag+"-fallback",content=QStringLiteral("Redis 中断期间，由 MySQL 接管后完成原生界面创建与真实投递。");window.navigate("create");line("noticeTitle")->setText(title);body->setPlainText(content);picker(false);control<QRadioButton>(window,"sendImmediate")->setChecked(true);button("createNotice")->click();waitFor([&]{return label("detailTitle")->text()==title&&button("cancelTask")->property("noticeStatus")=="succeeded";},"fallback notice not delivered");button("closeTask")->click();settle();logout();loginPlayer();waitFor([&]{return message->toPlainText()==content;},"fallback own message not received");snapshot("redis-player-receipt");window.close();step("live Redis outage visible and real native create-to-player delivery via MySQL fallback");return 0;
        }
        snapshot(layoutOnly?"dpi-admin-tasks":"03-admin-tasks-light");
        if (layoutOnly) {
            const auto workArea = window.screen()->availableGeometry();
            const auto frame = window.frameGeometry();
            std::cout << "Native work area " << workArea.width() << 'x' << workArea.height()
                      << " at " << workArea.x() << ',' << workArea.y()
                      << ", window frame " << frame.width() << 'x' << frame.height()
                      << " at " << frame.x() << ',' << frame.y() << std::endl;
            expect(workArea.contains(frame),
                   "startup geometry did not fit the scaled desktop work area");
            window.navigate("create");
            expect(button("createNotice")->visibleRegion().contains(button("createNotice")->rect()),
                   "creation action is clipped on the scaled desktop");
            auto* timestamp = control<QDateTimeEdit>(window, "sendTime")->findChild<QLineEdit*>();
            expect(timestamp && timestamp->contentsRect().width() >=
                   timestamp->fontMetrics().horizontalAdvance(timestamp->text()) +
                   timestamp->textMargins().left() + timestamp->textMargins().right() + 4,
                   "the complete scheduled timestamp does not fit the native field");
            snapshot("dpi-admin-create");

            auto* chooseTargets = button("choosePlayers");
            auto* composer = control<QScrollArea>(window, "createPage");
            if (composer->verticalScrollBar()->maximum() > 0) {
                expect(composer->verticalScrollBar()->isVisible(), "the scaled composer did not show its scroll affordance");
            }
            composer->ensureWidgetVisible(chooseTargets);
            expect(!chooseTargets->visibleRegion().isEmpty(), "player selection is unreachable by scrolling");
            chooseTargets->setFocus();
            QTest::keyClick(chooseTargets, Qt::Key_Space);
            auto* dialog = control<QDialog>(window, "playerPicker");
            waitFor([&] { return dialog->isActiveWindow(); }, "player dialog did not activate");
            expect(dialog->screen()->availableGeometry().contains(dialog->geometry()),
                   "player dialog did not fit the scaled desktop work area");
            expect(!control<QPushButton>(*dialog, "applyPlayers")->visibleRegion().isEmpty(),
                   "player dialog confirmation is clipped");
            auto* playerList = control<QListWidget>(*dialog, "playerList");
            waitFor([&] { return playerList->count() > 0; }, "player results did not load at the scaled size");
            expect(dialog->grab().save(QDir(imageDir).filePath("dpi-player-picker.png")),
                   "player dialog screenshot write failed");
            dialog->reject();
            window.navigate("settings");
            snapshot("dpi-settings");
            logout();
            loginPlayer();
            choose(theme, "dark");
            choose(background, "aurora");
            choose(material, "glass");
            expect(!message->visibleRegion().isEmpty(), "player reading area is clipped");
            snapshot("dpi-player-inbox");
            window.close();
            std::cout << "PASS native layout at Qt scale " << qgetenv("QT_SCALE_FACTOR").constData() << std::endl;
            return 0;
        }
        expect(button("themeShortcut")->accessibleName().contains(QStringLiteral("主题")),
               "title bar theme control has no accessible label");
        window.activateWindow();
        waitFor([&] { return window.isActiveWindow(); }, "the desktop was not active for the shortcut check");
        tasks->setFocus();
        QTest::keyClick(tasks, Qt::Key_K, Qt::ControlModifier);
        waitFor([&] { return line("taskSearch")->hasFocus(); }, "Ctrl+K did not focus the task search");
        line("taskSearch")->setText(tag);button("taskRefresh")->click();waitFor([&]{return tasks->model()->rowCount()==30&&button("tasksMore")->isEnabled();},"task cursor first page failed");
        line("taskSearch")->setText(tag + "-no-match");
        button("tasksMore")->click();
        expect(button("tasksMore")->isEnabled(), "editing a query submitted the previous query's cursor");
        waitFor([&]{return tasks->model()->rowCount()==0&&!button("tasksMore")->isEnabled();},"new task query carried old pagination");
        line("taskSearch")->setText(tag);button("taskRefresh")->click();waitFor([&]{return tasks->model()->rowCount()==30&&button("tasksMore")->isEnabled();},"first page did not recover after search");
        button("tasksMore")->click();waitFor([&]{return tasks->model()->rowCount()==31;},"task cursor continuation failed");
        expect(label("tasksCount")->text().contains(QStringLiteral("手动刷新")), "paged task list did not explain its refresh behavior");
        tasks->verticalScrollBar()->setValue(tasks->verticalScrollBar()->maximum());button("tasksTop")->click();expect(tasks->verticalScrollBar()->value()==0,"top action failed");
        line("taskSearch")->setText(tag+"-absent");button("taskRefresh")->click();waitFor([&]{return tasks->model()->rowCount()==0;},"empty task query failed");snapshot("04-task-empty");
        line("taskSearch")->setText(QString(121,'x'));button("taskRefresh")->click();waitFor([&]{return label("tasksState")->property("severity")=="error";},"query error not visible");snapshot("05-task-query-error");
        line("taskSearch")->setText(tag+"-absent");button("taskRefresh")->click();line("taskSearch")->setText(tag);button("taskRefresh")->click();waitFor([&]{return tasks->model()->rowCount()==30&&tasks->model()->index(0,0).data().toString().contains(tag);},"latest task query was overwritten");step("real task search, filtering, cursor paging and late query isolation");
        tasks->setFocus(Qt::TabFocusReason);
        waitFor([&] { return tasks->hasFocus(); }, "the task table did not receive focus");
        QTest::keyClick(tasks, Qt::Key_Tab);
        expect(!tasks->hasFocus(), "Tab was trapped in the task table cells");
        window.navigate("create");button("createNotice")->click();expect(label("createState")->property("severity")=="error","empty draft accepted");
        auto* titleInput = line("noticeTitle");
        titleInput->setFocus();
        QInputMethodEvent composition(QStringLiteral("donggang"), {});
        QApplication::sendEvent(titleInput, &composition);
        expect(titleInput->text().isEmpty(), "uncommitted IME input changed the draft title");
        QInputMethodEvent committedText;
        committedText.setCommitString(QStringLiteral("冬港远征"));
        QApplication::sendEvent(titleInput, &committedText);
        expect(titleInput->text() == QStringLiteral("冬港远征"), "IME commit lost the Chinese title");
        titleInput->clear();
        step("Qt input composition preserves the draft until the Chinese text is committed");
        body->setFocus();
        QTest::keyClick(body, Qt::Key_Tab);
        expect(!body->hasFocus() && body->toPlainText().isEmpty(), "Tab kept focus in the notice body or inserted text");
        auto* recipients = button("choosePlayers");
        recipients->setFocus();
        QTest::keyClick(recipients, Qt::Key_Space);
        auto* dialog = control<QDialog>(window, "playerPicker");
        auto* searchPlayer = control<QLineEdit>(*dialog, "playerSearch");
        auto* list = control<QListWidget>(*dialog, "playerList");
        expect(!searchPlayer->accessibleName().isEmpty(), "player search is missing an accessible name");
        waitFor([&] { return dialog->isActiveWindow() && searchPlayer->hasFocus(); },
                "opening the player picker did not focus its search");
        searchPlayer->setText(tag);
        waitFor([&] { return list->count() == 50 && control<QPushButton>(*dialog, "playerMore")->isEnabled(); },
                "player first page failed");
        QTest::keyClick(searchPlayer, Qt::Key_Tab);
        expect(list->hasFocus(), "Tab from player search did not reach the results");
        list->setCurrentRow(0);
        QTest::keyClick(list, Qt::Key_Space);
        expect(list->item(0)->checkState() == Qt::Checked, "Space did not select a player");
        const auto checkedPlayer = list->item(0)->data(Qt::UserRole);
        auto* morePlayers = control<QPushButton>(*dialog, "playerMore");
        searchPlayer->setText(playerId);
        expect(list->count() == 0 && !morePlayers->isEnabled(), "edited player search left obsolete rows selectable");
        searchPlayer->setText(tag);
        waitFor([&] { return list->count() == 50 && morePlayers->isEnabled(); }, "player search did not reload the first page");
        expect(list->item(0)->data(Qt::UserRole) == checkedPlayer && list->item(0)->checkState() == Qt::Checked,
               "editing the query discarded an explicitly selected recipient");
        control<QPushButton>(*dialog,"playerMore")->click();waitFor([&]{return list->count()==60;},"player cursor continuation failed");control<QPushButton>(*dialog,"selectVisiblePlayers")->click();expect(control<QLabel>(*dialog,"playerSelectionCount")->text().contains("60"),"visible selection failed");control<QPushButton>(*dialog,"clearPlayers")->click();expect(control<QLabel>(*dialog,"playerSelectionCount")->text().contains("0"),"clear selection failed");
        QTest::keyClick(list, Qt::Key_Escape);
        waitFor([&] { return recipients->hasFocus(); }, "closing the picker did not restore focus to the opener");
        step("native task search shortcut, player picker keyboard traversal and focus return");
        picker(false);
        const auto chipName = "target_" + playerId;
        auto* chip = control<QPushButton>(window, qPrintable(chipName));
        chip->click();
        expect(chip->isHidden(), "removed player is still visible");
        waitFor([&] { return !window.findChild<QPushButton*>(chipName); }, "removed player chip was not destroyed");
        picker(false);
        const QString immediateTitle="Qt5C-"+tag+"-immediate",futureTitle="Qt5C-"+tag+"-future",bodyText=QStringLiteral("原生桌面验收：这条消息由真实服务投递。\n\n活动时间：本周末\n奖励：活动礼包\n\n<html>按纯文本显示，不作为标记执行。</html>");
        line("noticeTitle")->setText(immediateTitle);body->setPlainText(bodyText);control<QRadioButton>(window,"sendImmediate")->setChecked(true);window.navigate("profile");window.navigate("create");expect(line("noticeTitle")->text()==immediateTitle,"navigation lost draft");snapshot("06-admin-create-light");
        body->setPlainText(QString(1400,QChar(0x4e2d)));button("createNotice")->click();expect(label("createState")->property("severity")=="error","UTF8 body limit not enforced");body->setPlainText(bodyText);
        auto* createArea = control<QScrollArea>(window, "createPage");
        const auto actionPosition = button("createNotice")->mapTo(&window, QPoint());
        createArea->verticalScrollBar()->setValue(createArea->verticalScrollBar()->maximum());
        settle();
        expect(createArea->horizontalScrollBar()->maximum() == 0, "create form horizontal overflow");
        expect(button("createNotice")->isVisible() && button("createNotice")->mapTo(&window, QPoint()) == actionPosition,
               "create action moved when the editor scrolled");
        snapshot("21-create-actions-visible");
        button("createNotice")->click();button("createNotice")->click();waitFor([&]{return control<QWidget>(window,"taskDetails")->isVisible()&&label("detailTitle")->text()==immediateTitle;},"real native creation failed");
        waitFor([&]{return button("cancelTask")->property("noticeStatus")=="succeeded"&&label("detailEvents")->text().contains(QStringLiteral("发送成功"));},"automatic delivery or actual execution timeline missing");
        expect(label("detailEvents")->isVisible()&&label("detailEvents")->text().contains(QStringLiteral("通知已创建"))&&label("detailEvents")->text().contains(QStringLiteral("开始发送")),"execution timeline is not visible in the selected task");
        snapshot("07-task-detail");expect(!button("cancelTask")->isEnabled(),"delivered task cancel remained enabled");button("closeTask")->click();settle();step("real create, UTF8 validation, draft preservation, automatic delivery and visible execution timeline");
        window.navigate("create");line("noticeTitle")->setText(futureTitle);body->setPlainText(QStringLiteral("定时通知取消验收"));picker(false);control<QDateTimeEdit>(window,"sendTime")->setDateTime(civilFields(QDateTime::currentDateTime().addSecs(3600)));button("createNotice")->click();waitFor([&]{return label("detailTitle")->text()==futureTitle&&button("cancelTask")->isEnabled();},"scheduled creation failed");confirmClick(button("cancelTask"),QMessageBox::No);expect(button("cancelTask")->property("noticeStatus")=="scheduled","cancel decline changed task");confirmClick(button("cancelTask"));waitFor([&]{return button("cancelTask")->property("noticeStatus")=="canceled";},"real cancel failed");expect(!button("cancelTask")->isEnabled(),"canceled task remained enabled");snapshot("08-task-canceled");button("closeTask")->click();settle();
        button("stat_canceled")->click();line("taskSearch")->setText(futureTitle);button("taskRefresh")->click();waitFor([&]{return tasks->model()->rowCount()==1 && button("stat_canceled")->isChecked();},"canceled filter failed");step("native cancellation confirmation and terminal-state filtering");
        window.navigate("inbox");
        auto* delivery = control<QTableWidget>(window, "deliveryRecords");
        auto* timeline = control<QPlainTextEdit>(window, "deliveryTimeline");
        waitFor([&] { return delivery->rowCount() > 0 && label("diagnosticsMode")->text().contains(QStringLiteral("MySQL")); },
                "real delivery records or service health missing");
        waitFor([&] { return label("diagnosticsPending")->text() == "0" &&
            label("diagnosticsChecked")->text().contains(QStringLiteral("上次自动投递")); },
            "the diagnostics page did not show the real due queue and delivery time");
        int deliveredRow = -1;
        for (int row = 0; row < delivery->rowCount(); ++row) {
            if (delivery->item(row, 1)->text() == immediateTitle) deliveredRow = row;
        }
        expect(deliveredRow >= 0, "new notification absent from delivery records");
        delivery->selectRow(deliveredRow);
        waitFor([&] { return timeline->toPlainText().contains(QStringLiteral("发送成功")); }, "delivery timeline missing real success");
        snapshot("09a-admin-delivery-records");
        button("deliverySource")->click();
        waitFor([&] { return label("detailTitle")->text() == immediateTitle; }, "delivery source did not open the correct task");
        window.navigate("inbox");
        control<QTabWidget>(window, "inboxTabs")->setCurrentIndex(1);
        picker(true);
        try { waitFor([&]{return message->toPlainText()==bodyText&&button("messageSource")->isVisible();},"administrator delivery diagnosis failed"); }
        catch(...){snapshot("diagnosis-failure");std::cout<<"DIAG count="<<messages->count()<<" body="<<message->toPlainText().size()<<" expected="<<bodyText.size()<<" source="<<button("messageSource")->isVisible()<<" player="<<line("diagnosticPlayer")->text().toUtf8().constData()<<" state="<<label("inboxState")->text().toUtf8().constData()<<std::endl;throw;}
        snapshot("09-admin-diagnosis");button("messageSource")->click();waitFor([&]{return label("detailTitle")->text()==immediateTitle;},"message source action failed");button("closeTask")->click();settle();
        button("healthButton")->click();
        auto* health = control<QDialog>(window, "healthDialog");
        waitFor([&] { return control<QLabel>(*health, "healthText")->text().contains(QStringLiteral("MySQL")); }, "admin health unavailable");
        auto* runDue = control<QPushButton>(*health, "healthRunDue");
        runDue->click();
        expect(!runDue->isEnabled(), "the running request did not block a duplicate click");
        waitFor([&] { return runDue->isEnabled(); }, "the service did not complete the manual due request");
        settle(450);
        expect(label("footerStatus")->text().contains(QStringLiteral("到期处理完成")),
               "health polling replaced the manual delivery result before it could be read");
        expect(health->grab().save(QDir(imageDir).filePath("10-admin-health.png")), "admin health capture failed");
        control<QPushButton>(*health, "healthClose")->click();
        settle();
        step("administrator diagnosis, message source and live status actions");
        window.navigate("settings");choose(theme,"dark");choose(background,"mist");choose(material,"glass");control<QSlider>(window,"panelOpacity")->setValue(72);control<QSlider>(window,"backgroundBlur")->setValue(22);snapshot("11-settings-dark-glass");
        QImage image(2400,1200,QImage::Format_RGB32);QPainter painter(&image);QLinearGradient gradient(0,0,2400,1200);gradient.setColorAt(0,QColor("#5174b8"));gradient.setColorAt(.5,QColor("#65bfc8"));gradient.setColorAt(1,QColor("#9979b6"));painter.fillRect(image.rect(),gradient);painter.end();const QString source=QDir(imageDir).filePath("import-source.png");expect(image.save(source),"image fixture write failed");expect(window.importBackground(source),"valid local background rejected");QFile::remove(source);
        expect(QImage(store.imagePath(adminId)).width()<=1920,"import cache not bounded");QFile bad(QDir(imageDir).filePath("bad-image.png"));bad.open(QIODevice::WriteOnly);bad.write("broken-image");bad.close();expect(!window.importBackground(bad.fileName()),"broken image accepted");expect(background->currentData()=="custom","bad image replaced current background");
        const QString cache=store.imagePath(adminId),backup=cache+".qa-backup";expect(QFile::copy(cache,backup)&&QFile::remove(cache),"cache loss fixture failed");choose(background,"none");choose(background,"custom");expect(label("backgroundState")->text().contains(QStringLiteral("不可用")),"missing cache feedback absent");snapshot("22-background-cache-missing");QFile corrupt(cache);expect(corrupt.open(QIODevice::WriteOnly),"cache corruption fixture failed");corrupt.write("invalid-png");corrupt.close();choose(background,"none");choose(background,"custom");expect(label("backgroundState")->property("severity")=="error","corrupt cache feedback absent");expect(QFile::remove(cache)&&QFile::rename(backup,cache),"cache restore fixture failed");choose(background,"none");choose(background,"custom");
        QImage wide(9000,1,QImage::Format_RGB32);wide.fill(Qt::red);const QString large=QDir(imageDir).filePath("large-image.png");wide.save(large);expect(!window.importBackground(large),"oversized dimensions accepted");
        choose(theme,"system");expect(window.property("darkTheme").toBool()==gamenotify::desktop::systemDark(),"system theme incorrect");choose(theme,"dark");choose(material,"soft");expect(window.property("appearanceMaterial")=="soft","soft material not applied");choose(material,"glass");
        const int rowHeight = tasks->verticalHeader()->defaultSectionSize();
        control<ElaToggleSwitch>(window,"compactChoice")->setIsToggled(true);expect(tasks->verticalHeader()->defaultSectionSize()==36 && rowHeight==44,"compact row sizing failed");control<ElaToggleSwitch>(window,"animationChoice")->setIsToggled(false);window.navigate("profile");expect(!stack->property("transitionActive").toBool(),"disabled page animation still running");window.navigate("settings");
        auto* surface=dynamic_cast<gamenotify::desktop::BackgroundSurface*>(control<QWidget>(window,"backgroundSurface"));expect(surface,"surface type incorrect");settle(200);const int rebuilds=surface->rebuildCount();for(int i=0;i<5;++i)window.grab();expect(surface->rebuildCount()==rebuilds,"paint rebuilt blur cache");
        for(const auto& size:{QSize(1024,768),QSize(1280,800)}){window.resize(size);settle();auto* area=control<QScrollArea>(window,"settingsPage");expect(area->horizontalScrollBar()->maximum()==0,"settings horizontal overflow");area->verticalScrollBar()->setValue(area->verticalScrollBar()->maximum());snapshot(size.width()==1024?"12-settings-1024-bottom":"13-settings-1280-bottom");area->verticalScrollBar()->setValue(0);}
        auto* settingsArea=control<QScrollArea>(window,"settingsPage");settingsArea->verticalScrollBar()->setValue(0);const QPoint point=settingsArea->viewport()->rect().center();QWheelEvent wheel(point,settingsArea->viewport()->mapToGlobal(point),QPoint(),QPoint(0,-120),Qt::NoButton,Qt::NoModifier,Qt::NoScrollPhase,false);QApplication::sendEvent(settingsArea->viewport(),&wheel);settle();expect(settingsArea->verticalScrollBar()->value()>0,"native wheel scroll did not move settings");
        window.resize(1100,760);window.navigate("tasks");snapshot("14-admin-custom-background");expect(store.load(adminId).theme=="dark"&&store.load(adminId).background=="custom","admin preferences did not persist");step("native theme, materials, image validation/cache/loss, density, animation, wheel scrolling and resize");
        logout();expect(!window.property("darkTheme").toBool(),"guest inherited private theme");loginPlayer();const QString accountId=window.account().value("id").toString();expect(!button("nav_tasks")->isVisible()&&!button("nav_create")->isVisible()&&!window.navigate("tasks"),"player entered manager UI");expect(!line("diagnosticPlayer")->isVisible()&&!button("messageSource")->isVisible(),"player diagnosis controls visible");waitFor([&]{return message->toPlainText()==bodyText;},"player did not read real own message");snapshot("15-player-inbox-light");
        button("healthButton")->click();health=control<QDialog>(window,"healthDialog");waitFor([&]{return control<QLabel>(*health,"healthText")->text().contains(QStringLiteral("我的消息服务"));},"player health failed");expect(!health->findChild<QPushButton*>("healthRunDue")&&!control<QLabel>(*health,"healthText")->text().contains("MySQL"),"player health exposed administrator diagnostics");expect(health->grab().save(QDir(imageDir).filePath("16-player-health.png")),"health screenshot failed");control<QPushButton>(*health,"healthClose")->click();settle();
        window.navigate("settings");choose(theme,"dark");choose(background,"aurora");choose(material,"glass");control<QSlider>(window,"panelOpacity")->setValue(78);window.navigate("inbox");snapshot("17-player-inbox-dark-glass");
        line("inboxSearch")->setText(tag + "absent");
        button("inboxRefresh")->click();
        waitFor([&] {
            return messages->count() == 0 && message->toPlainText().isEmpty() && !button("messageSource")->isVisible();
        }, "an empty inbox search left previous reading content visible");
        snapshot("18-player-empty");
        line("inboxSearch")->clear();
        button("inboxRefresh")->click();
        waitFor([&] { return message->toPlainText() == bodyText; }, "inbox refresh failed");
        window.navigate("settings");confirmClick(button("resetAppearance"));expect(store.load(accountId).theme=="light"&&store.load(adminId).theme=="dark","reset crossed account boundary");step("player-only pages, reading, private health and account-specific preference reset");
        logout();loginAdmin();expect(window.property("darkTheme").toBool()&&background->currentData()=="custom","admin appearance not restored on login");logout();
        login(qEnvironmentVariable("GAMENOTIFY_TEST_OTHER_USERNAME"),qEnvironmentVariable("GAMENOTIFY_TEST_OTHER_PASSWORD"),"player");waitFor([&]{return label("inboxState")->text().contains(QStringLiteral("暂时没有消息"));},"non-target inbox not empty");expect(messages->count()==0,"non-target received message");logout();loginPlayer();waitFor([&]{return messages->count()==1;},"target did not receive exactly one message");
        QProcess accounts;accounts.start(QCoreApplication::applicationDirPath()+"/gamenotify_accounts.exe",{"disable","--username",qEnvironmentVariable("GAMENOTIFY_TEST_PLAYER_USERNAME")});expect(accounts.waitForFinished(12000)&&accounts.exitCode()==0,"disable fixture failed");button("inboxRefresh")->click();waitFor([&]{return window.account().isEmpty();},"invalidated session kept role");expect(messages->count()==0&&message->toPlainText().isEmpty()&&!control<QWidget>(window,"taskDetails")->isVisible(),"invalidated session kept private contents");
        accounts.start(QCoreApplication::applicationDirPath()+"/gamenotify_accounts.exe",{"enable","--username",qEnvironmentVariable("GAMENOTIFY_TEST_PLAYER_USERNAME")});expect(accounts.waitForFinished(12000)&&accounts.exitCode()==0,"enable fixture failed");snapshot("19-session-invalid");step("role switching, non-target isolation, exactly-once delivery and account invalidation");
        window.connectToServer(static_cast<quint16>(qEnvironmentVariable("GAMENOTIFY_TEST_BAD_PORT").toUInt()));waitFor([&]{return label("loginError")->text().contains(QStringLiteral("无法连接"));},"offline feedback absent");snapshot("20-service-offline");expect(!button("loginButton")->isEnabled(),"offline login enabled");window.connectToServer(port);waitFor([&]{return button("loginButton")->isEnabled();},"reconnect verification failed");step("real offline state and reconnect");
        loginAdmin();
        waitFor([&] {
            bool delivered = false;
            bool canceled = false;
            const auto* model = tasks->model();
            for (int row = 0; row < model->rowCount(); ++row) {
                const auto title = model->index(row, 0).data().toString();
                delivered |= title == immediateTitle;
                canceled |= title == futureTitle;
            }
            return delivered && canceled;
        }, "reconnecting and signing in did not restore the delivered and canceled tasks");
        step("fresh login after reconnect displays persisted delivery and cancellation");
        window.close();expect(inputWatch.shows==0,"player picker displayed a standalone input window");step("startup and player picker have no standalone input windows");step("native desktop flow complete");return 0;
    }catch(const std::exception& error){std::cerr<<"FAIL native fluent desktop: "<<error.what()<<std::endl;return 1;}
}
