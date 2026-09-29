#include "desktop/fluent_window.h"
#include <ElaApplication.h>
#include <ElaToggleSwitch.h>
#include <QApplication>
#include <QComboBox>
#include <QDateTimeEdit>
#include <QDialog>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPainter>
#include <QPlainTextEdit>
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
template<class F>void waitFor(F ready,const char* message){QElapsedTimer timer;timer.start();while(!ready()&&timer.elapsed()<14000)pump();expect(ready(),message);}
template<class T>T* control(QObject& root,const char* name){auto* value=root.findChild<T*>(name);if(!value)throw std::runtime_error(std::string("missing control: ")+name);return value;}
void step(const char* value){std::cout<<"PASS "<<value<<std::endl;}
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
        const bool materialsOnly=app.arguments().contains("--materials-only");
        const QString tag=qEnvironmentVariable("GAMENOTIFY_TEST_TAG"),playerId=qEnvironmentVariable("GAMENOTIFY_TEST_PLAYER_ID");
        const QString imageDir=qEnvironmentVariable("GAMENOTIFY_TEST_SCREEN_DIR");QDir().mkpath(imageDir);
        gamenotify::desktop::AppearanceStore store;store.settings().remove("window/geometry");
        InputWindowWatch inputWatch;app.installEventFilter(&inputWatch);
        FluentWindow window;expect(inputWatch.shows==0,"startup displayed standalone input windows");window.show();window.resize(1100,760);settle();
        auto line=[&](const char* name){return control<QLineEdit>(window,name);};auto button=[&](const char* name){return control<QPushButton>(window,name);};auto label=[&](const char* name){return control<QLabel>(window,name);};
        expect(!window.findChild<QComboBox*>("loginRole"),"login still asks for a role");auto* stack=control<QStackedWidget>(window,"pageStack");auto* tasks=control<QTableView>(window,"taskTable");auto* messages=control<QListWidget>(window,"messageList");auto* message=control<QPlainTextEdit>(window,"messageBody");auto* body=control<QPlainTextEdit>(window,"noticeBody");
        auto snapshot=[&](const char* name){settle(300);expect(window.grab().save(QDir(imageDir).filePath(QString::fromLatin1(name)+".png")),"screenshot write failed");};
        auto login=[&](const QString& user,const QString& password,const QString& expectedRole){waitFor([&]{return button("loginButton")->isEnabled();},"login service not ready");line("loginUsername")->setText(user);line("loginPassword")->setText(password);button("loginButton")->click();waitFor([&]{return !window.account().isEmpty();},"real login did not complete");expect(window.account().value("role").toString()==expectedRole,"account role was not detected automatically");settle();expect(line("loginPassword")->text().isEmpty(),"password retained after login");};
        auto loginAdmin=[&]{login(qEnvironmentVariable("GAMENOTIFY_TEST_APP_USERNAME"),qEnvironmentVariable("GAMENOTIFY_TEST_APP_PASSWORD"),"admin");};
        auto loginPlayer=[&]{login(qEnvironmentVariable("GAMENOTIFY_TEST_PLAYER_USERNAME"),qEnvironmentVariable("GAMENOTIFY_TEST_PLAYER_PASSWORD"),"player");};
        auto logout=[&]{button("logoutButton")->click();waitFor([&]{return window.account().isEmpty();},"logout incomplete");expect(tasks->model()->rowCount()==0&&messages->count()==0&&message->toPlainText().isEmpty()&&body->toPlainText().isEmpty(),"private content survived logout");expect(!stack->property("transitionActive").toBool(),"private animation survived logout");};
        auto* theme=control<QComboBox>(window,"themeChoice");auto* background=control<QComboBox>(window,"backgroundChoice");auto* material=control<QComboBox>(window,"materialChoice");
        auto picker=[&](bool single){button(single?"chooseDiagnosticPlayer":"choosePlayers")->click();waitFor([&]{return window.findChild<QDialog*>("playerPicker")!=nullptr;},"picker did not open");auto* dialog=control<QDialog>(window,"playerPicker");control<QLineEdit>(*dialog,"playerSearch")->setText(playerId);auto* list=control<QListWidget>(*dialog,"playerList");waitFor([&]{return list->count()==1&&list->item(0)->data(Qt::UserRole).toString()==playerId;},"player search did not return actual player");if(single)list->setCurrentRow(0);else list->item(0)->setCheckState(Qt::Checked);control<QPushButton>(*dialog,"applyPlayers")->click();settle();};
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
        if(!layoutOnly&&!fallbackOnly&&!retryOnly){
            line("loginUsername")->setText(qEnvironmentVariable("GAMENOTIFY_TEST_APP_USERNAME"));line("loginPassword")->setText("wrong-password");button("loginButton")->click();waitFor([&]{return label("loginError")->text().contains(QStringLiteral("账号或密码"));},"wrong password feedback absent");expect(window.account().isEmpty(),"bad password authenticated");snapshot("02-login-error");
            loginPlayer();expect(!window.navigate("tasks")&&!window.navigate("create"),"player entered administrator pages");logout();step("native login failure and automatic player role recognition");
        }
        loginAdmin();const QString adminId=window.account().value("id").toString();waitFor([&]{return tasks->model()->rowCount()>0;},"task list not loaded");
        if(retryOnly){
            const QString title="Qt5C-"+tag+"-retry";window.navigate("create");line("noticeTitle")->setText(title);body->setPlainText(QStringLiteral("创建已提交，但响应丢失时的同账号重连重试。"));picker(false);control<QRadioButton>(window,"sendScheduled")->setChecked(true);const auto time=QDateTime::currentDateTime().addSecs(3600);control<QDateTimeEdit>(window,"sendTime")->setDateTime(time);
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
        if(layoutOnly){window.navigate("create");snapshot("dpi-admin-create");window.navigate("settings");snapshot("dpi-settings");logout();loginPlayer();choose(theme,"dark");choose(background,"aurora");choose(material,"glass");snapshot("dpi-player-inbox");window.close();step("125 percent DPI native layout");return 0;}
        line("taskSearch")->setText(tag);button("taskRefresh")->click();waitFor([&]{return tasks->model()->rowCount()==30&&button("tasksMore")->isEnabled();},"task cursor first page failed");button("tasksMore")->click();waitFor([&]{return tasks->model()->rowCount()==31;},"task cursor continuation failed");
        tasks->verticalScrollBar()->setValue(tasks->verticalScrollBar()->maximum());button("tasksTop")->click();expect(tasks->verticalScrollBar()->value()==0,"top action failed");
        line("taskSearch")->setText(tag+"-absent");button("taskRefresh")->click();waitFor([&]{return tasks->model()->rowCount()==0;},"empty task query failed");snapshot("04-task-empty");
        line("taskSearch")->setText(QString(121,'x'));button("taskRefresh")->click();waitFor([&]{return label("tasksState")->property("severity")=="error";},"query error not visible");snapshot("05-task-query-error");
        line("taskSearch")->setText(tag+"-absent");button("taskRefresh")->click();line("taskSearch")->setText(tag);button("taskRefresh")->click();waitFor([&]{return tasks->model()->rowCount()==30&&tasks->model()->index(0,0).data().toString().contains(tag);},"latest task query was overwritten");step("real task search, filtering, cursor paging and late query isolation");
        window.navigate("create");button("createNotice")->click();expect(label("createState")->property("severity")=="error","empty draft accepted");
        button("choosePlayers")->click();auto* dialog=control<QDialog>(window,"playerPicker");auto* list=control<QListWidget>(*dialog,"playerList");control<QLineEdit>(*dialog,"playerSearch")->setText(tag);waitFor([&]{return list->count()==50&&control<QPushButton>(*dialog,"playerMore")->isEnabled();},"player first page failed");control<QPushButton>(*dialog,"playerMore")->click();waitFor([&]{return list->count()==60;},"player cursor continuation failed");control<QPushButton>(*dialog,"selectVisiblePlayers")->click();expect(control<QLabel>(*dialog,"playerSelectionCount")->text().contains("60"),"visible selection failed");control<QPushButton>(*dialog,"clearPlayers")->click();expect(control<QLabel>(*dialog,"playerSelectionCount")->text().contains("0"),"clear selection failed");control<QPushButton>(*dialog,"cancelPlayers")->click();settle();
        picker(false);expect(window.findChild<QPushButton*>(qPrintable("target_"+playerId)),"selected player chip missing");window.findChild<QPushButton*>(qPrintable("target_"+playerId))->click();expect(!window.findChild<QPushButton*>(qPrintable("target_"+playerId)),"chip removal failed");picker(false);
        const QString immediateTitle="Qt5C-"+tag+"-immediate",futureTitle="Qt5C-"+tag+"-future",bodyText=QStringLiteral("原生桌面验收：这条消息由真实服务投递。\n\n活动时间：本周末\n奖励：活动礼包\n\n<html>按纯文本显示，不作为标记执行。</html>");
        line("noticeTitle")->setText(immediateTitle);body->setPlainText(bodyText);control<QRadioButton>(window,"sendImmediate")->setChecked(true);window.navigate("profile");window.navigate("create");expect(line("noticeTitle")->text()==immediateTitle,"navigation lost draft");snapshot("06-admin-create-light");
        body->setPlainText(QString(1400,QChar(0x4e2d)));button("createNotice")->click();expect(label("createState")->property("severity")=="error","UTF8 body limit not enforced");body->setPlainText(bodyText);
        auto* createArea=control<QScrollArea>(window,"createPage");createArea->ensureWidgetVisible(button("createNotice"));settle();expect(createArea->horizontalScrollBar()->maximum()==0,"create form horizontal overflow");snapshot("21-create-actions-visible");
        button("createNotice")->click();button("createNotice")->click();waitFor([&]{return control<QWidget>(window,"detailOverlay")->isVisible()&&label("detailTitle")->text()==immediateTitle;},"real native creation failed");
        waitFor([&]{return button("cancelTask")->property("noticeStatus")=="succeeded"&&label("detailEvents")->text().contains(QStringLiteral("发送成功"));},"automatic delivery or actual execution timeline missing");
        expect(label("detailEvents")->isVisible()&&label("detailEvents")->text().contains(QStringLiteral("通知已创建"))&&label("detailEvents")->text().contains(QStringLiteral("开始发送")),"execution timeline is not attached to the drawer");
        snapshot("07-task-detail");expect(!button("cancelTask")->isEnabled(),"delivered task cancel remained enabled");button("closeTask")->click();settle();step("real create, UTF8 validation, draft preservation, automatic delivery and visible execution timeline");
        window.navigate("create");line("noticeTitle")->setText(futureTitle);body->setPlainText(QStringLiteral("定时通知取消验收"));picker(false);control<QDateTimeEdit>(window,"sendTime")->setDateTime(QDateTime::currentDateTime().addSecs(3600));button("createNotice")->click();waitFor([&]{return label("detailTitle")->text()==futureTitle&&button("cancelTask")->isEnabled();},"scheduled creation failed");confirmClick(button("cancelTask"),QMessageBox::No);expect(button("cancelTask")->property("noticeStatus")=="scheduled","cancel decline changed task");confirmClick(button("cancelTask"));waitFor([&]{return button("cancelTask")->property("noticeStatus")=="canceled";},"real cancel failed");expect(!button("cancelTask")->isEnabled(),"canceled task remained enabled");snapshot("08-task-canceled");button("closeTask")->click();settle();
        choose(control<QComboBox>(window,"taskFilter"),"canceled");line("taskSearch")->setText(futureTitle);button("taskRefresh")->click();waitFor([&]{return tasks->model()->rowCount()==1;},"canceled filter failed");step("native cancellation confirmation and terminal-state filtering");
        window.navigate("inbox");picker(true);
        try { waitFor([&]{return message->toPlainText()==bodyText&&button("messageSource")->isVisible();},"administrator delivery diagnosis failed"); }
        catch(...){snapshot("diagnosis-failure");std::cout<<"DIAG count="<<messages->count()<<" body="<<message->toPlainText().size()<<" expected="<<bodyText.size()<<" source="<<button("messageSource")->isVisible()<<" player="<<line("diagnosticPlayer")->text().toUtf8().constData()<<" state="<<label("inboxState")->text().toUtf8().constData()<<std::endl;throw;}
        snapshot("09-admin-diagnosis");button("messageSource")->click();waitFor([&]{return label("detailTitle")->text()==immediateTitle;},"message source action failed");button("closeTask")->click();settle();
        button("healthButton")->click();auto* health=control<QDialog>(window,"healthDialog");waitFor([&]{return control<QLabel>(*health,"healthText")->text().contains(QStringLiteral("MySQL"));},"admin health unavailable");expect(control<QPushButton>(*health,"healthRunDue"),"admin run due missing");control<QPushButton>(*health,"healthRunDue")->click();settle();expect(health->grab().save(QDir(imageDir).filePath("10-admin-health.png")),"admin health capture failed");control<QPushButton>(*health,"healthClose")->click();settle();step("administrator diagnosis, message source and live status actions");
        window.navigate("settings");choose(theme,"dark");choose(background,"mist");choose(material,"glass");control<QSlider>(window,"panelOpacity")->setValue(72);control<QSlider>(window,"backgroundBlur")->setValue(22);snapshot("11-settings-dark-glass");
        QImage image(2400,1200,QImage::Format_RGB32);QPainter painter(&image);QLinearGradient gradient(0,0,2400,1200);gradient.setColorAt(0,QColor("#5174b8"));gradient.setColorAt(.5,QColor("#65bfc8"));gradient.setColorAt(1,QColor("#9979b6"));painter.fillRect(image.rect(),gradient);painter.end();const QString source=QDir(imageDir).filePath("import-source.png");expect(image.save(source),"image fixture write failed");expect(window.importBackground(source),"valid local background rejected");QFile::remove(source);
        expect(QImage(store.imagePath(adminId)).width()<=1920,"import cache not bounded");QFile bad(QDir(imageDir).filePath("bad-image.png"));bad.open(QIODevice::WriteOnly);bad.write("broken-image");bad.close();expect(!window.importBackground(bad.fileName()),"broken image accepted");expect(background->currentData()=="custom","bad image replaced current background");
        const QString cache=store.imagePath(adminId),backup=cache+".qa-backup";expect(QFile::copy(cache,backup)&&QFile::remove(cache),"cache loss fixture failed");choose(background,"none");choose(background,"custom");expect(label("backgroundState")->text().contains(QStringLiteral("不可用")),"missing cache feedback absent");snapshot("22-background-cache-missing");QFile corrupt(cache);expect(corrupt.open(QIODevice::WriteOnly),"cache corruption fixture failed");corrupt.write("invalid-png");corrupt.close();choose(background,"none");choose(background,"custom");expect(label("backgroundState")->property("severity")=="error","corrupt cache feedback absent");expect(QFile::remove(cache)&&QFile::rename(backup,cache),"cache restore fixture failed");choose(background,"none");choose(background,"custom");
        QImage wide(9000,1,QImage::Format_RGB32);wide.fill(Qt::red);const QString large=QDir(imageDir).filePath("large-image.png");wide.save(large);expect(!window.importBackground(large),"oversized dimensions accepted");
        choose(theme,"system");expect(window.property("darkTheme").toBool()==gamenotify::desktop::systemDark(),"system theme incorrect");choose(theme,"dark");choose(material,"soft");expect(window.property("appearanceMaterial")=="soft","soft material not applied");choose(material,"glass");
        control<ElaToggleSwitch>(window,"compactChoice")->setIsToggled(true);expect(tasks->verticalHeader()->defaultSectionSize()==48,"compact row sizing failed");control<ElaToggleSwitch>(window,"animationChoice")->setIsToggled(false);window.navigate("profile");expect(!stack->property("transitionActive").toBool(),"disabled page animation still running");window.navigate("settings");
        auto* surface=dynamic_cast<gamenotify::desktop::BackgroundSurface*>(control<QWidget>(window,"backgroundSurface"));expect(surface,"surface type incorrect");settle(200);const int rebuilds=surface->rebuildCount();for(int i=0;i<5;++i)window.grab();expect(surface->rebuildCount()==rebuilds,"paint rebuilt blur cache");
        for(const auto& size:{QSize(1024,768),QSize(1280,800)}){window.resize(size);settle();auto* area=control<QScrollArea>(window,"settingsPage");expect(area->horizontalScrollBar()->maximum()==0,"settings horizontal overflow");area->verticalScrollBar()->setValue(area->verticalScrollBar()->maximum());snapshot(size.width()==1024?"12-settings-1024-bottom":"13-settings-1280-bottom");area->verticalScrollBar()->setValue(0);}
        auto* settingsArea=control<QScrollArea>(window,"settingsPage");settingsArea->verticalScrollBar()->setValue(0);const QPoint point=settingsArea->viewport()->rect().center();QWheelEvent wheel(point,settingsArea->viewport()->mapToGlobal(point),QPoint(),QPoint(0,-120),Qt::NoButton,Qt::NoModifier,Qt::NoScrollPhase,false);QApplication::sendEvent(settingsArea->viewport(),&wheel);settle();expect(settingsArea->verticalScrollBar()->value()>0,"native wheel scroll did not move settings");
        window.resize(1100,760);window.navigate("tasks");snapshot("14-admin-custom-background");expect(store.load(adminId).theme=="dark"&&store.load(adminId).background=="custom","admin preferences did not persist");step("native theme, materials, image validation/cache/loss, density, animation, wheel scrolling and resize");
        logout();expect(!window.property("darkTheme").toBool(),"guest inherited private theme");loginPlayer();const QString accountId=window.account().value("id").toString();expect(!button("nav_tasks")->isVisible()&&!button("nav_create")->isVisible()&&!window.navigate("tasks"),"player entered manager UI");expect(!line("diagnosticPlayer")->isVisible()&&!button("messageSource")->isVisible(),"player diagnosis controls visible");waitFor([&]{return message->toPlainText()==bodyText;},"player did not read real own message");snapshot("15-player-inbox-light");
        button("healthButton")->click();health=control<QDialog>(window,"healthDialog");waitFor([&]{return control<QLabel>(*health,"healthText")->text().contains(QStringLiteral("我的消息服务"));},"player health failed");expect(!health->findChild<QPushButton*>("healthRunDue")&&!control<QLabel>(*health,"healthText")->text().contains("MySQL"),"player health exposed administrator diagnostics");expect(health->grab().save(QDir(imageDir).filePath("16-player-health.png")),"health screenshot failed");control<QPushButton>(*health,"healthClose")->click();settle();
        window.navigate("settings");choose(theme,"dark");choose(background,"aurora");choose(material,"glass");control<QSlider>(window,"panelOpacity")->setValue(78);window.navigate("inbox");snapshot("17-player-inbox-dark-glass");
        line("inboxSearch")->setText(tag+"absent");button("inboxRefresh")->click();waitFor([&]{return messages->count()==0;},"empty inbox query failed");snapshot("18-player-empty");line("inboxSearch")->clear();button("inboxRefresh")->click();waitFor([&]{return message->toPlainText()==bodyText;},"inbox refresh failed");
        window.navigate("settings");confirmClick(button("resetAppearance"));expect(store.load(accountId).theme=="light"&&store.load(adminId).theme=="dark","reset crossed account boundary");step("player-only pages, reading, private health and account-specific preference reset");
        logout();loginAdmin();expect(window.property("darkTheme").toBool()&&background->currentData()=="custom","admin appearance not restored on login");logout();
        login(qEnvironmentVariable("GAMENOTIFY_TEST_OTHER_USERNAME"),qEnvironmentVariable("GAMENOTIFY_TEST_OTHER_PASSWORD"),"player");waitFor([&]{return label("inboxState")->text().contains(QStringLiteral("暂时没有消息"));},"non-target inbox not empty");expect(messages->count()==0,"non-target received message");logout();loginPlayer();waitFor([&]{return messages->count()==1;},"target did not receive exactly one message");
        QProcess accounts;accounts.start(QCoreApplication::applicationDirPath()+"/gamenotify_accounts.exe",{"disable","--username",qEnvironmentVariable("GAMENOTIFY_TEST_PLAYER_USERNAME")});expect(accounts.waitForFinished(12000)&&accounts.exitCode()==0,"disable fixture failed");button("inboxRefresh")->click();waitFor([&]{return window.account().isEmpty();},"invalidated session kept role");expect(messages->count()==0&&message->toPlainText().isEmpty()&&!control<QWidget>(window,"detailOverlay")->isVisible(),"invalidated session kept private contents");
        accounts.start(QCoreApplication::applicationDirPath()+"/gamenotify_accounts.exe",{"enable","--username",qEnvironmentVariable("GAMENOTIFY_TEST_PLAYER_USERNAME")});expect(accounts.waitForFinished(12000)&&accounts.exitCode()==0,"enable fixture failed");snapshot("19-session-invalid");step("role switching, non-target isolation, exactly-once delivery and account invalidation");
        window.connectToServer(static_cast<quint16>(qEnvironmentVariable("GAMENOTIFY_TEST_BAD_PORT").toUInt()));waitFor([&]{return label("loginError")->text().contains(QStringLiteral("无法连接"));},"offline feedback absent");snapshot("20-service-offline");expect(!button("loginButton")->isEnabled(),"offline login enabled");window.connectToServer(port);waitFor([&]{return button("loginButton")->isEnabled();},"reconnect verification failed");step("real offline state and reconnect");
        window.close();expect(inputWatch.shows==0,"player picker displayed a standalone input window");step("startup and player picker have no standalone input windows");step("native desktop flow complete");return 0;
    }catch(const std::exception& error){std::cerr<<"FAIL native fluent desktop: "<<error.what()<<std::endl;return 1;}
}
