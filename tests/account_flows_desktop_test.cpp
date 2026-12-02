#include "desktop/fluent_window.h"
#include <ElaApplication.h>
#include <QApplication>
#include <QComboBox>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QTextEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QStackedWidget>
#include <QThread>
#include <iostream>

using gamenotify::desktop::FluentWindow;
void expect(bool condition,const char* message){if(!condition)throw std::runtime_error(message);}
void pump(){QCoreApplication::processEvents();QCoreApplication::sendPostedEvents(nullptr,QEvent::DeferredDelete);QThread::msleep(5);}
void settle(int ms=200){QElapsedTimer timer;timer.start();while(timer.elapsed()<ms)pump();}
template<class F>void waitFor(F ready,const char* message){QElapsedTimer timer;timer.start();while(!ready()&&timer.elapsed()<16000)pump();expect(ready(),message);}
template<class T>T* control(QObject& root,const char* name){auto* value=root.findChild<T*>(name);if(!value)throw std::runtime_error(std::string("missing control: ")+name);return value;}
void step(const char* value){std::cout<<"PASS "<<value<<std::endl;}
class InputWatch:public QObject {
public:int shows=0;
protected:bool eventFilter(QObject* object,QEvent* event)override{if(event->type()==QEvent::Show)if(auto* field=qobject_cast<QLineEdit*>(object);field&&field->isWindow())++shows;return QObject::eventFilter(object,event);}
};

