#include "desktop/fluent_window.h"
#include "auth/password.h"
#include <ElaComboBox.h>
#include <ElaLineEdit.h>
#include <ElaPushButton.h>
#include <ElaToggleSwitch.h>
#include <QLabel>
#include <QRegularExpression>
#include <QStackedWidget>

namespace gamenotify::desktop {
namespace {
bool passwordValid(const QString& value) {
    const int count=value.toUcs4().size();return count>=auth::kMinimumPasswordCharacters&&count<=256&&value.toUtf8().size()<=1024;
}
bool passwordPair(const QString& value,const QString& confirmation) { return passwordValid(value)&&value==confirmation; }
}

QString FluentWindow::sendGuest(const QString& op,const QJsonObject& data,Handler handler) {
    QString id;
    if(op=="register_player")id=client_.registerPlayer(data.value("username").toString(),data.value("display_name").toString(),data.value("password").toString());
    if(!id.isEmpty())jobs_.insert(id,std::move(handler));
    else handler({{"ok",false},{"code","CLIENT_SEND_FAILED"}});
    return id;
}

void FluentWindow::refreshAccountActions() {
    registerEntry_->setEnabled(verifiedServer_&&accountFlows_&&!loginBusy_&&!accountBusy_);
    loginButton_->setEnabled(verifiedServer_&&!loginBusy_&&!accountBusy_);
}

void FluentWindow::setAccountForm(int index) {
    if(accountBusy_||loginBusy_||client_.isAuthenticated())return;
    if(index<0||index>1)return;
    if(index!=0&&(!verifiedServer_||!accountFlows_))return;
    password_->clear();showPassword_->setIsToggled(false);registerPassword_->clear();registerConfirm_->clear();
    setBanner(registerState_,{});accountForms_->setCurrentIndex(index);
    if(index==1)registerUsername_->setFocus();else username_->setFocus();
}

void FluentWindow::resetAccountActions() {
    accountBusy_=changeBusy_=false;
    for(auto* field:{registerUsername_,registerName_,registerPassword_,registerConfirm_,newUsername_,usernamePassword_,oldPassword_,newPassword_,confirmPassword_}){field->clear();field->setEnabled(true);}
    registerSubmit_->setText(QStringLiteral("注册玩家账号"));registerSubmit_->setEnabled(true);registerBack_->setEnabled(true);
    changePasswordButton_->setEnabled(true);changePasswordButton_->setText(QStringLiteral("保存新密码"));
    changeUsernameButton_->setEnabled(true);changeUsernameButton_->setText(QStringLiteral("保存新账号"));usernamePanel_->hide();
    registerEntry_->setEnabled(verifiedServer_&&accountFlows_);
    for(auto* state:{registerState_,usernameState_,passwordState_})setBanner(state,{});
    accountForms_->setCurrentIndex(0);
}

void FluentWindow::registerPlayer() {
    if(accountBusy_||!verifiedServer_||!accountFlows_||accountForms_->currentIndex()!=1)return;
    const QString user=registerUsername_->text().trimmed().toLower(),name=registerName_->text().trimmed(),password=registerPassword_->text();
    static const QRegularExpression pattern("^[a-z][a-z0-9_]{2,31}$");
    if(!pattern.match(user).hasMatch()||name.isEmpty()||name.toUcs4().size()>80){setBanner(registerState_,QStringLiteral("用户名为 3—32 位小写字母、数字或下划线，以字母开头；玩家名称为 1—80 个字符。"),true);return;}
    if(user=="admin"){setBanner(registerState_,QStringLiteral("admin 已保留给默认管理员，请换一个玩家用户名。"),true);return;}
    if(!passwordPair(password,registerConfirm_->text())){setBanner(registerState_,QStringLiteral("密码至少 6 位，且两次输入一致。"),true);return;}
    accountBusy_=true;registerSubmit_->setEnabled(false);registerBack_->setEnabled(false);registerSubmit_->setText(QStringLiteral("正在注册…"));loginButton_->setEnabled(false);
    for(auto* field:{registerUsername_,registerName_,registerPassword_,registerConfirm_})field->setEnabled(false);
    setBanner(registerState_,QStringLiteral("正在创建你的账号和玩家编号…"));
    sendGuest("register_player",{{"username",user},{"display_name",name},{"password",password}},[this,user](const QJsonObject& r){
        accountBusy_=false;registerSubmit_->setEnabled(true);registerBack_->setEnabled(true);registerSubmit_->setText(QStringLiteral("注册玩家账号"));loginButton_->setEnabled(verifiedServer_);
        for(auto* field:{registerUsername_,registerName_,registerPassword_,registerConfirm_})field->setEnabled(true);registerPassword_->clear();registerConfirm_->clear();
        if(!r.value("ok").toBool()){setBanner(registerState_,r.value("code")=="CLIENT_TIMEOUT"?QStringLiteral("注册结果未确认，请返回登录尝试；同一用户名不会重复注册。"):failureMessage(r),true);return;}
        const auto profile=r.value("data").toObject().value("account").toObject();
        setAccountForm(0);username_->setText(user);password_->setFocus();
        setBanner(loginError_,QStringLiteral("注册成功，玩家编号 %1。请用刚设置的密码登录。").arg(profile.value("player_id").toString()));registerUsername_->clear();registerName_->clear();
    });
}

void FluentWindow::changeUsername() {
    if(changeBusy_||!client_.isAuthenticated()||!admin())return;
    const QString username=newUsername_->text().trimmed().toLower(),password=usernamePassword_->text();
    static const QRegularExpression pattern("^[a-z][a-z0-9_]{2,31}$");
    if(!pattern.match(username).hasMatch()){setBanner(usernameState_,QStringLiteral("账号为 3—32 位小写字母、数字或下划线，以字母开头。"),true);return;}
    if(username==account().value("username").toString()){setBanner(usernameState_,QStringLiteral("新账号需要与当前账号不同。"),true);return;}
    if(password.isEmpty()){setBanner(usernameState_,QStringLiteral("请填写当前密码验证身份。"),true);return;}
    changeBusy_=true;changeUsernameButton_->setEnabled(false);changePasswordButton_->setEnabled(false);changeUsernameButton_->setText(QStringLiteral("正在保存…"));newUsername_->setEnabled(false);usernamePassword_->setEnabled(false);
    const QString id=client_.changeUsername(password,username);
    auto done=[this](const QJsonObject& r){
        changeBusy_=false;changeUsernameButton_->setEnabled(true);changePasswordButton_->setEnabled(true);changeUsernameButton_->setText(QStringLiteral("保存新账号"));newUsername_->setEnabled(true);usernamePassword_->clear();usernamePassword_->setEnabled(true);
        if(!r.value("ok").toBool())setBanner(usernameState_,r.value("code")=="CLIENT_TIMEOUT"?QStringLiteral("修改结果未确认，请退出后尝试用新账号登录。"):failureMessage(r),true);
    };
    if(!id.isEmpty())jobs_.insert(id,std::move(done));else done({{"ok",false},{"code","CLIENT_SEND_FAILED"}});
}

void FluentWindow::changePassword() {
    if(changeBusy_||!client_.isAuthenticated())return;
    const QString old=oldPassword_->text(),next=newPassword_->text();
    if(old.isEmpty()){setBanner(passwordState_,QStringLiteral("请填写原密码。"),true);return;}
    if(!passwordPair(next,confirmPassword_->text())){setBanner(passwordState_,QStringLiteral("新密码至少 6 位，且两次输入一致。"),true);return;}
    if(old==next){setBanner(passwordState_,QStringLiteral("新密码需要与原密码不同。"),true);return;}
    changeBusy_=true;changeUsernameButton_->setEnabled(false);changePasswordButton_->setEnabled(false);changePasswordButton_->setText(QStringLiteral("正在保存…"));
    for(auto* field:{oldPassword_,newPassword_,confirmPassword_})field->setEnabled(false);
    const QString id=client_.changePassword(old,next);
    auto done=[this](const QJsonObject& r){
        changeBusy_=false;changeUsernameButton_->setEnabled(true);changePasswordButton_->setEnabled(true);changePasswordButton_->setText(QStringLiteral("保存新密码"));
        for(auto* field:{oldPassword_,newPassword_,confirmPassword_}){field->clear();field->setEnabled(true);}
        if(!r.value("ok").toBool())setBanner(passwordState_,r.value("code")=="CLIENT_TIMEOUT"?QStringLiteral("修改结果未确认，请退出后尝试用新密码登录。"):failureMessage(r),true);
        // NoticeClient ends the session after this success callback; all private UI is then cleared.
    };
    if(!id.isEmpty())jobs_.insert(id,std::move(done));else done({{"ok",false},{"code","CLIENT_SEND_FAILED"}});
}
} // namespace gamenotify::desktop
