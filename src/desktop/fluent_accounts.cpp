#include "desktop/fluent_window.h"
#include "auth/password.h"
#include <QComboBox.h>
#include <QLineEdit.h>
#include <QPushButton.h>
#include <QCheckBox>
#include <QLabel>
#include <QRegularExpression>
#include <QStackedWidget>

namespace gamenotify::desktop {
namespace {
const QRegularExpression kUsernamePattern(QStringLiteral("^[a-z][a-z0-9_]{2,31}$"));

bool passwordPair(const QString& value, const QString& confirmation) {
    if (value != confirmation) return false;
    const int count = value.toUcs4().size();
    return count >= auth::kMinimumPasswordCharacters && count <= 256 && value.toUtf8().size() <= 1024;
}
}

void FluentWindow::refreshAccountActions() {
    registerEntry_->setEnabled(verifiedServer_&&accountFlows_&&!loginBusy_&&!accountBusy_);
    loginButton_->setEnabled(verifiedServer_&&!loginBusy_&&!accountBusy_);
}

void FluentWindow::setAccountForm(int index) {
    if(accountBusy_||loginBusy_||client_.isAuthenticated())return;
    if(index<0||index>1)return;
    if(index!=0&&(!verifiedServer_||!accountFlows_))return;
    password_->clear();showPassword_->setChecked(false);registerPassword_->clear();registerConfirm_->clear();
    setBanner(registerState_,{});accountForms_->setCurrentIndex(index);
    if(index==1)registerUsername_->setFocus();else username_->setFocus();
}

void FluentWindow::resetAccountActions() {
    accountBusy_ = false;
    setCredentialChangeBusy(false);
    for (auto* field : {registerUsername_, registerName_, registerPassword_, registerConfirm_,
                       newUsername_, usernamePassword_, oldPassword_, newPassword_, confirmPassword_}) {
        field->clear();
        field->setEnabled(true);
    }
    registerSubmit_->setText(QStringLiteral("注册玩家账号"));
    registerSubmit_->setEnabled(true);
    registerBack_->setEnabled(true);
    changePasswordButton_->setText(QStringLiteral("保存新密码"));
    changeUsernameButton_->setText(QStringLiteral("保存新账号"));
    usernamePanel_->hide();
    registerEntry_->setEnabled(verifiedServer_ && accountFlows_);
    for (auto* state : {registerState_, usernameState_, passwordState_}) setBanner(state, {});
    accountForms_->setCurrentIndex(0);
}

void FluentWindow::registerPlayer() {
    if (accountBusy_ || !verifiedServer_ || !accountFlows_ || accountForms_->currentIndex() != 1) return;
    const auto username = registerUsername_->text().trimmed().toLower();
    const auto playerName = registerName_->text().trimmed();
    const auto password = registerPassword_->text();
    if (!kUsernamePattern.match(username).hasMatch() || playerName.isEmpty() || playerName.toUcs4().size() > 80) {
        setBanner(registerState_, QStringLiteral("用户名为 3—32 位小写字母、数字或下划线，以字母开头。玩家名称为 1—80 个字符。"), true);
        return;
    }
    if (username == "admin") {
        setBanner(registerState_, QStringLiteral("admin 是保留用户名，请换一个玩家账号。"), true);
        return;
    }
    if (!passwordPair(password, registerConfirm_->text())) {
        setBanner(registerState_, QStringLiteral("密码至少 6 位，且两次输入一致。"), true);
        return;
    }

    accountBusy_ = true;
    registerSubmit_->setEnabled(false);
    registerBack_->setEnabled(false);
    registerSubmit_->setText(QStringLiteral("正在注册…"));
    loginButton_->setEnabled(false);
    for (auto* field : {registerUsername_, registerName_, registerPassword_, registerConfirm_}) field->setEnabled(false);
    setBanner(registerState_, QStringLiteral("正在创建账号和玩家编号…"));
    auto registered = [this, username](const QJsonObject& response) {
        accountBusy_ = false;
        registerSubmit_->setEnabled(true);
        registerBack_->setEnabled(true);
        registerSubmit_->setText(QStringLiteral("注册玩家账号"));
        loginButton_->setEnabled(verifiedServer_);
        for (auto* field : {registerUsername_, registerName_, registerPassword_, registerConfirm_}) field->setEnabled(true);
        registerPassword_->clear();
        registerConfirm_->clear();
        if (!response.value("ok").toBool()) {
            const auto message = response.value("code") == "CLIENT_TIMEOUT"
                ? QStringLiteral("注册结果未确认，请返回登录尝试。同一用户名只会注册一次。")
                : failureMessage(response);
            setBanner(registerState_, message, true);
            return;
        }
        const auto profile = response.value("data").toObject().value("account").toObject();
        setAccountForm(0);
        username_->setText(username);
        password_->setFocus();
        setBanner(loginError_, QStringLiteral("注册成功，玩家编号 %1。请用刚设置的密码登录。").arg(profile.value("player_id").toString()));
        registerUsername_->clear();
        registerName_->clear();
    };
    const auto id = client_.registerPlayer(username, playerName, password);
    if (id.isEmpty()) registered({{"ok", false}, {"code", "CLIENT_SEND_FAILED"}});
    else jobs_.insert(id, std::move(registered));
}

void FluentWindow::setCredentialChangeBusy(bool busy) {
    changeBusy_ = busy;
    changeUsernameButton_->setEnabled(!busy);
    changePasswordButton_->setEnabled(!busy);
}

void FluentWindow::changeUsername() {
    if (changeBusy_ || !client_.isAuthenticated() || !admin()) return;
    const auto username = newUsername_->text().trimmed().toLower();
    const auto password = usernamePassword_->text();
    if (!kUsernamePattern.match(username).hasMatch()) {
        setBanner(usernameState_, QStringLiteral("账号为 3—32 位小写字母、数字或下划线，以字母开头。"), true);
        return;
    }
    if (username == account().value("username").toString()) {
        setBanner(usernameState_, QStringLiteral("新账号需要与当前账号不同。"), true);
        return;
    }
    if (password.isEmpty()) {
        setBanner(usernameState_, QStringLiteral("请填写当前密码验证身份。"), true);
        return;
    }

    setCredentialChangeBusy(true);
    changeUsernameButton_->setText(QStringLiteral("正在保存…"));
    newUsername_->setEnabled(false);
    usernamePassword_->setEnabled(false);

    auto done = [this](const QJsonObject& response) {
        setCredentialChangeBusy(false);
        changeUsernameButton_->setText(QStringLiteral("保存新账号"));
        newUsername_->setEnabled(true);
        usernamePassword_->clear();
        usernamePassword_->setEnabled(true);
        if (response.value("ok").toBool()) return;
        const auto message = response.value("code") == "CLIENT_TIMEOUT"
            ? QStringLiteral("修改结果未确认，请退出后尝试用新账号登录。") : failureMessage(response);
        setBanner(usernameState_, message, true);
    };
    const auto id = client_.changeUsername(password, username);
    if (id.isEmpty()) done({{"ok", false}, {"code", "CLIENT_SEND_FAILED"}});
    else jobs_.insert(id, std::move(done));
}

void FluentWindow::changePassword() {
    if (changeBusy_ || !client_.isAuthenticated()) return;
    const auto currentPassword = oldPassword_->text();
    const auto newPassword = newPassword_->text();
    if (currentPassword.isEmpty()) {
        setBanner(passwordState_, QStringLiteral("请填写原密码。"), true);
        return;
    }
    if (!passwordPair(newPassword, confirmPassword_->text())) {
        setBanner(passwordState_, QStringLiteral("新密码至少 6 位，且两次输入一致。"), true);
        return;
    }
    if (currentPassword == newPassword) {
        setBanner(passwordState_, QStringLiteral("新密码需要与原密码不同。"), true);
        return;
    }

    setCredentialChangeBusy(true);
    changePasswordButton_->setText(QStringLiteral("正在保存…"));
    for (auto* field : {oldPassword_, newPassword_, confirmPassword_}) field->setEnabled(false);

    auto done = [this](const QJsonObject& response) {
        setCredentialChangeBusy(false);
        changePasswordButton_->setText(QStringLiteral("保存新密码"));
        for (auto* field : {oldPassword_, newPassword_, confirmPassword_}) {
            field->clear();
            field->setEnabled(true);
        }
        if (response.value("ok").toBool()) return;
        const auto message = response.value("code") == "CLIENT_TIMEOUT"
            ? QStringLiteral("修改结果未确认，请退出后尝试用新密码登录。") : failureMessage(response);
        setBanner(passwordState_, message, true);
    };
    const auto id = client_.changePassword(currentPassword, newPassword);
    if (id.isEmpty()) done({{"ok", false}, {"code", "CLIENT_SEND_FAILED"}});
    else jobs_.insert(id, std::move(done));
}
} // namespace gamenotify::desktop