int main(int argc,char** argv){
    QCoreApplication::setAttribute(Qt::AA_EnableHighDpiScaling);QCoreApplication::setAttribute(Qt::AA_UseHighDpiPixmaps);
    QApplication app(argc,argv);app.setOrganizationName("GameNotify");app.setApplicationName("GameNotify-Accounts-QA");eApp->init();
    try{
        expect(app.arguments().size()>=2,"PORT required");
        const bool adminMode=app.arguments().contains("--admin"),layoutOnly=app.arguments().contains("--layout-only");
        const QString folder=qEnvironmentVariable("GAMENOTIFY_TEST_ACCOUNT_SCREENS"),marker=qEnvironmentVariable("GAMENOTIFY_TEST_ACCOUNT_MARKER");QDir().mkpath(folder);
        InputWatch watch;app.installEventFilter(&watch);FluentWindow window;expect(watch.shows==0,"standalone input appeared during construction");window.show();window.resize(1100,760);
        auto line=[&](const char* name){return control<QLineEdit>(window,name);};auto button=[&](const char* name){return control<QPushButton>(window,name);};auto label=[&](const char* name){return control<QLabel>(window,name);};
        auto* forms=control<QStackedWidget>(window,"accountForms");expect(forms->count()==2&&!window.findChild<QWidget*>("setupEntry")&&!window.findChild<QWidget*>("initializeForm"),"administrator initialization remains in product");expect(!window.findChild<QComboBox*>("loginRole"),"unified login still asks for a role");
        auto snapshot=[&](const QString& name){settle(250);expect(window.grab().save(QDir(folder).filePath(name+".png")),"screen capture failed");};
        auto remember=[&]{if(marker.isEmpty())return;QFile file(marker);expect(file.open(QIODevice::WriteOnly),"account marker unavailable");file.write(QJsonDocument(window.account()).toJson(QJsonDocument::Compact));};
        auto login=[&](const QString& user,const QString& password,const QString& kind,bool success=true){
            waitFor([&]{return button("loginButton")->isEnabled()&&forms->currentIndex()==0;},"login entry unavailable");
            line("loginUsername")->setText(user);line("loginPassword")->setText(password);button("loginButton")->click();
            if(success){waitFor([&]{return !window.account().isEmpty();},"account login failed");expect(window.account().value("role").toString()==kind,"server did not recognize account role");}
            else waitFor([&]{return button("loginButton")->isEnabled()&&label("loginError")->property("severity")=="error";},"incorrect password was not rejected");
            expect(line("loginPassword")->text().isEmpty(),"login retained a password");settle();
        };
        auto logout=[&]{button("logoutButton")->click();waitFor([&]{return window.account().isEmpty();},"logout failed");settle();};
        window.connectToServer(static_cast<quint16>(app.arguments()[1].toUInt()));
        waitFor([&]{return button("registerEntry")->isEnabled();},"persistent player registration entry unavailable");
        expect(forms->currentIndex()==0&&line("loginUsername")->text().isEmpty(),"startup did not show a neutral unified login");snapshot("00-unified-login");step("uniform startup login without role selection or default admin username");
        expect(button("registerEntry")->isVisible(),"player registration entry hidden");
        auto* loginViewport=control<QScrollArea>(window,"loginPage")->viewport();
        expect(loginViewport->rect().contains(loginViewport->mapFromGlobal(button("registerEntry")->mapToGlobal(button("registerEntry")->rect().center()))),"player registration entry clipped in default window");
        if(adminMode){
            const QString user=qEnvironmentVariable("GAMENOTIFY_TEST_ADMIN_USERNAME"),renamed=qEnvironmentVariable("GAMENOTIFY_TEST_RENAMED_USERNAME"),old=qEnvironmentVariable("GAMENOTIFY_TEST_INITIAL_PASSWORD"),next=qEnvironmentVariable("GAMENOTIFY_TEST_CHANGED_PASSWORD");
            login(user,old,"admin");remember();step("administrator directly logs in through unified entry without setup");
            window.navigate("profile");auto* profileArea=control<QScrollArea>(window,"profilePage");profileArea->ensureWidgetVisible(button("changeUsernameButton"));settle();
            expect(control<QWidget>(window,"usernamePanel")->isVisible(),"administrator account settings unavailable");snapshot("01-admin-account-settings");
            line("newUsername")->setText(user);line("usernamePassword")->setText(old);button("changeUsernameButton")->click();expect(label("usernameState")->text().contains(QStringLiteral("不同")),"unchanged username accepted");
            line("newUsername")->setText(renamed);line("usernamePassword")->setText("wrong-current-password");button("changeUsernameButton")->click();waitFor([&]{return label("usernameState")->text().contains(QStringLiteral("原密码不正确"));},"wrong current password allowed rename");expect(!window.account().isEmpty(),"failed rename destroyed session");
            line("usernamePassword")->setText(old);button("changeUsernameButton")->click();waitFor([&]{return window.account().isEmpty();},"rename did not end session");expect(label("loginError")->text().contains(QStringLiteral("账号已修改")),"rename completion unclear");expect(line("usernamePassword")->text().isEmpty(),"rename retained password");snapshot("02-rename-relogin");
            login(user,old,"admin",false);login(renamed,old,"admin");remember();step("admin rename requires current password, rejects old username and keeps admin permissions");
            window.navigate("settings");auto* theme=control<QComboBox>(window,"themeChoice");theme->setCurrentIndex(theme->findData("dark"));window.navigate("profile");settle();
            auto* profile=control<QScrollArea>(window,"profilePage");profile->ensureWidgetVisible(button("changePasswordButton"));settle();snapshot("02-admin-password-dark");
            line("oldPassword")->setText("wrong-current-password");line("newPassword")->setText(next);line("confirmPassword")->setText(next);button("changePasswordButton")->click();
            waitFor([&]{return label("passwordState")->text().contains(QStringLiteral("原密码不正确"));},"wrong old password accepted");expect(!window.account().isEmpty(),"wrong old password destroyed session");
            line("oldPassword")->setText(old);line("newPassword")->setText(next);line("confirmPassword")->setText(next+"x");button("changePasswordButton")->click();expect(label("passwordState")->text().contains(QStringLiteral("一致")),"password confirmation not checked");
            line("newPassword")->setText(old);line("confirmPassword")->setText(old);button("changePasswordButton")->click();expect(label("passwordState")->text().contains(QStringLiteral("不同")),"unchanged password accepted");
            line("newPassword")->setText(next);line("confirmPassword")->setText(next);button("changePasswordButton")->click();waitFor([&]{return window.account().isEmpty();},"password change did not end session");
            for(const auto* name:{"oldPassword","newPassword","confirmPassword"})expect(line(name)->text().isEmpty(),"private password survived session end");
            expect(label("loginError")->text().contains(QStringLiteral("密码已修改")),"password change completion is unclear");snapshot("03-change-relogin");
            login(renamed,old,"admin",false);login(renamed,next,"admin");remember();step("admin old password, confirmation, change, session end and new-password login");logout();
        }else{
            waitFor([&]{return button("registerEntry")->isEnabled();},"registration entry unavailable");button("registerEntry")->click();expect(forms->currentIndex()==1,"registration did not open");
            if(layoutOnly){
                window.resize(920,640);settle();
                // ElaAppBar applies a 20px native track-width allowance; Windows subtracts its frame.
                expect(window.width()>=920&&window.width()<=940&&window.height()>=640&&window.height()<=642,"account page cannot fit near the minimum window size");
                std::cout<<"WINDOW minimum-native="<<window.width()<<"x"<<window.height()<<std::endl;
                for(auto* area:window.findChildren<QScrollArea*>())if(area->isVisible())expect(area->horizontalScrollBar()->maximum()==0,"registration has horizontal overflow");snapshot("dpi-register-minimum");button("registerBack")->click();snapshot("dpi-login-minimum");step("registration and login at 125-percent DPI and minimum size");
            }else{
                const QString user=qEnvironmentVariable("GAMENOTIFY_TEST_REGISTER_USERNAME"),password=qEnvironmentVariable("GAMENOTIFY_TEST_REGISTER_PASSWORD");
                button("registerSubmit")->click();expect(label("registerState")->property("severity")=="error","empty registration accepted");
                line("registerUsername")->setText("admin");line("registerName")->setText(QStringLiteral("测试玩家"));button("registerSubmit")->click();expect(label("registerState")->text().contains(QStringLiteral("保留")),"reserved admin username accepted");
                line("registerUsername")->setText(user);line("registerPassword")->setText(password);line("registerConfirm")->setText(password+"x");button("registerSubmit")->click();expect(label("registerState")->property("severity")=="error","mismatched registration password accepted");
                line("registerConfirm")->setText(password);snapshot("04-player-registration");button("registerSubmit")->click();button("registerSubmit")->click();
                waitFor([&]{return forms->currentIndex()==0&&label("loginError")->text().contains(QStringLiteral("注册成功"));},"player registration failed");
                expect(line("registerPassword")->text().isEmpty()&&line("registerConfirm")->text().isEmpty(),"registration retained passwords");
                expect(forms->currentIndex()==0&&line("loginUsername")->text()==user,"registration did not return to unified login");snapshot("05-player-registration-success");
                login(user,password,"player");remember();expect(control<QWidget>(window,"usernamePanel")->isHidden(),"player sees admin account editor");expect(!window.navigate("tasks")&&!window.navigate("create"),"registered player entered admin page");
                try{waitFor([&]{return control<QListWidget>(window,"messageList")->count()>0;},"registered player did not receive actual notice");}
                catch(...){snapshot("player-inbox-failure");std::cout<<"INBOX count="<<control<QListWidget>(window,"messageList")->count()<<" state="<<label("inboxState")->text().toUtf8().constData()<<std::endl;throw;}
                waitFor([&]{return control<QTextEdit>(window,"messageBody")->toPlainText().contains(QStringLiteral("注册玩家实际投递"));},"registered player message is wrong");snapshot("06-registered-player-inbox");step("real player registration, allocated ID, login, permissions and actual inbox delivery");
                logout();button("registerEntry")->click();line("registerUsername")->setText(user);line("registerName")->setText(QStringLiteral("同名测试"));line("registerPassword")->setText(password);line("registerConfirm")->setText(password);button("registerSubmit")->click();
                waitFor([&]{return label("registerState")->text().contains(QStringLiteral("已被使用"));},"duplicate registration not rejected");snapshot("07-duplicate-player");button("registerBack")->click();login(user,password,"player");step("duplicate player rejection and original-password login");logout();
            }
        }
        expect(watch.shows==0,"account forms showed standalone input windows");
        for(auto* field:window.findChildren<QLineEdit*>())if(field->objectName().contains("Password")||field->objectName()=="registerConfirm"||field->objectName()=="initialConfirm"||field->objectName()=="confirmPassword")expect(field->text().isEmpty(),"password text survived completion");
        step("account form secrets cleared and no standalone input windows");window.close();return 0;
    }catch(const std::exception& error){std::cerr<<"ACCOUNT DESKTOP TEST FAILED: "<<error.what()<<std::endl;return 1;}
}
