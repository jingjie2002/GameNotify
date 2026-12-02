#include "desktop/fluent_window.h"
#include <ElaApplication.h>
#include <QComboBox.h>
#include <QLineEdit.h>
#include <ElaMessageBar.h>
#include <QPushButton.h>
#include <QRadioButton.h>
#include <ElaTheme.h>
#include <ElaToggleSwitch.h>
#include <QAccessible>
#include <QApplication>
#include <QCheckBox>
#include <QCloseEvent>
#include <QDateTimeEdit>
#include <QDialog>
#include <QFileDialog>
#include <QFileInfo>
#include <QGridLayout>
#include <QItemSelectionModel>
#include <QLabel>
#include <QListWidget>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QScreen>
#include <QScrollBar>
#include <QSignalBlocker>
#include <QSlider>
#include <QStandardItemModel>
#include <QStackedWidget>
#include <QStyle>
#include <QTabBar>
#include <QTabWidget>
#include <QTableView>
#include <QTextCursor>
#include <QTextEdit>
#include <QWindow>

// Resource initialization must be outside a C++ namespace.
static void initializeDesktopAssets() { Q_INIT_RESOURCE(desktop_assets); }

namespace gamenotify::desktop {
namespace {
QString roleText(const QJsonObject& account){return account.value("role")=="admin"?QStringLiteral("管理员"):QStringLiteral("玩家");}
}

bool FluentWindow::confirm(const QString& title, const QString& message, const char* name) {
    QMessageBox dialog(QMessageBox::Question, title, message, QMessageBox::Yes | QMessageBox::No, this);
    dialog.setObjectName(name);
    dialog.setButtonText(QMessageBox::Yes, QStringLiteral("确认"));
    dialog.setButtonText(QMessageBox::No, QStringLiteral("保留"));
    dialog.setDefaultButton(QMessageBox::No);
    return dialog.exec() == QMessageBox::Yes;
}

FluentWindow::FluentWindow(QWidget* parent)
    : ElaWidget(parent), client_(this), journal_(store_.directory()) {
    initializeDesktopAssets();buildUi();wireClient();appearance_=store_.load({});syncSettings();applyAppearance(false);clearDraft();
    const auto saved = store_.settings().value("window/geometry").toByteArray();
    auto* savedScreen = !saved.isEmpty() && restoreGeometry(saved)
        ? QGuiApplication::screenAt(frameGeometry().center()) : nullptr;
    fitToWorkArea(savedScreen ? savedScreen : screen(), !savedScreen);
    if (auto* handle = windowHandle()) {
        connect(handle, &QWindow::screenChanged, this, [this](QScreen* display) {
            if (display) fitToWorkArea(display, false);
        });
    }
    statusMessageTimer_.setSingleShot(true);
    connect(&statusMessageTimer_, &QTimer::timeout, this, [this] { setBanner(footer_, loginStatus_->text()); });
    refreshTimer_.setInterval(3000);connect(&refreshTimer_,&QTimer::timeout,this,[this]{
        if(!client_.isAuthenticated())return;
        if(admin()&&route_=="tasks"){loadStats();if(!tasksBusy_&&taskPages_==1&&!taskSearch_->hasFocus())loadTasks(false,true);}
        if (route_ == "inbox") {
            if (admin()) refreshHealth();
            if (inboxTabs_->currentIndex() == 1 && !inboxBusy_ && messages_->count() <= 30 &&
                (!inboxSearch_->hasFocus() || inboxSearch_->text().isEmpty())) loadInbox(false, true);
        }
        if(taskDetails_->isVisible()&&!currentTask_.isEmpty()){
            const auto id=currentTask_;const auto epoch=detailEpoch_;send("get_notice",{{"notice_id",id}},[this,id,epoch](const QJsonObject& r){if(epoch==detailEpoch_&&id==currentTask_&&r.value("ok").toBool())fillTask(r.value("data").toObject());});
        }
    });refreshTimer_.start();
    systemTimer_.setInterval(2000);
    connect(&systemTimer_, &QTimer::timeout, this, [this] {
        if (systemContrastPalette() != contrastPalette_ || (appearance_.theme == "system" && dark_ != systemDark())) {
            applyAppearance(false);
        }
    });
    systemTimer_.start();
}
void FluentWindow::fitToWorkArea(QScreen* display, bool center) {
    // Leave room for the native resize border at each scale.
    const auto area = display->availableGeometry().adjusted(8, 8, -8, -8);
    const auto border = (frameGeometry().size() - size()).expandedTo(QSize(0, 0));
    const auto available = area.size() - border;
    setMinimumSize(QSize(920, 640).boundedTo(available));
    if (isMaximized() || isFullScreen() || isMinimized()) return;

    resize(size().boundedTo(available));
    const auto frame = frameGeometry();
    const QPoint position = center ? area.center() - QPoint(frame.width() / 2, frame.height() / 2)
                                   : frame.topLeft();
    const QPoint fitted(qBound(area.left(), position.x(), area.right() - frame.width() + 1),
                        qBound(area.top(), position.y(), area.bottom() - frame.height() + 1));
    move(pos() + fitted - frame.topLeft());
}

void FluentWindow::showEvent(QShowEvent* event) {
    ElaWidget::showEvent(event);
    // Windows reports the final frame margins after the native window is shown.
    QTimer::singleShot(0, this, [this] { fitToWorkArea(screen(), false); });
}

FluentWindow::~FluentWindow(){QObject::disconnect(&client_,nullptr,this,nullptr);jobs_.clear();}
void FluentWindow::wireClient() {
    connect(&client_, &client::NoticeClient::connected, this, [this] {
        updateConnection(QStringLiteral("正在确认通知服务…"), false);
        const auto id = client_.hello();
        if (id.isEmpty()) return;
        jobs_.insert(id, [this](const QJsonObject& response) {
            const auto server = response.value("data").toObject();
            verifiedServer_ = response.value("ok").toBool() && server.value("server") == "GameNotify" &&
                server.value("protocol_version").toInt() == 2 && server.value("account_management_version").toInt() == 2;
            connecting_ = false;
            accountFlows_ = verifiedServer_ && server.value("account_flows").toBool();
            refreshAccountActions();
            setRetryAvailable(!verifiedServer_);
            const auto status = verifiedServer_ ? QStringLiteral("已连接，可以登录")
                : QStringLiteral("服务版本不匹配，请关闭旧版后重新打开新版");
            updateConnection(status, verifiedServer_);
            if (verifiedServer_) emit connectionReady();
            else emit connectionRejected(status);
        });
    });
    connect(&client_, &client::NoticeClient::disconnected, this, [this] {
        if (connecting_) return;
        if (managedReconnect_) {
            emit connectionLost();
            return;
        }
        updateConnection(QStringLiteral("连接已断开，正在恢复连接…"), false);
        setRetryAvailable(true);
    });
    connect(&client_, &client::NoticeClient::response, this, &FluentWindow::handleResponse);
    connect(&client_, &client::NoticeClient::sessionEnded, this, &FluentWindow::clearPrivate);
    connect(&client_, &client::NoticeClient::transportError, this, [this] {
        const bool connected = client_.isConnected();
        if (!connected) {
            connecting_ = false;
            if (managedReconnect_) {
                emit connectionLost();
                return;
            }
            setRetryAvailable(true);
        }
        const auto message = connected ? QStringLiteral("请求暂时无法发送，请稍后重试。")
            : QStringLiteral("通知服务无法连接，请检查服务后重试。");
        if (route_ == "login") setBanner(loginError_, message, true);
        else setBanner(footer_, message, true);
    });
    connect(&client_, &client::NoticeClient::authenticated, this, [this](const QJsonObject& profile) {
        loginBusy_ = false;
        loginButton_->setText(QStringLiteral("登录"));
        password_->clear();
        showPassword_->setChecked(false);
        sidebar_->show();
        footer_->show();
        workspace_->findChild<QWidget*>("pageHeader")->show();

        const bool administrator = admin();
        usernamePanel_->setVisible(administrator);
        newUsername_->setText(profile.value("username").toString());
        navigation_["tasks"]->setVisible(administrator);
        navigation_["create"]->setVisible(administrator);
        navigation_["inbox"]->setText(administrator ? QStringLiteral("投递诊断") : QStringLiteral("玩家信箱"));
        diagnosticRow_->setVisible(administrator);
        sourceButton_->hide();
        diagnosticsHealth_->setVisible(administrator);
        inboxTabs_->setTabVisible(0, administrator);
        inboxTabs_->tabBar()->setVisible(administrator);
        inboxTabs_->setCurrentIndex(administrator ? 0 : 1);

        appearance_ = store_.load(profile.value("id").toString());
        appearanceApplied_ = false;
        syncSettings();
        applyAppearance(false);
        updateProfile();
        updateConnection(administrator ? QStringLiteral("服务运行中") : QStringLiteral("已连接"), true);
        navigate(administrator ? "tasks" : "inbox");
        restoreCreation();
        setBanner(loginError_, {});
        notify(QStringLiteral("登录成功。"));
    });
}
void FluentWindow::connectToServer(quint16 port) {
    connecting_ = true;
    port_ = port;
    verifiedServer_ = accountFlows_ = loginBusy_ = false;
    setRetryAvailable(false);
    setBanner(loginError_, {});
    loginButton_->setEnabled(false);
    registerEntry_->setEnabled(false);
    client_.connectToServer(port);
    connecting_ = false;
    updateConnection(QStringLiteral("正在连接通知服务…"), false);
}

void FluentWindow::login() {
    if (loginBusy_ || accountBusy_ || accountForms_->currentIndex() != 0) return;
    if (!verifiedServer_ || !client_.isConnected()) {
        setBanner(loginError_, QStringLiteral("请先连接可用的通知服务。"), true);
        return;
    }
    const auto username = username_->text().trimmed();
    const auto password = password_->text();
    if (username.isEmpty() || password.isEmpty()) {
        setBanner(loginError_, QStringLiteral("请填写应用账号和密码。"), true);
        return;
    }

    loginBusy_ = true;
    loginButton_->setEnabled(false);
    loginButton_->setText(QStringLiteral("正在登录…"));
    setBanner(loginError_, {});
    if (!client_.login(username, password)) {
        loginBusy_ = false;
        loginButton_->setEnabled(verifiedServer_);
        loginButton_->setText(QStringLiteral("登录"));
    }
}
void FluentWindow::logout(){
    if(!client_.isAuthenticated())return;
    const auto message = client_.creationRecoveryKey().isEmpty()
        ? QStringLiteral("退出会清空草稿和当前页面。已经提交的通知仍可能完成，是否退出？")
        : QStringLiteral("退出会清空未提交的草稿和当前页面。待确认通知可在原账号重新登录后查看，是否退出？");
    if ((!title_->text().isEmpty() || !body_->toPlainText().isEmpty() || createBusy_) &&
        !confirm(QStringLiteral("退出当前账号"), message, "logoutConfirm")) return;
    client_.logout();
}
void FluentWindow::clearPrivate(client::SessionEnd reason, const QString& message) {
    using client::SessionEnd;
    const bool preparingLogin = reason == SessionEnd::LoginStarted;
    if ((pendingCreation_ && pendingCreation_->durable) || reason == SessionEnd::LoggedOut ||
        reason == SessionEnd::PasswordChanged || reason == SessionEnd::UsernameChanged) {
        pendingCreation_.reset();
    }
    auto retained = std::move(pendingCreation_);
    recoverableCount_ = 0;
    journalUnreadable_ = false;
    jobs_.clear();
    ++tasksEpoch_;
    ++inboxEpoch_;
    clearMessageSelection();
    statusMessageTimer_.stop();
    resetAccountActions();
    for (auto* bar : findChildren<ElaMessageBar*>()) {
        bar->hide();
        bar->deleteLater();
    }
    tasksBusy_ = inboxBusy_ = false;
    tasksCursor_.clear();
    inboxCursor_.clear();
    tasksQuery_ = {};
    inboxQuery_ = {};
    taskPages_ = 1;
    taskStatus_ = "all";
    diagnosticPlayer_.clear();
    searchTimer_.stop();
    inboxSearchTimer_.stop();
    pages_->stopTransition();
    clearTaskSelection();
    clearDiagnostics();
    if (playerDialog_) playerDialog_->reject();
    if (healthDialog_) healthDialog_->reject();
    healthText_ = nullptr;

    taskModel_->setRowCount(0);
    {
        const QSignalBlocker messageSignals(messages_);
        messages_->clear();
    }
    for (auto* search : {taskSearch_, inboxSearch_}) {
        const QSignalBlocker blocked(search);
        search->clear();
    }
    tasksMore_->setEnabled(false);
    inboxMore_->setEnabled(false);
    taskRefresh_->setEnabled(true);
    inboxRefresh_->setEnabled(true);
    tasksCount_->setText(QStringLiteral("尚未加载"));
    inboxCount_->setText(QStringLiteral("尚未加载"));
    diagnosticName_->clear();
    for (auto* label : {detailTitle_, detailMeta_, detailTargets_, detailEvents_, profileInfo_, identity_}) label->clear();
    detailBody_->clear();
    for (auto* state : {tasksState_, inboxState_, detailState_}) setBanner(state, {});
    for (auto it = stats_.cbegin(); it != stats_.cend(); ++it) {
        const auto status = it.key() == "all" ? QStringLiteral("全部") : statusText(it.key());
        it.value()->setText(status + QStringLiteral("  —"));
    }
    stats_["all"]->setChecked(true);

    clearDraft();
    pendingCreation_ = std::move(retained);
    if (!preparingLogin) {
        username_->clear();
        loginBusy_ = false;
        loginButton_->setText(QStringLiteral("登录"));
    }
    password_->clear();
    showPassword_->setChecked(false);
    sidebar_->hide();
    accountTabs_->hide();
    workspace_->findChild<QWidget*>("pageHeader")->hide();
    route_ = "login";
    pages_->setCurrentWidget(pageMap_["login"]);
    if (!preparingLogin) username_->setFocus(Qt::OtherFocusReason);
    appearance_ = store_.load({});
    appearanceApplied_ = false;
    syncSettings();
    applyAppearance(false);
    if (!client_.isConnected()) {
        verifiedServer_ = false;
        accountFlows_ = false;
        registerEntry_->setEnabled(false);
    }
    loginButton_->setEnabled(verifiedServer_ && !loginBusy_);
    const bool sessionError = reason == SessionEnd::Expired || reason == SessionEnd::Invalidated ||
                              reason == SessionEnd::LoginTimedOut;
    footer_->hide();
    if (!preparingLogin && reason != SessionEnd::Connecting) setBanner(loginError_, message, sessionError);
}
QString FluentWindow::send(const QString& op,const QJsonObject& data,Handler handler,const QString& requestId){
    const QString id=client_.request(op,data,requestId);
    if(!id.isEmpty())jobs_.insert(id,std::move(handler));
    else handler({{"ok",false},{"code","CLIENT_SEND_FAILED"}});
    return id;
}
void FluentWindow::handleResponse(const QString& op, const QJsonObject& response) {
    if (op == "login") {
        loginBusy_ = false;
        loginButton_->setText(QStringLiteral("登录"));
        loginButton_->setEnabled(verifiedServer_ && client_.isConnected());
        password_->clear();
        if (!response.value("ok").toBool()) setBanner(loginError_, failureMessage(response), true);
        return;
    }
    auto handler = jobs_.take(response.value("request_id").toString());
    if (handler) handler(response);
}
bool FluentWindow::navigate(const QString& route){
    if(!client_.isAuthenticated()||!pageMap_.contains(route)||route=="login")return false;
    if((route=="tasks"||route=="create")&&!admin()){notify(QStringLiteral("此账号只能查看自己的通知。"),true);return false;}
    route_=route;pages_->navigate(pageMap_[route],animate());
    const QMap<QString,QString> titles={{"tasks",QStringLiteral("任务管理")},{"create",QStringLiteral("创建通知")},{"inbox",admin()?QStringLiteral("投递诊断"):QStringLiteral("玩家信箱")},{"profile",QStringLiteral("账号与外观")},{"settings",QStringLiteral("账号与外观")}};
    heading_->setText(titles[route]);
    accountTabs_->setVisible(route == "profile" || route == "settings");
    if (route == "profile") accountTab_->setChecked(true);
    if (route == "settings") appearanceTab_->setChecked(true);
    updateNavigation();
    if (route == "tasks") {
        loadTasks();
        loadStats();
    } else if (route == "inbox") {
        if (admin()) refreshHealth();
        if (inboxTabs_->currentIndex() == 0) loadDeliveryRecords();
        else loadInbox();
    } else if (route == "profile") {
        updateProfile();
    } else if (route == "settings") {
        syncSettings();
    }
    return true;
}
void FluentWindow::loadTasks(bool more, bool quiet) {
    if (!admin() || !client_.isAuthenticated()) return;
    QJsonObject query{{"limit", 30}, {"query", taskSearch_->text()}, {"summary_only", true}};
    if (taskStatus_ != "all") query.insert("status", taskStatus_);
    if (more && (tasksBusy_ || tasksCursor_.isEmpty() || query != tasksQuery_)) return;
    if (!more) ++tasksEpoch_;
    const auto epoch = tasksEpoch_;
    tasksBusy_ = true;
    tasksMore_->setEnabled(false);
    taskRefresh_->setEnabled(false);
    auto data = query;
    if (more) data.insert("before_id", tasksCursor_);
    if (!quiet) setBanner(tasksState_, QStringLiteral("正在加载通知…"));
    send("list_notices", data, [this, epoch, more, quiet, query](const QJsonObject& response) {
        if (epoch != tasksEpoch_) return;
        tasksBusy_ = false;
        taskRefresh_->setEnabled(true);
        if (!response.value("ok").toBool()) {
            setBanner(tasksState_, failureMessage(response), true);
            tasksMore_->setEnabled(query == tasksQuery_ && !tasksCursor_.isEmpty());
            return;
        }
        const bool preservePosition = quiet && !more && query == tasksQuery_;
        const QSignalBlocker selectionSignals(tasks_->selectionModel());
        const int scroll = tasks_->verticalScrollBar()->value();
        if (more) {
            ++taskPages_;
        } else {
            tasksQuery_ = query;
            taskPages_ = 1;
            taskModel_->setRowCount(0);
        }
        const auto result = response.value("data").toObject();
        for (const auto& value : result.value("notices").toArray()) {
            const auto notice = value.toObject();
            const auto id = notice.value("id").toString();
            const auto status = notice.value("status").toString();
            auto* title = new QStandardItem(notice.value("title").toString().simplified());
            auto* state = new QStandardItem(statusText(status));
            title->setToolTip((title->text() + " · #" + id).toHtmlEscaped());
            title->setData(id, Qt::UserRole);
            state->setData(status, Qt::UserRole + 1);
            taskModel_->appendRow({
                title,
                new QStandardItem(localDate(notice.value("execute_at_utc").toString()).mid(5)),
                new QStandardItem(QStringLiteral("%1 位玩家").arg(notice.value("target_count").toInt())),
                state,
            });
            if (id == currentTask_) tasks_->selectRow(title->row());
        }
        if (preservePosition) tasks_->verticalScrollBar()->setValue(scroll);
        tasksCursor_ = result.value("next_before_id").toString();
        tasksMore_->setEnabled(result.value("has_more").toBool());
        const int rowCount = taskModel_->rowCount();
        const auto count = QStringLiteral("已显示 %1 条通知").arg(rowCount);
        tasksCount_->setText(taskPages_ > 1 ? count + QStringLiteral(" · 更多页需手动刷新") : count);
        if (rowCount > 0) {
            setBanner(tasksState_, {});
        } else if (query.value("query").toString().trimmed().isEmpty() && !query.contains("status")) {
            setBanner(tasksState_, QStringLiteral("还没有通知，点击“创建通知”开始。"));
        } else {
            setBanner(tasksState_, QStringLiteral("没有符合条件的通知，可调整搜索或筛选。"));
        }
    });
}
void FluentWindow::loadStats() {
    if (!admin()) return;
    send("notice_stats", {}, [this](const QJsonObject& response) {
        if (!response.value("ok").toBool()) return;
        const auto data = response.value("data").toObject();
        for (auto it = stats_.begin(); it != stats_.end(); ++it) {
            const auto label = it.key() == "all" ? QStringLiteral("全部") : statusText(it.key());
            it.value()->setText(label + "  " + QString::number(data.value(it.key()).toDouble(), 'f', 0));
        }
    });
}
void FluentWindow::loadInbox(bool more, bool quiet) {
    if (!client_.isAuthenticated()) return;
    const bool diagnosing = admin();
    if (diagnosing && diagnosticPlayer_.isEmpty()) {
        setBanner(inboxState_, QStringLiteral("先选择玩家，查看对应的投递结果。"));
        return;
    }
    QJsonObject query{{"limit", 30}, {"query", inboxSearch_->text()}, {"preview_only", true}};
    if (diagnosing) query.insert("player_id", diagnosticPlayer_);
    if (more && (inboxBusy_ || inboxCursor_.isEmpty() || query != inboxQuery_)) return;
    if (!more) ++inboxEpoch_;
    const auto epoch = inboxEpoch_;
    inboxBusy_ = true;
    inboxMore_->setEnabled(false);
    inboxRefresh_->setEnabled(false);
    auto data = query;
    if (more) data.insert("before_id", inboxCursor_);
    if (!quiet) setBanner(inboxState_, QStringLiteral("正在加载消息…"));
    send(diagnosing ? "list_inbox" : "list_my_inbox", data, [this, epoch, more, quiet, query](const QJsonObject& response) {
        if (epoch != inboxEpoch_) return;
        inboxBusy_ = false;
        inboxRefresh_->setEnabled(true);
        if (!response.value("ok").toBool()) {
            setBanner(inboxState_, failureMessage(response), true);
            inboxMore_->setEnabled(query == inboxQuery_ && !inboxCursor_.isEmpty());
            return;
        }
        const bool preservePosition = quiet && !more && query == inboxQuery_;
        const int scroll = messages_->verticalScrollBar()->value();
        inboxQuery_ = query;
        const auto result = response.value("data").toObject();
        QListWidgetItem* selected = nullptr;
        {
            const QSignalBlocker blocked(messages_);
            if (!more) messages_->clear();
            for (const auto& value : result.value("messages").toArray()) {
                const auto message = value.toObject();
                const auto title = message.value("title").toString();
                auto* item = new QListWidgetItem(title.simplified() + "\n" +
                    message.value("body").toString().simplified().left(42) + "\n" +
                    localDate(message.value("created_at_utc").toString()).mid(5), messages_);
                item->setToolTip(title.toHtmlEscaped());
                item->setData(Qt::UserRole, message.toVariantMap());
                item->setSizeHint(QSize(0, appearance_.compact ? 57 : 69));
            }
            for (int row = 0; row < messages_->count(); ++row) {
                auto* item = messages_->item(row);
                if (item->data(Qt::UserRole).toMap().value("id").toString() == currentMessage_) {
                    selected = item;
                    break;
                }
            }
            if (!selected) selected = messages_->item(0);
            if (selected) messages_->setCurrentItem(selected);
        }
        if (preservePosition) messages_->verticalScrollBar()->setValue(scroll);
        inboxCursor_ = result.value("next_before_id").toString();
        inboxMore_->setEnabled(result.value("has_more").toBool());
        const auto count = QStringLiteral("已载入 %1 条消息").arg(messages_->count());
        inboxCount_->setText(messages_->count() > 30 ? count + QStringLiteral(" · 更多页需手动刷新") : count);
        if (!selected) {
            setBanner(inboxState_, query.value("query").toString().trimmed().isEmpty()
                ? QStringLiteral("暂时没有消息，新的活动通知会出现在这里。")
                : QStringLiteral("没有匹配的消息，可调整搜索。"));
            clearMessageSelection();
            return;
        }
        setBanner(inboxState_, {});
        const auto message = QJsonObject::fromVariantMap(selected->data(Qt::UserRole).toMap());
        if (currentMessage_ != message.value("id").toString() || messageBody_->document()->isEmpty()) {
            loadMessage(message);
        }
    });
}
void FluentWindow::loadMessage(const QJsonObject& message) {
    const auto id = message.value("id").toString();
    if (id.isEmpty() || !client_.isAuthenticated()) return;
    currentMessage_ = id;
    const auto epoch = ++messageEpoch_;
    messageTitle_->setText(message.value("title").toString());
    messageDate_->setText(QStringLiteral("正在读取…"));
    messageBody_->clear();
    messageSource_.clear();
    sourceButton_->hide();
    send("get_message", {{"message_id", id}}, [this, id, epoch](const QJsonObject& response) {
        if (epoch != messageEpoch_ || id != currentMessage_) return;
        if (!response.value("ok").toBool()) {
            messageDate_->setText(failureMessage(response));
            return;
        }
        const auto data = response.value("data").toObject();
        messageTitle_->setText(data.value("title").toString());
        messageDate_->setText(QStringLiteral("收到时间 · ") + localDate(data.value("created_at_utc").toString()));
        messageBody_->setPlainText(data.value("body").toString());
        QTextCursor paragraphs(messageBody_->document());
        paragraphs.select(QTextCursor::Document);
        QTextBlockFormat spacing;
        spacing.setLineHeight(152, QTextBlockFormat::ProportionalHeight);
        paragraphs.mergeBlockFormat(spacing);
        messageSource_ = admin() ? data.value("notice_id").toString() : QString();
        sourceButton_->setVisible(!messageSource_.isEmpty());
    });
}
void FluentWindow::clearMessageSelection() {
    ++messageEpoch_;
    currentMessage_.clear();
    messageSource_.clear();
    messageTitle_->setText(QStringLiteral("选择一条消息阅读"));
    messageDate_->clear();
    messageBody_->clear();
    sourceButton_->hide();
}
void FluentWindow::showTask(const QString& id) {
    if (!admin() || id.isEmpty()) return;
    currentTask_ = id;
    const auto epoch = ++detailEpoch_;
    detailTitle_->setText(QStringLiteral("正在加载…"));
    detailMeta_->clear();
    detailBody_->clear();
    detailTargets_->clear();
    detailEvents_->clear();
    setBanner(detailState_, {});
    cancelButton_->setEnabled(false);
    detailPlaceholder_->hide();
    taskDetails_->show();
    const QSignalBlocker selectionSignals(tasks_->selectionModel());
    tasks_->selectionModel()->clear();
    for (int row = 0; row < taskModel_->rowCount(); ++row) {
        if (taskModel_->index(row, 0).data(Qt::UserRole).toString() != id) continue;
        tasks_->selectRow(row);
        break;
    }
    send("get_notice", {{"notice_id", id}}, [this, id, epoch](const QJsonObject& response) {
        if (epoch != detailEpoch_ || id != currentTask_) return;
        if (response.value("ok").toBool()) {
            fillTask(response.value("data").toObject());
        } else {
            detailTitle_->setText(QStringLiteral("详情加载失败"));
            setBanner(detailState_, failureMessage(response), true);
        }
    });
}
void FluentWindow::fillTask(const QJsonObject& data) {
    const auto status = data.value("status").toString();
    detailTitle_->setText(data.value("title").toString());
    detailMeta_->setText(QStringLiteral("%1 · #%2\n发送时间 · %3\n已尝试 %4 次")
        .arg(statusText(status), data.value("id").toString(), localDate(data.value("execute_at_utc").toString()))
        .arg(data.value("attempts").toInt()));
    detailBody_->setPlainText(data.value("body").toString());
    QStringList targets;
    for (const auto& value : data.value("players").toArray()) {
        const auto player = value.toObject();
        targets.append(player.value("display_name").toString() + QStringLiteral(" · ") + player.value("id").toString());
    }
    detailTargets_->setText(targets.join('\n'));
    detailEvents_->setText(noticeTimeline(data.value("events").toArray()));
    cancelButton_->setProperty("noticeStatus", status);
    cancelButton_->setEnabled(status == "scheduled");
    const auto error = noticeErrorText(data.value("last_error").toString());
    setBanner(detailState_, error, !error.isEmpty());
}
void FluentWindow::clearTaskSelection() {
    ++detailEpoch_;
    currentTask_.clear();
    tasks_->selectionModel()->clear();
    taskDetails_->hide();
    detailPlaceholder_->show();
}
void FluentWindow::cancelTask() {
    if (!admin() || currentTask_.isEmpty() || cancelButton_->property("noticeStatus") != "scheduled") return;
    const auto id = currentTask_;
    if (!confirm(QStringLiteral("取消待发送通知"),
                 QStringLiteral("确认取消这条通知？已开始发送的任务将由服务端判断是否还能取消。"),
                 "cancelConfirm")) return;
    if (!client_.isAuthenticated() || currentTask_ != id) return;
    cancelButton_->setEnabled(false);
    setBanner(detailState_, QStringLiteral("正在取消…"));
    send("cancel_notice", {{"notice_id", id}}, [this, id](const QJsonObject& response) {
        if (response.value("ok").toBool()) {
            const auto canceled = QStringLiteral("通知已取消。");
            if (currentTask_ == id) {
                fillTask(response.value("data").toObject());
                setBanner(detailState_, canceled);
            }
            notify(canceled);
            loadStats();
            loadTasks(false, true);
            return;
        }

        if (currentTask_ != id) return;
        const auto error = failureMessage(response);
        cancelButton_->setEnabled(cancelButton_->property("noticeStatus") == "scheduled");
        setBanner(detailState_, error, true);
        const auto epoch = detailEpoch_;
        send("get_notice", {{"notice_id", id}}, [this, id, epoch, error](const QJsonObject& result) {
            if (id != currentTask_ || epoch != detailEpoch_ || !result.value("ok").toBool()) return;
            fillTask(result.value("data").toObject());
            setBanner(detailState_, error, true);
        });
    });
}
void FluentWindow::updateProfile() {
    const auto profile = account();
    if (profile.isEmpty()) return;
    const auto display = profile.value("display_name").toString();
    const auto role = roleText(profile);
    identity_->setText(display + "\n" + role);
    auto accountLine = QStringLiteral("%1 · %2 · 账号 #%3").arg(role,
        profile.value("username").toString(), profile.value("id").toString());
    if (!admin()) accountLine += QStringLiteral(" · 玩家 #") + profile.value("player_id").toString();
    profileInfo_->setText(display + "\n" + accountLine);
}
void FluentWindow::setBanner(QLabel* label, const QString& value, bool error) {
    const bool announceError = error && !value.isEmpty() && (value != label->text() || !label->isVisible());
    label->setText(value);
    const auto severity = error ? QStringLiteral("error") : QStringLiteral("muted");
    if (label->property("severity").toString() != severity) {
        label->setProperty("severity", severity);
        label->style()->unpolish(label);
        label->style()->polish(label);
    }
    label->setVisible(!value.isEmpty());
    if (announceError && label->isVisible() && QAccessible::isActive()) {
        QAccessibleEvent event(label, QAccessible::Alert);
        QAccessible::updateAccessibility(&event);
    }
}
void FluentWindow::notify(const QString& value, bool error) {
    setBanner(footer_, value, error);
    statusMessageTimer_.start(error ? 3500 : 2600);
}
void FluentWindow::updateConnection(const QString& value, bool available) {
    healthButton_->setText(QStringLiteral("● ") + value);
    healthButton_->setProperty("available", available);
    loginStatus_->setText(value);
    if (client_.isAuthenticated() && !statusMessageTimer_.isActive()) setBanner(footer_, value);
}
QString FluentWindow::failureMessage(const QJsonObject& response) const {
    static const QHash<QString, QString> messages{
        {"AUTH_FAILED", QStringLiteral("账号或密码不正确，或账号暂不可用。")},
        {"ROLE_MISMATCH", QStringLiteral("当前账号无法在此处登录。")},
        {"AUTH_RATE_LIMITED", QStringLiteral("登录尝试较多，请稍后再试。")},
        {"ACCOUNT_EXISTS", QStringLiteral("这个账号名已被使用，请换一个账号名。")},
        {"USERNAME_RESERVED", QStringLiteral("admin 是保留用户名，请换一个玩家账号。")},
        {"OLD_PASSWORD_INCORRECT", QStringLiteral("原密码不正确，请重新输入。")},
        {"PASSWORD_UNCHANGED", QStringLiteral("新密码需要与原密码不同。")},
        {"USERNAME_UNCHANGED", QStringLiteral("新账号需要与当前账号不同。")},
        {"ACCOUNT_RATE_LIMITED", QStringLiteral("账号操作较多，请一分钟后重试。")},
        {"DATABASE_ERROR", QStringLiteral("消息服务暂时无法读取数据，请稍后刷新或查看服务状态。")},
        {"SERVER_BUSY", QStringLiteral("服务正在处理较多请求，请稍后重试。")},
        {"CLIENT_TIMEOUT", QStringLiteral("等待结果超时，请稍后重试。")},
        {"CLIENT_SEND_FAILED", QStringLiteral("连接暂时不可用，请重连后再试。")},
        {"UNKNOWN_PLAYER", QStringLiteral("所选玩家已不存在，请重新选择玩家。")},
        {"REQUEST_CONFLICT", QStringLiteral("这次提交与已保存内容不同，请重新创建一条通知。")},
        {"NOT_FOUND", QStringLiteral("内容不存在或不可访问，请刷新列表。")},
        {"ALREADY_EXECUTING", QStringLiteral("通知已开始发送，无法取消。")},
        {"NOT_CANCELABLE", QStringLiteral("通知当前状态不允许取消，请刷新查看结果。")},
        {"FORBIDDEN", QStringLiteral("当前账号没有执行此操作的权限。")},
        {"INVALID_INPUT", QStringLiteral("输入不符合要求，请检查内容、时间、搜索长度和所选玩家。")},
        {"RESPONSE_TOO_LARGE", QStringLiteral("结果超过读取上限，请缩小查询范围。")},
    };
    return messages.value(response.value("code").toString(), QStringLiteral("操作暂时未完成，请稍后重试。"));
}
void FluentWindow::enableManagedRuntime(std::function<void()> reconnect,std::function<void()> close){managedReconnect_=std::move(reconnect);managedClose_=std::move(close);runtimePanel_->show();}
void FluentWindow::setLaunchStatus(const QString& value,bool error){setBanner(runtimeState_,value,error);if(route_=="login"){setBanner(loginStatus_,value,error);setBanner(loginError_,error?value:QString{},error);}else setBanner(footer_,value,error);}
void FluentWindow::setRetryAvailable(bool available){retryConnection_->setVisible(available);}
void FluentWindow::closeEvent(QCloseEvent* event){store_.settings().setValue("window/geometry",saveGeometry());store_.settings().sync();if(managedClose_){event->ignore();managedClose_();return;}ElaWidget::closeEvent(event);}
} // namespace gamenotify::desktop
