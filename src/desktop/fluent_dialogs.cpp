#include "desktop/fluent_window.h"
#include <ElaLineEdit.h>
#include <ElaPushButton.h>
#include <QDialog>
#include <QLabel>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QSignalBlocker>
#include <QVBoxLayout>
#include <memory>

namespace gamenotify::desktop {
namespace {
QLabel* label(const QString& text, const char* name = "") {
    auto* value = new QLabel(text); value->setObjectName(name); value->setTextFormat(Qt::PlainText); value->setWordWrap(true); return value;
}
ElaPushButton* action(const QString& text, const char* name) {
    auto* value = new ElaPushButton(text); value->setObjectName(name); value->setFixedHeight(36); value->setBorderRadius(8); return value;
}
}
void FluentWindow::choosePlayers(bool single) {
    if (!admin() || !client_.isAuthenticated()) return;
    if (playerDialog_) { playerDialog_->raise(); playerDialog_->activateWindow(); return; }
    auto* dialog = new QDialog(this); playerDialog_ = dialog;
    dialog->setObjectName("playerPicker"); dialog->setWindowTitle(single ? QStringLiteral("选择诊断玩家") : QStringLiteral("选择接收玩家"));
    dialog->setAttribute(Qt::WA_DeleteOnClose); dialog->resize(520,560); dialog->setMinimumSize(420,440);
    QPointer<QDialog> alive(dialog); const QString owner = profile_.value("id").toString();
    auto* root = new QVBoxLayout(dialog); root->setContentsMargins(24,24,24,24); root->setSpacing(12);
    root->addWidget(label(single ? QStringLiteral("选择一个玩家查看投递结果") : QStringLiteral("选择接收玩家 · 最多 100 位")));
    auto* search = new ElaLineEdit(dialog); search->setObjectName("playerSearch"); search->setPlaceholderText(QStringLiteral("搜索玩家名称或编号")); search->setFixedHeight(38); root->addWidget(search);
    auto* list = new QListWidget; list->setObjectName("playerList"); list->setSelectionMode(QAbstractItemView::SingleSelection); root->addWidget(list,1);
    auto* status = label({},"playerPickerState"); root->addWidget(status);
    auto* selection = label({},"playerSelectionCount"); root->addWidget(selection);
    auto* more = action(QStringLiteral("加载更多玩家"),"playerMore"); more->setEnabled(false); root->addWidget(more);
    auto* tools = new QHBoxLayout;
    auto* visible = action(QStringLiteral("选择当前页"),"selectVisiblePlayers"); auto* clear = action(QStringLiteral("清空选择"),"clearPlayers");
    tools->addWidget(visible); tools->addWidget(clear); visible->setVisible(!single); clear->setVisible(!single); root->addLayout(tools);
    auto* controls = new QHBoxLayout; controls->addStretch(); auto* cancel = action(QStringLiteral("返回"),"cancelPlayers"); auto* apply = action(QStringLiteral("确认选择"),"applyPlayers"); controls->addWidget(cancel); controls->addWidget(apply); root->addLayout(controls);
    auto pending = std::make_shared<QMap<QString,QString>>(single ? QMap<QString,QString>{} : selectedPlayers_);
    auto cursor = std::make_shared<QString>(); auto busy = std::make_shared<bool>(false);
    auto update = [pending,selection,apply,single] { selection->setText(QStringLiteral("已选择 %1 位玩家").arg(pending->size())); apply->setEnabled(!single || pending->size()==1); };
    auto load = std::make_shared<std::function<void(bool)>>();
    *load = [this,alive,owner,single,search,list,status,more,pending,cursor,busy,update](bool next) {
        if (!alive || !admin() || owner!=profile_.value("id").toString() || (next && (*busy || cursor->isEmpty()))) return;
        if (!next) { ++playersEpoch_; cursor->clear(); }
        const auto epoch = playersEpoch_; *busy = true; more->setEnabled(false); setBanner(status,QStringLiteral("正在加载玩家…"));
        QJsonObject data{{"limit",50},{"query",search->text()}}; if(next)data.insert("before_id",*cursor);
        send("list_players",data,[this,alive,owner,single,list,status,more,pending,cursor,busy,update,epoch,next](const QJsonObject& response) {
            if(!alive || epoch!=playersEpoch_ || owner!=profile_.value("id").toString())return;
            *busy=false;
            if(!response.value("ok").toBool()){setBanner(status,failureMessage(response),true);more->setEnabled(!cursor->isEmpty());return;}
            const auto result=response.value("data").toObject();
            {QSignalBlocker block(list);if(!next)list->clear();for(const auto& value:result.value("players").toArray()){
                const auto player=value.toObject();const auto id=player.value("id").toString(),name=player.value("display_name").toString();
                auto* item=new QListWidgetItem(name+"\n#"+id,list);item->setData(Qt::UserRole,id);item->setData(Qt::UserRole+1,name);item->setSizeHint(QSize(0,58));
                if(!single){item->setFlags(item->flags()|Qt::ItemIsUserCheckable);item->setCheckState(pending->contains(id)?Qt::Checked:Qt::Unchecked);}
            }}
            if(single){pending->clear();list->setCurrentRow(-1);}
            *cursor=result.value("next_before_id").toString();more->setEnabled(result.value("has_more").toBool());
            setBanner(status,list->count()?QStringLiteral("已显示 %1 位玩家").arg(list->count()):QStringLiteral("没有匹配的玩家，请调整搜索。"));update();
        });
    };
    connect(list,&QListWidget::itemChanged,dialog,[this,list,pending,status,update](QListWidgetItem* item){
        const auto id=item->data(Qt::UserRole).toString();
        if(item->checkState()==Qt::Checked){if(!pending->contains(id)&&pending->size()>=100){QSignalBlocker block(list);item->setCheckState(Qt::Unchecked);setBanner(status,QStringLiteral("最多选择 100 位玩家，请先取消其他选择。"),true);return;}pending->insert(id,item->data(Qt::UserRole+1).toString());}
        else pending->remove(id);update();
    });
    if(single)connect(list,&QListWidget::currentItemChanged,dialog,[pending,update](QListWidgetItem* item,QListWidgetItem*){pending->clear();if(item)pending->insert(item->data(Qt::UserRole).toString(),item->data(Qt::UserRole+1).toString());update();});
    connect(visible,&QPushButton::clicked,dialog,[list]{for(int row=0;row<list->count();++row)list->item(row)->setCheckState(Qt::Checked);});
    connect(clear,&QPushButton::clicked,dialog,[list,pending,update]{pending->clear();{QSignalBlocker block(list);for(int row=0;row<list->count();++row)list->item(row)->setCheckState(Qt::Unchecked);}update();});
    auto* timer=new QTimer(dialog);timer->setSingleShot(true);timer->setInterval(280);
    connect(search,&QLineEdit::textChanged,timer,[timer]{timer->start();});connect(timer,&QTimer::timeout,dialog,[load]{(*load)(false);});
    connect(more,&QPushButton::clicked,dialog,[load]{(*load)(true);});connect(cancel,&QPushButton::clicked,dialog,&QDialog::reject);connect(apply,&QPushButton::clicked,dialog,&QDialog::accept);
    connect(dialog,&QDialog::finished,this,[this,alive,owner,single,pending](int result){
        ++playersEpoch_;if(playerDialog_==alive)playerDialog_=nullptr;
        if(result!=QDialog::Accepted || !admin() || owner!=profile_.value("id").toString())return;
        if(single&&!pending->isEmpty()){
            diagnosticPlayer_=pending->firstKey();diagnosticName_->setText(pending->first()+" · #"+diagnosticPlayer_);
            ++messageEpoch_;{QSignalBlocker block(messages_);messages_->clear();}inboxCursor_.clear();inboxMore_->setEnabled(false);
            currentMessage_.clear();messageSource_.clear();messageTitle_->setText(QStringLiteral("选择一条消息阅读"));messageDate_->clear();messageBody_->clear();sourceButton_->hide();loadInbox();
        }else if(!single){selectedPlayers_=*pending;renderTargets();}
    });
    update();dialog->open();(*load)(false);
}
void FluentWindow::showHealth() {
    if(healthDialog_){healthDialog_->raise();refreshHealth();return;}
    auto* dialog=new QDialog(this);healthDialog_=dialog;dialog->setObjectName("healthDialog");dialog->setWindowTitle(QStringLiteral("连接与运行状态"));dialog->setAttribute(Qt::WA_DeleteOnClose);dialog->resize(500,400);
    auto* root=new QVBoxLayout(dialog);root->setContentsMargins(24,24,24,24);root->setSpacing(16);
    root->addWidget(label(admin()?QStringLiteral("通知服务状态"):QStringLiteral("我的连接状态")));
    healthText_=label(QStringLiteral("正在检查…"),"healthText");healthText_->setTextInteractionFlags(Qt::TextSelectableByMouse);root->addWidget(healthText_,1);
    auto* row=new QHBoxLayout;auto* refresh=action(QStringLiteral("刷新状态"),"healthRefresh");row->addWidget(refresh);connect(refresh,&QPushButton::clicked,this,&FluentWindow::refreshHealth);
    if(admin()){
        auto* run=action(QStringLiteral("执行到期任务"),"healthRunDue");row->addWidget(run);QPointer<QDialog> alive(dialog);
        connect(run,&QPushButton::clicked,this,[this,alive,run]{
            if(!alive||!admin())return;run->setEnabled(false);
            send("run_due",{},[this,alive,run](const QJsonObject& response){if(!alive)return;run->setEnabled(true);if(!response.value("ok").toBool()){notify(failureMessage(response),true);return;}
                const auto data=response.value("data").toObject();notify(QStringLiteral("到期处理完成：领取 %1，成功 %2。").arg(data.value("claimed").toInt()).arg(data.value("succeeded").toInt()));refreshHealth();loadStats();if(route_=="tasks")loadTasks();
            });
        });
    }
    auto* close=action(QStringLiteral("关闭"),"healthClose");row->addWidget(close);connect(close,&QPushButton::clicked,dialog,&QDialog::accept);root->addLayout(row);
    QPointer<QDialog> alive(dialog);connect(dialog,&QDialog::finished,this,[this,alive]{if(healthDialog_==alive){healthDialog_=nullptr;healthText_=nullptr;}});
    dialog->open();refreshHealth();
}
void FluentWindow::refreshHealth() {
    if(!healthDialog_||!healthText_)return;
    if(!client_.isAuthenticated()) {healthText_->setText(verifiedServer_?QStringLiteral("通知服务已连接，可以登录。"):QStringLiteral("通知服务尚未连接，请在登录页重连。"));return;}
    const QPointer<QDialog> alive(healthDialog_);setBanner(healthText_,QStringLiteral("正在检查…"));
    send("health",{},[this,alive](const QJsonObject& response){
        if(!alive||alive!=healthDialog_||!healthText_)return;
        if(!response.value("ok").toBool()){setBanner(healthText_,failureMessage(response),true);updateConnection(QStringLiteral("服务暂不可用"),false);return;}
        const auto data=response.value("data").toObject();QString value;
        if(admin()){
            const auto scheduler=data.value("scheduler").toObject();const QString mode=scheduler.value("mode").toString();
            const QString modeText=mode=="redis"?QStringLiteral("Redis 加速运行"):mode=="mysql_fallback"?QStringLiteral("MySQL 接管 · Redis 暂不可用"):mode=="starting"?QStringLiteral("正在启动"):QStringLiteral("MySQL 调度运行");
            value=QStringLiteral("通知服务：%1\n数据库：%2\n调度：%3\n\n自动调度次数：%4\n成功投递通知：%5\nMySQL 查询：%6\nRedis 指令：%7\n回退次数：%8")
                .arg(data.value("server_available").toBool()?QStringLiteral("可用"):QStringLiteral("暂不可用"))
                .arg(data.value("database_available").toBool()?QStringLiteral("可用"):QStringLiteral("暂不可用"))
                .arg(modeText).arg(scheduler.value("ticks").toString()).arg(scheduler.value("delivered").toString()).arg(scheduler.value("mysql_statements").toString()).arg(scheduler.value("redis_commands").toString()).arg(scheduler.value("fallback_ticks").toString());
        }else value=QStringLiteral("连接：已连接\n身份：玩家\n当前账号：%1\n我的消息服务：%2").arg(profile_.value("display_name").toString()).arg(data.value("messages_available").toBool()?QStringLiteral("可用"):QStringLiteral("暂不可用"));
        setBanner(healthText_,value);updateConnection(QStringLiteral("服务运行中"),true);
    });
}
} // namespace gamenotify::desktop
