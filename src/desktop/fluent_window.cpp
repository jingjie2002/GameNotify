#include "desktop/fluent_window.h"
#include <ElaApplication.h>
#include <ElaComboBox.h>
#include <ElaLineEdit.h>
#include <ElaMessageBar.h>
#include <ElaPushButton.h>
#include <ElaRadioButton.h>
#include <ElaTableView.h>
#include <ElaTheme.h>
#include <ElaToggleSwitch.h>
#include <QApplication>
#include <QCloseEvent>
#include <QCryptographicHash>
#include <QDateTimeEdit>
#include <QDialog>
#include <QFileDialog>
#include <QFileInfo>
#include <QGridLayout>
#include <QJsonDocument>
#include <QLabel>
#include <QListWidget>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPlainTextEdit>
#include <QPropertyAnimation>
#include <QResizeEvent>
#include <QScreen>
#include <QScrollBar>
#include <QSignalBlocker>
#include <QSlider>
#include <QStandardItemModel>
#include <QStackedWidget>
#include <QStyle>
#include <QUuid>

// Resource initialization must be outside a C++ namespace.
static void initializeDesktopAssets() { Q_INIT_RESOURCE(desktop_assets); }

namespace gamenotify::desktop {
namespace {
QString freshId(){return QUuid::createUuid().toString(QUuid::WithoutBraces);}
QString roleText(const QJsonObject& account){return account.value("role")=="admin"?QStringLiteral("管理员"):QStringLiteral("玩家");}
bool confirm(QWidget* parent,const QString& title,const QString& message,const char* name) {
    QMessageBox box(QMessageBox::Question,title,message,QMessageBox::Yes|QMessageBox::No,parent);box.setObjectName(name);
    box.setButtonText(QMessageBox::Yes,QStringLiteral("确认"));box.setButtonText(QMessageBox::No,QStringLiteral("保留"));box.setDefaultButton(QMessageBox::No);
    return box.exec()==QMessageBox::Yes;
}
}
FluentWindow::FluentWindow(QWidget* parent):ElaWidget(parent),client_(this) {
    initializeDesktopAssets();buildUi();wireClient();appearance_=store_.load({});syncSettings();applyAppearance(false);clearDraft();
    const auto saved=store_.settings().value("window/geometry").toByteArray();
    bool placed=!saved.isEmpty()&&restoreGeometry(saved);
    if(placed){placed=false;for(auto* screen:QGuiApplication::screens())if(screen->availableGeometry().intersects(frameGeometry()))placed=true;}
    if(!placed)moveToCenter();
    refreshTimer_.setInterval(3000);connect(&refreshTimer_,&QTimer::timeout,this,[this]{
        if(!client_.isAuthenticated())return;
        if(admin()&&route_=="tasks"){loadStats();if(!tasksBusy_&&taskPages_==1&&!taskSearch_->hasFocus())loadTasks(false,true);}
        if(route_=="inbox"&&!inboxBusy_&&messages_->count()<=30&&(!inboxSearch_->hasFocus()||inboxSearch_->text().isEmpty()))loadInbox(false,true);
        if(detailOverlay_->isVisible()&&!currentTask_.isEmpty()){
            const auto id=currentTask_;const auto epoch=detailEpoch_;send("get_notice",{{"notice_id",id}},[this,id,epoch](const QJsonObject& r){if(epoch==detailEpoch_&&id==currentTask_&&r.value("ok").toBool())fillTask(r.value("data").toObject());});
        }
    });refreshTimer_.start();
    systemTimer_.setInterval(2000);connect(&systemTimer_,&QTimer::timeout,this,[this]{if(appearance_.theme=="system"&&dark_!=systemDark())applyAppearance(false);});systemTimer_.start();
}
FluentWindow::~FluentWindow(){QObject::disconnect(&client_,nullptr,this,nullptr);jobs_.clear();}
void FluentWindow::wireClient() {
    connect(&client_,&client::NoticeClient::connected,this,[this]{
        updateConnection(QStringLiteral("正在确认通知服务…"),false);
        const QString id=client_.hello();
        if(!id.isEmpty())jobs_.insert(id,[this](const QJsonObject& r){
            const auto d=r.value("data").toObject();verifiedServer_=r.value("ok").toBool()&&d.value("server")=="GameNotify"&&d.value("protocol_version").toInt()==2&&d.value("account_management_version").toInt()==2;
            connecting_=false;
            updateConnection(verifiedServer_?QStringLiteral("已连接，可以登录"):QStringLiteral("服务版本不匹配，请关闭旧版后重新打开新版"),verifiedServer_);
            loginButton_->setEnabled(verifiedServer_&&!loginBusy_);
            accountFlows_=verifiedServer_&&d.value("account_flows").toBool();refreshAccountActions();
            setRetryAvailable(!verifiedServer_);
            if(verifiedServer_)emit connectionReady();
            else emit connectionRejected(QStringLiteral("服务版本不匹配，请关闭旧版后重新打开新版"));
        });
    });
    connect(&client_,&client::NoticeClient::disconnected,this,[this]{
        if(connecting_)return;
        if(managedReconnect_){emit connectionLost();return;}
        updateConnection(QStringLiteral("连接已断开，正在恢复连接…"),false);
        setRetryAvailable(true);
    });
    connect(&client_,&client::NoticeClient::response,this,&FluentWindow::handleResponse);
    connect(&client_,&client::NoticeClient::sessionEnded,this,&FluentWindow::clearPrivate);
    connect(&client_,&client::NoticeClient::transportError,this,[this](const QString& error){
        if(!client_.isConnected()&&managedReconnect_){connecting_=false;emit connectionLost();return;}
        const QString friendly=client_.isConnected()?QStringLiteral("请求暂时无法发送，请稍后重试。"):QStringLiteral("通知服务无法连接，请检查服务后重试。");
        if(!client_.isConnected()){connecting_=false;setRetryAvailable(true);}
        Q_UNUSED(error);setBanner(footer_,friendly,true);if(route_=="login")setBanner(loginError_,friendly,true);
    });
    connect(&client_,&client::NoticeClient::authenticated,this,[this](const QJsonObject& profile){
        profile_=profile;loginBusy_=false;loginButton_->setText(QStringLiteral("登录"));password_->clear();showPassword_->setIsToggled(false);
        sidebar_->show();workspace_->findChild<QWidget*>("pageHeader")->show();
        usernamePanel_->setVisible(admin());newUsername_->setText(profile.value("username").toString());
        navigation_["tasks"]->setVisible(admin());navigation_["create"]->setVisible(admin());navigation_["inbox"]->setText(admin()?QStringLiteral("投递诊断"):QStringLiteral("我的通知"));diagnosticRow_->setVisible(admin());sourceButton_->hide();
        appearance_=store_.load(profile.value("id").toString());appearanceApplied_=false;syncSettings();applyAppearance(false);updateProfile();updateConnection(admin()?QStringLiteral("服务运行中"):QStringLiteral("已连接"),true);
        navigate(admin()?"tasks":"inbox");
        if(recovery_&&recovery_->accountId==profile.value("id").toString()&&admin()){
            const auto recovery=*recovery_;draftRequestId_=recovery.requestId;submittedFingerprint_=recovery.fingerprint;submittedData_=recovery.data;selectedPlayers_=recovery.players;
            title_->setText(recovery.data.value("title").toString());body_->setPlainText(recovery.data.value("body").toString());
            const auto time=QDateTime::fromString(recovery.data.value("execute_at").toString(),Qt::ISODateWithMs);
            if(recovery.immediate)immediate_->setChecked(true);else{scheduled_->setChecked(true);executeAt_->setDateTime(time.toLocalTime());}
            renderTargets();updatePreview();setBanner(createState_,QStringLiteral("上次提交的结果尚未确认。保留原内容重试不会重复创建。"));navigate("create");
        }else recovery_.reset();
        setBanner(loginError_,{});notify(QStringLiteral("登录成功。"));
    });
}
void FluentWindow::connectToServer(quint16 port){connecting_=true;port_=port;verifiedServer_=false;accountFlows_=false;loginBusy_=false;setRetryAvailable(false);setBanner(loginError_,{});loginButton_->setEnabled(false);registerEntry_->setEnabled(false);client_.connectToServer(port);connecting_=false;updateConnection(QStringLiteral("正在连接通知服务…"),false);}
void FluentWindow::login(){
    if(loginBusy_||accountBusy_||accountForms_->currentIndex()!=0)return;
    if(!verifiedServer_||!client_.isConnected()){setBanner(loginError_,QStringLiteral("请先连接可用的通知服务。"),true);return;}
    const QString username=username_->text().trimmed(),password=password_->text();
    if(username.isEmpty()||password.isEmpty()){setBanner(loginError_,QStringLiteral("请填写应用账号和密码。"),true);return;}
    loginBusy_=true;loginButton_->setEnabled(false);loginButton_->setText(QStringLiteral("正在登录…"));setBanner(loginError_,{});
    if(!client_.login(username,password)){loginBusy_=false;loginButton_->setEnabled(verifiedServer_);loginButton_->setText(QStringLiteral("登录"));}
}
void FluentWindow::logout(){
    if(!client_.isAuthenticated())return;
    if((!title_->text().isEmpty()||!body_->toPlainText().isEmpty()||createBusy_)&&!confirm(this,QStringLiteral("退出当前账号"),QStringLiteral("退出会清空草稿和当前页面。已经提交的通知仍可能完成，是否退出？"),"logoutConfirm"))return;
    recovery_.reset();client_.logout();
}
void FluentWindow::clearPrivate(const QString& reason){
    const bool signing=loginBusy_&&reason==QStringLiteral("正在登录");
    const bool preserveRecovery=reason.startsWith(QStringLiteral("连接已断开"))||reason==QStringLiteral("尚未登录")||signing;
    const auto retained=preserveRecovery?recovery_:std::nullopt;
    jobs_.clear();profile_={};++tasksEpoch_;++inboxEpoch_;++messageEpoch_;++detailEpoch_;++playersEpoch_;++toastEpoch_;
    resetAccountActions();
    for(auto* bar:findChildren<ElaMessageBar*>()){bar->hide();bar->deleteLater();}
    tasksBusy_=inboxBusy_=createBusy_=false;tasksCursor_.clear();inboxCursor_.clear();diagnosticPlayer_.clear();currentTask_.clear();currentMessage_.clear();messageSource_.clear();taskPages_=1;
    searchTimer_.stop();inboxSearchTimer_.stop();pages_->stopTransition();
    if(drawerAnimation_){drawerAnimation_->stop();drawerAnimation_->deleteLater();}detailOverlay_->hide();
    if(playerDialog_)playerDialog_->reject();if(healthDialog_)healthDialog_->reject();healthText_=nullptr;
    taskModel_->setRowCount(0);{QSignalBlocker block(messages_);messages_->clear();}
    {QSignalBlocker block(taskSearch_);taskSearch_->clear();}{QSignalBlocker block(inboxSearch_);inboxSearch_->clear();}{QSignalBlocker block(taskFilter_);taskFilter_->setCurrentIndex(0);}
    tasksMore_->setEnabled(false);inboxMore_->setEnabled(false);taskRefresh_->setEnabled(true);inboxRefresh_->setEnabled(true);
    tasksCount_->setText(QStringLiteral("尚未加载"));inboxCount_->setText(QStringLiteral("尚未加载"));diagnosticName_->clear();
    messageTitle_->setText(QStringLiteral("选择一条消息阅读"));messageDate_->clear();messageBody_->clear();sourceButton_->hide();
    detailTitle_->clear();detailMeta_->clear();detailBody_->clear();detailTargets_->clear();detailEvents_->clear();profileInfo_->clear();identity_->clear();welcome_->clear();
    for(auto* label:{tasksState_,inboxState_,detailState_})setBanner(label,{});
    for(auto it=stats_.begin();it!=stats_.end();++it)it.value()->setText((it.key()=="all"?QStringLiteral("全部任务"):statusText(it.key()))+"\n—");
    clearDraft();recovery_=retained;if(!signing){username_->clear();loginBusy_=false;loginButton_->setText(QStringLiteral("登录"));}
    password_->clear();showPassword_->setIsToggled(false);sidebar_->hide();workspace_->findChild<QWidget*>("pageHeader")->hide();route_="login";pages_->setCurrentWidget(pageMap_["login"]);
    appearance_=store_.load({});appearanceApplied_=false;syncSettings();applyAppearance(false);
    if(!client_.isConnected()){verifiedServer_=false;accountFlows_=false;registerEntry_->setEnabled(false);}
    loginButton_->setEnabled(verifiedServer_&&!loginBusy_);sidebarStatus_->setText(QStringLiteral("尚未登录"));
    setBanner(footer_,reason,reason.contains(QStringLiteral("失效"))||reason.contains(QStringLiteral("过期")));
    if(!signing&&reason!=QStringLiteral("尚未登录"))setBanner(loginError_,reason,reason.contains(QStringLiteral("失效"))||reason.contains(QStringLiteral("过期")));
}
QString FluentWindow::send(const QString& op,const QJsonObject& data,Handler handler,const QString& requestId){
    const QString id=client_.request(op,data,requestId);
    if(!id.isEmpty())jobs_.insert(id,std::move(handler));
    else handler({{"ok",false},{"code","CLIENT_SEND_FAILED"}});
    return id;
}
void FluentWindow::handleResponse(const QString& op,const QJsonObject& response){
    if(op=="login"){
        loginBusy_=false;loginButton_->setText(QStringLiteral("登录"));loginButton_->setEnabled(verifiedServer_&&client_.isConnected());password_->clear();
        if(!response.value("ok").toBool())setBanner(loginError_,failureMessage(response),true);return;
    }
    const QString id=response.value("request_id").toString();if(!jobs_.contains(id))return;auto handler=jobs_.take(id);handler(response);
}
bool FluentWindow::navigate(const QString& route){
    if(!client_.isAuthenticated()||!pageMap_.contains(route)||route=="login")return false;
    if((route=="tasks"||route=="create")&&!admin()){notify(QStringLiteral("此账号只能查看自己的通知。"),true);return false;}
    closeDrawer();route_=route;pages_->navigate(pageMap_[route],animate());
    const QMap<QString,QString> titles={{"tasks",QStringLiteral("任务管理")},{"create",QStringLiteral("创建通知")},{"inbox",admin()?QStringLiteral("投递诊断"):QStringLiteral("我的通知")},{"profile",QStringLiteral("个人信息")},{"settings",QStringLiteral("外观与设置")}};
    const QMap<QString,QString> descriptions={{"tasks",QStringLiteral("管理活动通知，查看发送进度")},{"create",QStringLiteral("填写内容、选择玩家，安排发送时间")},{"inbox",admin()?QStringLiteral("查看目标玩家的消息和投递结果"):QStringLiteral("属于当前登录玩家的活动消息")},{"profile",QStringLiteral("当前身份与连接信息")},{"settings",QStringLiteral("调整属于你的桌面外观")}};
    heading_->setText(titles[route]);subtitle_->setText(descriptions[route]);
    for(auto it=navigation_.begin();it!=navigation_.end();++it){const bool selected=it.key()==route;it.value()->setChecked(selected);it.value()->setLightDefaultColor(selected?QColor("#e8f0ff"):QColor(Qt::transparent));it.value()->setDarkDefaultColor(selected?QColor("#2d4263"):QColor(Qt::transparent));it.value()->setLightTextColor(selected?QColor("#2f76ff"):QColor("#60748d"));it.value()->setDarkTextColor(selected?QColor("#76afff"):QColor("#c0cce0"));}
    if(route=="tasks"){loadTasks();loadStats();}else if(route=="inbox")loadInbox();else if(route=="profile")updateProfile();else if(route=="settings")syncSettings();return true;
}
void FluentWindow::loadTasks(bool more,bool quiet){
    if(!admin()||!client_.isAuthenticated()||(more&&(tasksBusy_||tasksCursor_.isEmpty())))return;
    if(!more){++tasksEpoch_;taskPages_=1;}const auto epoch=tasksEpoch_;tasksBusy_=true;tasksMore_->setEnabled(false);taskRefresh_->setEnabled(false);
    QJsonObject data{{"limit",30},{"query",taskSearch_->text()}};if(more)data.insert("before_id",tasksCursor_);if(taskFilter_->currentData()!="all")data.insert("status",taskFilter_->currentData().toString());
    if(!quiet)setBanner(tasksState_,QStringLiteral("正在加载通知…"));
    send("list_notices",data,[this,epoch,more](const QJsonObject& response){
        if(epoch!=tasksEpoch_)return;tasksBusy_=false;taskRefresh_->setEnabled(true);
        if(!response.value("ok").toBool()){setBanner(tasksState_,failureMessage(response),true);tasksMore_->setEnabled(!tasksCursor_.isEmpty());return;}
        if(!more)taskModel_->setRowCount(0);else ++taskPages_;
        const auto result=response.value("data").toObject();for(const auto& value:result.value("notices").toArray()){
            const auto notice=value.toObject();QList<QStandardItem*> row;
            row<<new QStandardItem(notice.value("title").toString()+"\n#"+notice.value("id").toString())<<new QStandardItem(localDate(notice.value("execute_at_utc").toString()).mid(5))<<new QStandardItem(QString::number(notice.value("target_count").toInt())+QStringLiteral(" 位玩家"))<<new QStandardItem(statusText(notice.value("status").toString()));
            row[0]->setData(notice.value("id").toString(),Qt::UserRole);row[3]->setData(notice.value("status").toString(),Qt::UserRole+1);taskModel_->appendRow(row);
        }
        tasksCursor_=result.value("next_before_id").toString();tasksMore_->setEnabled(result.value("has_more").toBool());tasksCount_->setText(QStringLiteral("已显示 %1 条通知").arg(taskModel_->rowCount()));
        setBanner(tasksState_,taskModel_->rowCount()?QString():taskSearch_->text().trimmed().isEmpty()&&taskFilter_->currentData()=="all"?QStringLiteral("还没有通知，点击“创建通知”开始。"):QStringLiteral("没有符合条件的通知，可调整搜索或筛选。"));
    });
}
void FluentWindow::loadStats(){if(!admin()||!client_.isAuthenticated())return;send("notice_stats",{},[this](const QJsonObject& response){if(!response.value("ok").toBool())return;const auto data=response.value("data").toObject();for(auto it=stats_.begin();it!=stats_.end();++it)it.value()->setText((it.key()=="all"?QStringLiteral("全部任务"):statusText(it.key()))+"\n"+QString::number(data.value(it.key()).toDouble(),'f',0));});}
void FluentWindow::loadInbox(bool more,bool quiet){
    if(!client_.isAuthenticated()||(more&&(inboxBusy_||inboxCursor_.isEmpty())))return;
    if(admin()&&diagnosticPlayer_.isEmpty()){setBanner(inboxState_,QStringLiteral("先选择玩家，查看对应的投递结果。"));return;}
    if(!more)++inboxEpoch_;const auto epoch=inboxEpoch_;inboxBusy_=true;inboxMore_->setEnabled(false);inboxRefresh_->setEnabled(false);
    QJsonObject data{{"limit",30},{"query",inboxSearch_->text()}};if(more)data.insert("before_id",inboxCursor_);if(admin())data.insert("player_id",diagnosticPlayer_);
    if(!quiet)setBanner(inboxState_,QStringLiteral("正在加载消息…"));
    send(admin()?"list_inbox":"list_my_inbox",data,[this,epoch,more](const QJsonObject& response){
        if(epoch!=inboxEpoch_)return;inboxBusy_=false;inboxRefresh_->setEnabled(true);
        if(!response.value("ok").toBool()){setBanner(inboxState_,failureMessage(response),true);inboxMore_->setEnabled(!inboxCursor_.isEmpty());return;}
        const auto data=response.value("data").toObject();QListWidgetItem* selected=nullptr;
        {QSignalBlocker block(messages_);if(!more)messages_->clear();for(const auto& value:data.value("messages").toArray()){
            const auto message=value.toObject();auto* item=new QListWidgetItem(message.value("title").toString()+"\n"+message.value("body").toString().simplified().left(42)+"\n"+localDate(message.value("created_at_utc").toString()).mid(5),messages_);
            item->setData(Qt::UserRole,message.toVariantMap());item->setSizeHint(QSize(0,appearance_.compact?78:100));
        }
        for(int row=0;row<messages_->count();++row)if(messages_->item(row)->data(Qt::UserRole).toMap().value("id").toString()==currentMessage_)selected=messages_->item(row);
        if(!selected&&messages_->count())selected=messages_->item(0);if(selected)messages_->setCurrentItem(selected);}
        inboxCursor_=data.value("next_before_id").toString();inboxMore_->setEnabled(data.value("has_more").toBool());inboxCount_->setText(QStringLiteral("已载入 %1 条消息").arg(messages_->count()));
        setBanner(inboxState_,messages_->count()?QString():inboxSearch_->text().trimmed().isEmpty()?QStringLiteral("暂时没有消息，新的活动通知会出现在这里。"):QStringLiteral("没有匹配的消息，可调整搜索。"));
        if(selected){const auto message=QJsonObject::fromVariantMap(selected->data(Qt::UserRole).toMap());if(currentMessage_!=message.value("id").toString()||messageBody_->toPlainText().isEmpty())loadMessage(message);}
        else{++messageEpoch_;currentMessage_.clear();messageTitle_->setText(QStringLiteral("选择一条消息阅读"));messageDate_->clear();messageBody_->clear();sourceButton_->hide();}
    });
}
void FluentWindow::loadMessage(const QJsonObject& message){
    const QString id=message.value("id").toString();if(id.isEmpty()||!client_.isAuthenticated())return;currentMessage_=id;const auto epoch=++messageEpoch_;
    messageTitle_->setText(message.value("title").toString());messageDate_->setText(QStringLiteral("正在读取…"));messageBody_->clear();sourceButton_->hide();messageSource_.clear();
    send("get_message",{{"message_id",id}},[this,id,epoch](const QJsonObject& response){
        if(epoch!=messageEpoch_||id!=currentMessage_)return;if(!response.value("ok").toBool()){messageDate_->setText(failureMessage(response));return;}
        const auto data=response.value("data").toObject();messageTitle_->setText(data.value("title").toString());messageDate_->setText(QStringLiteral("收到时间 · ")+localDate(data.value("created_at_utc").toString()));messageBody_->setPlainText(data.value("body").toString());messageSource_=admin()?data.value("notice_id").toString():QString();sourceButton_->setVisible(admin()&&!messageSource_.isEmpty());
    });
}
void FluentWindow::showTask(const QString& id){
    if(!admin()||id.isEmpty())return;const bool opening=!detailOverlay_->isVisible();currentTask_=id;const auto epoch=++detailEpoch_;
    detailTitle_->setText(QStringLiteral("正在加载…"));detailMeta_->clear();detailBody_->clear();detailTargets_->clear();detailEvents_->clear();setBanner(detailState_,{});cancelButton_->setEnabled(false);
    detailOverlay_->setGeometry(surface_->rect());detailOverlay_->show();detailOverlay_->raise();const int width=qMin(420,surface_->width()-220);drawer_->setGeometry(surface_->width()-width,0,width,surface_->height());
    if(drawerAnimation_){drawerAnimation_->stop();drawerAnimation_->deleteLater();}
    if(opening&&animate()){auto* animation=new QPropertyAnimation(drawer_,"pos",this);drawerAnimation_=animation;animation->setDuration(180);animation->setStartValue(QPoint(surface_->width(),0));animation->setEndValue(QPoint(surface_->width()-width,0));animation->setEasingCurve(QEasingCurve::OutCubic);connect(animation,&QPropertyAnimation::finished,animation,&QObject::deleteLater);animation->start();}
    send("get_notice",{{"notice_id",id}},[this,id,epoch](const QJsonObject& response){if(epoch!=detailEpoch_||id!=currentTask_)return;if(response.value("ok").toBool())fillTask(response.value("data").toObject());else{detailTitle_->setText(QStringLiteral("详情加载失败"));setBanner(detailState_,failureMessage(response),true);}});
}
void FluentWindow::fillTask(const QJsonObject& data){
    detailTitle_->setText(data.value("title").toString());detailMeta_->setText(statusText(data.value("status").toString())+" · #"+data.value("id").toString()+"\n"+QStringLiteral("发送时间 · ")+localDate(data.value("execute_at_utc").toString())+"\n"+QStringLiteral("已尝试 %1 次").arg(data.value("attempts").toInt()));detailBody_->setPlainText(data.value("body").toString());
    QStringList targets;for(const auto& value:data.value("players").toArray()){const auto player=value.toObject();targets<<player.value("display_name").toString()+" · "+player.value("id").toString();}detailTargets_->setText(targets.join('\n'));
    const QMap<QString,QString> names={{"created",QStringLiteral("通知已创建")},{"claimed",QStringLiteral("开始发送")},{"delivered",QStringLiteral("完成投递")},{"succeeded",QStringLiteral("发送成功")},{"canceled",QStringLiteral("已取消")},{"lease_recovered",QStringLiteral("恢复执行")},{"lease_expired",QStringLiteral("执行已恢复，等待再次发送")},{"failed",QStringLiteral("发送失败")},{"retry",QStringLiteral("等待重试")}};
    QStringList events;for(const auto& value:data.value("events").toArray()){const auto event=value.toObject();events<<localDate(event.value("created_at_utc").toString())+"  "+names.value(event.value("event_type").toString(),event.value("event_type").toString());}detailEvents_->setText(events.isEmpty()?QStringLiteral("暂无执行记录"):events.join("\n\n"));
    cancelButton_->setProperty("noticeStatus",data.value("status").toString());cancelButton_->setEnabled(data.value("status")=="scheduled");
    setBanner(detailState_,data.value("last_error").toString(),!data.value("last_error").toString().isEmpty());
}
void FluentWindow::closeDrawer(){
    ++detailEpoch_;currentTask_.clear();if(!detailOverlay_->isVisible())return;
    if(drawerAnimation_){drawerAnimation_->stop();drawerAnimation_->deleteLater();}
    if(!animate()){detailOverlay_->hide();return;}
    auto* animation=new QPropertyAnimation(drawer_,"pos",this);drawerAnimation_=animation;animation->setDuration(140);animation->setStartValue(drawer_->pos());animation->setEndValue(QPoint(surface_->width(),0));
    connect(animation,&QPropertyAnimation::finished,this,[this,animation]{if(drawerAnimation_==animation)detailOverlay_->hide();animation->deleteLater();});animation->start();
}
void FluentWindow::cancelTask(){
    if(!admin()||currentTask_.isEmpty()||cancelButton_->property("noticeStatus")!="scheduled")return;const QString id=currentTask_;
    if(!confirm(this,QStringLiteral("取消待发送通知"),QStringLiteral("确认取消这条通知？已开始发送的任务将由服务端判断是否还能取消。"),"cancelConfirm"))return;
    cancelButton_->setEnabled(false);setBanner(detailState_,QStringLiteral("正在取消…"));
    send("cancel_notice",{{"notice_id",id}},[this,id](const QJsonObject& response){
        const bool ok=response.value("ok").toBool();
        if(currentTask_==id){
            if(ok)fillTask(response.value("data").toObject());else cancelButton_->setEnabled(cancelButton_->property("noticeStatus")=="scheduled");
            setBanner(detailState_,ok?QStringLiteral("通知已取消。"):failureMessage(response),!ok);
            const auto epoch=detailEpoch_;send("get_notice",{{"notice_id",id}},[this,id,epoch](const QJsonObject& result){if(id==currentTask_&&epoch==detailEpoch_&&result.value("ok").toBool())fillTask(result.value("data").toObject());});
        }
        if(ok){notify(QStringLiteral("通知已取消。"));loadStats();loadTasks(false,true);}
    });
}
void FluentWindow::updatePreview(){
    if(!previewTitle_)return;const int characters=title_->text().toUcs4().size(),bytes=body_->toPlainText().toUtf8().size();titleCount_->setText(QString::number(characters)+" / 120");bodyCount_->setText(QString::number(bytes)+QStringLiteral(" / 4096 字节"));titleCount_->setProperty("severity",characters>120?"error":"muted");bodyCount_->setProperty("severity",bytes>4096?"error":"muted");
    for(auto* count:{titleCount_,bodyCount_}){count->style()->unpolish(count);count->style()->polish(count);count->update();}
    previewTitle_->setText(title_->text().isEmpty()?QStringLiteral("通知标题"):title_->text());previewBody_->setText(body_->toPlainText().isEmpty()?QStringLiteral("填写正文后，在这里预览玩家收到的内容。"):body_->toPlainText().left(500));previewTime_->setText(immediate_->isChecked()?QStringLiteral("立即发送"):QStringLiteral("定时发送\n")+executeAt_->dateTime().toString("yyyy/MM/dd HH:mm"));previewTargets_->setText(QStringLiteral("已选择 %1 位玩家").arg(selectedPlayers_.size()));targetCount_->setText(QStringLiteral("已选 %1 位").arg(selectedPlayers_.size()));
}
void FluentWindow::renderTargets(){
    auto* layout=qobject_cast<QGridLayout*>(targets_->layout());while(auto* item=layout->takeAt(0)){delete item->widget();delete item;}
    int index=0;for(auto it=selectedPlayers_.begin();it!=selectedPlayers_.end();++it){auto* chip=new ElaPushButton(it.value().left(12)+QStringLiteral("  ×"));chip->setObjectName("target_"+it.key());chip->setBorderRadius(7);chip->setFixedHeight(30);chip->setToolTip(it.value()+" · "+it.key());const QString id=it.key();connect(chip,&QPushButton::clicked,this,[this,id]{if(createBusy_)return;selectedPlayers_.remove(id);renderTargets();updatePreview();});layout->addWidget(chip,index/3,index%3);++index;}updatePreview();
}
void FluentWindow::clearDraft(){
    selectedPlayers_.clear();submittedData_={};submittedFingerprint_.clear();draftRequestId_=freshId();recovery_.reset();title_->clear();body_->clear();scheduled_->setChecked(true);executeAt_->setDateTime(QDateTime::currentDateTime().addSecs(300));pageMap_["create"]->setEnabled(true);createButton_->setText(QStringLiteral("创建通知"));setBanner(createState_,{});renderTargets();updatePreview();
}
void FluentWindow::createNotice(){
    if(!admin()||!client_.isAuthenticated()||createBusy_)return;
    const QString title=title_->text().trimmed(),body=body_->toPlainText();
    if(title.isEmpty()||body.trimmed().isEmpty()||title.toUcs4().size()>120||body.toUtf8().size()>4096||selectedPlayers_.isEmpty()||selectedPlayers_.size()>100){setBanner(createState_,QStringLiteral("请填写标题和正文，检查字数，并选择 1—100 位玩家。"),true);return;}
    if(!immediate_->isChecked()&&executeAt_->dateTime().toUTC()>QDateTime::currentDateTimeUtc().addDays(30)){setBanner(createState_,QStringLiteral("发送时间不能超过未来 30 天。"),true);return;}
    QJsonArray players;for(auto it=selectedPlayers_.begin();it!=selectedPlayers_.end();++it)players.append(it.key());
    QJsonObject data{{"title",title},{"body",body},{"player_ids",players},{"execute_at",immediate_->isChecked()?QString("immediate"):executeAt_->dateTime().toUTC().toString(Qt::ISODateWithMs)}};
    const QString fingerprint=QString::fromLatin1(QCryptographicHash::hash(QJsonDocument(data).toJson(QJsonDocument::Compact),QCryptographicHash::Sha256).toHex());
    if(fingerprint==submittedFingerprint_)data=submittedData_;
    else{
        if(recovery_&&!submittedFingerprint_.isEmpty()&&!confirm(this,QStringLiteral("创建另一条通知"),QStringLiteral("上次提交结果尚未确认。改变内容会创建另一条通知，是否继续？"),"newAttemptConfirm"))return;
        draftRequestId_=freshId();if(immediate_->isChecked())data.insert("execute_at",QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs));submittedFingerprint_=fingerprint;submittedData_=data;
    }
    recovery_=Recovery{profile_.value("id").toString(),draftRequestId_,fingerprint,data,selectedPlayers_,immediate_->isChecked()};createBusy_=true;pageMap_["create"]->setEnabled(false);createButton_->setText(QStringLiteral("正在创建…"));setBanner(createState_,QStringLiteral("正在提交通知…"));
    send("create_notice",data,[this](const QJsonObject& response){
        createBusy_=false;pageMap_["create"]->setEnabled(true);createButton_->setText(QStringLiteral("创建通知"));executeAt_->setEnabled(!immediate_->isChecked());
        if(!response.value("ok").toBool()){const QString code=response.value("code").toString();if(code!="CLIENT_TIMEOUT"&&code!="CLIENT_SEND_FAILED")recovery_.reset();setBanner(createState_,failureMessage(response),true);return;}
        const auto notice=response.value("data").toObject();const bool reveal=route_=="create";clearDraft();notify(QStringLiteral("通知已创建，发送进度以服务结果为准。"));loadStats();if(reveal){navigate("tasks");showTask(notice.value("id").toString());}else loadTasks(false,true);
    },draftRequestId_);
}
void FluentWindow::updateProfile(){
    if(profile_.isEmpty())return;const QString display=profile_.value("display_name").toString();identity_->setText(display+"\n"+roleText(profile_)+(admin()?QStringLiteral("桌面"):QStringLiteral(" · ")+profile_.value("player_id").toString()));
    sidebarStatus_->setText(QStringLiteral("已登录 · ")+profile_.value("username").toString());welcome_->setText(admin()?QStringLiteral("投递结果按目标玩家查询"):QStringLiteral("你好，")+display+QStringLiteral("\n这里是你的活动通知。"));
    profileInfo_->setText(QStringLiteral("显示名称：%1\n\n应用账号：%2\n\n当前角色：%3\n\n账号编号：%4\n\n绑定玩家：%5").arg(display,profile_.value("username").toString(),roleText(profile_),profile_.value("id").toString(),admin()?QStringLiteral("管理员无需绑定玩家"):profile_.value("player_id").toString()));
}
void FluentWindow::setBanner(QLabel* label,const QString& value,bool error){label->setText(value);label->setProperty("severity",error?"error":"muted");label->style()->unpolish(label);label->style()->polish(label);label->setVisible(!value.isEmpty());}
void FluentWindow::notify(const QString& value,bool error){
    const auto epoch=++toastEpoch_;setBanner(footer_,value,error);
    QTimer::singleShot(error?3500:2600,this,[this,epoch]{if(epoch!=toastEpoch_)return;setBanner(footer_,healthButton_->text().mid(2));});
}
void FluentWindow::updateConnection(const QString& value,bool available){healthButton_->setText(QStringLiteral("● ")+value);loginStatus_->setText(value);footer_->setText(value);healthButton_->setProperty("available",available);}
QString FluentWindow::failureMessage(const QJsonObject& r)const{
    const QString code=r.value("code").toString();
    const QMap<QString,QString> messages={{"AUTH_FAILED",QStringLiteral("账号或密码不正确，或账号暂不可用。")},{"ROLE_MISMATCH",QStringLiteral("账号与登录入口不匹配，请选择对应角色后重试。")},{"AUTH_RATE_LIMITED",QStringLiteral("登录尝试较多，请稍后再试。")},{"DATABASE_ERROR",QStringLiteral("消息服务暂时无法读取数据，请稍后刷新或查看服务状态。")},{"SERVER_BUSY",QStringLiteral("服务正在处理较多请求，请稍后重试。")},{"CLIENT_TIMEOUT",QStringLiteral("等待结果超时。创建通知可保留原内容重试，避免重复提交。")},{"CLIENT_SEND_FAILED",QStringLiteral("连接暂时不可用，请重连后再试。")},{"UNKNOWN_PLAYER",QStringLiteral("所选玩家已不存在，请重新选择玩家。")},{"REQUEST_CONFLICT",QStringLiteral("这次提交与已保存内容不同，请重新创建一条通知。")},{"NOT_FOUND",QStringLiteral("内容不存在或不可访问，请刷新列表。")},{"ALREADY_EXECUTING",QStringLiteral("通知已开始发送，无法取消。")},{"NOT_CANCELABLE",QStringLiteral("通知当前状态不允许取消，请刷新查看结果。")},{"FORBIDDEN",QStringLiteral("当前账号没有执行此操作的权限。")},{"INVALID_INPUT",QStringLiteral("输入不符合要求，请检查内容、时间、搜索长度和所选玩家。")}};
    const QMap<QString,QString> accountMessages={{"ACCOUNT_EXISTS",QStringLiteral("这个账号名已被使用，请换一个账号名。")},{"USERNAME_RESERVED",QStringLiteral("admin 是默认管理员账号，请为玩家选择其他用户名。")},{"OLD_PASSWORD_INCORRECT",QStringLiteral("原密码不正确，请重新输入。")},{"PASSWORD_UNCHANGED",QStringLiteral("新密码需要与原密码不同。")},{"USERNAME_UNCHANGED",QStringLiteral("新账号需要与当前账号不同。")},{"ACCOUNT_RATE_LIMITED",QStringLiteral("账号操作较多，请一分钟后重试。")}};
    if(accountMessages.contains(code))return accountMessages.value(code);
    return messages.value(code,QStringLiteral("操作暂时未完成，请稍后重试。"));
}
bool FluentWindow::eventFilter(QObject* watched,QEvent* event){if(watched==detailOverlay_&&event->type()==QEvent::MouseButtonPress){closeDrawer();return true;}return ElaWidget::eventFilter(watched,event);}
void FluentWindow::resizeEvent(QResizeEvent* event){ElaWidget::resizeEvent(event);if(detailOverlay_&&detailOverlay_->isVisible()){if(drawerAnimation_){drawerAnimation_->stop();drawerAnimation_->deleteLater();}detailOverlay_->setGeometry(surface_->rect());const int width=qMin(420,surface_->width()-220);drawer_->setGeometry(surface_->width()-width,0,width,surface_->height());}}
void FluentWindow::enableManagedRuntime(std::function<void()> reconnect,std::function<void()> close){managedReconnect_=std::move(reconnect);managedClose_=std::move(close);runtimePanel_->show();}
void FluentWindow::setLaunchStatus(const QString& value,bool error){setBanner(runtimeState_,value,error);setBanner(footer_,value,error);if(route_=="login"){setBanner(loginStatus_,value,error);setBanner(loginError_,error?value:QString{},error);}}
void FluentWindow::setRetryAvailable(bool available){retryConnection_->setVisible(available);}
void FluentWindow::closeEvent(QCloseEvent* event){store_.settings().setValue("window/geometry",saveGeometry());store_.settings().sync();if(managedClose_){event->ignore();managedClose_();return;}ElaWidget::closeEvent(event);}
} // namespace gamenotify::desktop
