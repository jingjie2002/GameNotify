#include "desktop/fluent_window.h"
#include <QApplication>
#include <QLineEdit>
#include <QPushButton>
#include <QDialog>
#include <QLabel>
#include <QListWidget>
#include <QScreen>
#include <QTextEdit>
#include <QSignalBlocker>
#include <QVBoxLayout>
#include <memory>

namespace gamenotify::desktop {
namespace {
QLabel* label(const QString& text, const char* name = "") {
    auto* value = new QLabel(text); value->setObjectName(name); value->setTextFormat(Qt::PlainText); value->setWordWrap(true); return value;
}
QPushButton* action(const QString& text, const char* name) {
    auto* value = new QPushButton(text); value->setObjectName(name); value->setFixedHeight(36); return value;
}

struct PlayerSelection {
    QMap<QString, QString> selected;
    QString cursor;
    quint64 request = 0;
    bool loading = false;
};
}

void FluentWindow::choosePlayers(bool single) {
    if (!admin()) return;
    if (playerDialog_) {
        playerDialog_->raise();
        playerDialog_->activateWindow();
        return;
    }

    auto* dialog = new QDialog(this);
    playerDialog_ = dialog;
    const QPointer<QDialog> picker(dialog);
    const QPointer<QWidget> returnFocus(QApplication::focusWidget());
    dialog->setObjectName("playerPicker");
    dialog->setWindowTitle(single ? QStringLiteral("选择诊断玩家") : QStringLiteral("选择接收玩家"));
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    const auto workArea = screen()->availableGeometry().adjusted(8, 8, -8, -8).size();
    dialog->setMinimumSize(QSize(420, 440).boundedTo(workArea));
    dialog->resize(QSize(520, 560).boundedTo(workArea));

    auto* root = new QVBoxLayout(dialog);
    root->setContentsMargins(24, 24, 24, 24);
    root->setSpacing(12);
    if (!single) root->addWidget(label(QStringLiteral("最多选择 100 位接收玩家")));
    auto* search = new QLineEdit(dialog);
    search->setObjectName("playerSearch");
    search->setPlaceholderText(QStringLiteral("搜索玩家名称或编号"));
    search->setAccessibleName(search->placeholderText());
    search->setFixedHeight(36);
    root->addWidget(search);

    auto* list = new QListWidget;
    list->setObjectName("playerList");
    list->setAccessibleName(single ? QStringLiteral("诊断玩家列表") : QStringLiteral("可选接收玩家"));
    list->setSelectionMode(QAbstractItemView::SingleSelection);
    root->addWidget(list, 1);

    auto* status = label({}, "playerPickerState");
    root->addWidget(status);
    auto* selection = label({}, "playerSelectionCount");
    root->addWidget(selection);
    auto* more = action(QStringLiteral("加载更多玩家"), "playerMore");
    more->setEnabled(false);
    root->addWidget(more);

    auto* cancel = action(QStringLiteral("返回"), "cancelPlayers");
    auto* apply = action(QStringLiteral("确认选择"), "applyPlayers");
    auto* controls = new QHBoxLayout;
    controls->addStretch();
    controls->addWidget(cancel);
    controls->addWidget(apply);

    const auto state = std::make_shared<PlayerSelection>();
    if (!single) state->selected = selectedPlayers_;
    const auto updateSelection = [state, selection, apply, single] {
        selection->setText(QStringLiteral("已选择 %1 位玩家").arg(state->selected.size()));
        apply->setEnabled(!single || state->selected.size() == 1);
    };
    const auto load = [this, picker, single, search, list, status, more, state](bool next) {
        if (!picker || playerDialog_ != picker || !admin()) return;
        if (next && (state->loading || state->cursor.isEmpty())) return;
        const auto request = ++state->request;
        state->loading = true;
        more->setEnabled(false);
        setBanner(status, QStringLiteral("正在加载玩家…"));
        QJsonObject data{{"limit", 50}, {"query", search->text()}};
        if (next) data.insert("before_id", state->cursor);

        send("list_players", data, [this, picker, single, list, status, more, state, request, next](const QJsonObject& response) {
            if (!picker || playerDialog_ != picker || request != state->request) return;
            state->loading = false;
            if (!response.value("ok").toBool()) {
                setBanner(status, failureMessage(response), true);
                more->setEnabled(!state->cursor.isEmpty());
                return;
            }
            const auto result = response.value("data").toObject();
            const QSignalBlocker blocked(list);
            for (const auto& value : result.value("players").toArray()) {
                const auto player = value.toObject();
                const auto id = player.value("id").toString();
                const auto name = player.value("display_name").toString();
                auto* item = new QListWidgetItem(name + "\n#" + id, list);
                item->setData(Qt::UserRole, id);
                item->setData(Qt::UserRole + 1, name);
                item->setSizeHint(QSize(0, 50));
                if (!single) {
                    item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
                    item->setCheckState(state->selected.contains(id) ? Qt::Checked : Qt::Unchecked);
                }
            }
            if (single && !next) list->setCurrentRow(-1);
            state->cursor = result.value("next_before_id").toString();
            more->setEnabled(!state->cursor.isEmpty());
            setBanner(status, list->count() ? QStringLiteral("已显示 %1 位玩家").arg(list->count())
                                            : QStringLiteral("没有匹配的玩家，请调整搜索。"));
        });
    };

    if (single) {
        connect(list, &QListWidget::currentItemChanged, dialog, [state, updateSelection](QListWidgetItem* item) {
            state->selected.clear();
            if (item) state->selected.insert(item->data(Qt::UserRole).toString(), item->data(Qt::UserRole + 1).toString());
            updateSelection();
        });
    } else {
        connect(list, &QListWidget::itemChanged, dialog, [this, list, state, status, updateSelection](QListWidgetItem* item) {
            const auto id = item->data(Qt::UserRole).toString();
            if (item->checkState() == Qt::Checked) {
                if (!state->selected.contains(id) && state->selected.size() >= 100) {
                    const QSignalBlocker blocked(list);
                    item->setCheckState(Qt::Unchecked);
                    setBanner(status, QStringLiteral("最多选择 100 位玩家，请先取消其他选择。"), true);
                    return;
                }
                state->selected.insert(id, item->data(Qt::UserRole + 1).toString());
            } else {
                state->selected.remove(id);
            }
            updateSelection();
        });
        auto* bulkActions = new QHBoxLayout;
        auto* visible = action(QStringLiteral("选择当前页"), "selectVisiblePlayers");
        auto* clear = action(QStringLiteral("清空选择"), "clearPlayers");
        bulkActions->addWidget(visible);
        bulkActions->addWidget(clear);
        root->addLayout(bulkActions);
        connect(visible, &QPushButton::clicked, dialog, [list] {
            for (int row = 0; row < list->count(); ++row) list->item(row)->setCheckState(Qt::Checked);
        });
        connect(clear, &QPushButton::clicked, dialog, [list, state, updateSelection] {
            state->selected.clear();
            const QSignalBlocker blocked(list);
            for (int row = 0; row < list->count(); ++row) list->item(row)->setCheckState(Qt::Unchecked);
            updateSelection();
        });
    }
    root->addLayout(controls);

    auto* timer = new QTimer(dialog);
    timer->setSingleShot(true);
    timer->setInterval(280);
    connect(search, &QLineEdit::textChanged, dialog, [this, timer, list, status, more, state] {
        ++state->request;
        state->cursor.clear();
        more->setEnabled(false);
        list->clear();
        setBanner(status, QStringLiteral("正在加载玩家…"));
        timer->start();
    });
    connect(timer, &QTimer::timeout, dialog, [load] { load(false); });
    connect(more, &QPushButton::clicked, dialog, [load] { load(true); });
    connect(cancel, &QPushButton::clicked, dialog, &QDialog::reject);
    connect(apply, &QPushButton::clicked, dialog, &QDialog::accept);
    connect(dialog, &QDialog::finished, this, [this, picker, returnFocus, state, single](int result) {
        if (playerDialog_ != picker) return;
        playerDialog_.clear();
        if (!admin()) return;
        if (returnFocus && returnFocus->isVisible()) returnFocus->setFocus(Qt::OtherFocusReason);
        if (result != QDialog::Accepted) return;
        if (!single) {
            selectedPlayers_ = std::move(state->selected);
            renderTargets();
            return;
        }
        if (state->selected.isEmpty()) return;
        diagnosticPlayer_ = state->selected.firstKey();
        diagnosticName_->setText(state->selected.first() + " · #" + diagnosticPlayer_);
        {
            const QSignalBlocker blocked(messages_);
            messages_->clear();
        }
        inboxCursor_.clear();
        inboxMore_->setEnabled(false);
        clearMessageSelection();
        loadInbox();
    });
    updateSelection();
    dialog->open();
    search->setFocus(Qt::OtherFocusReason);
    load(false);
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
    const bool checkingDiagnostics = admin() && route_ == "inbox";
    if ((!healthText_ && !checkingDiagnostics) || healthBusy_) return;
    if (!client_.isAuthenticated()) {
        setBanner(healthText_, verifiedServer_ ? QStringLiteral("通知服务已连接，可以登录。")
                                               : QStringLiteral("通知服务尚未连接，请在登录页重连。"));
        return;
    }
    healthBusy_ = true;
    const auto options = admin() ? QJsonObject{{"include_backlog", true}} : QJsonObject{};
    send("health", options, [this](const QJsonObject& response) {
        healthBusy_ = false;
        const auto checked = QTime::currentTime().toString("HH:mm:ss");
        if (!response.value("ok").toBool()) {
            const auto failure = failureMessage(response);
            if (healthText_) setBanner(healthText_, failure, true);
            if (admin()) {
                diagnosticsService_->setText(QStringLiteral("检查失败"));
                diagnosticsDatabase_->setText(QStringLiteral("未确认"));
                diagnosticsMode_->setText(QStringLiteral("未确认"));
                diagnosticsPending_->setText(QStringLiteral("—"));
                setBanner(diagnosticsChecked_, failure, true);
            }
            updateConnection(QStringLiteral("服务暂不可用"), false);
            return;
        }
        const auto data = response.value("data").toObject();
        if (admin()) {
            const auto scheduler = data.value("scheduler").toObject();
            const auto mode = scheduler.value("mode").toString();
            const auto indexState = scheduler.value("redis_index").toString();
            QString modeText = QStringLiteral("未报告");
            if (scheduler.value("database_error").toInt() > 0) modeText = QStringLiteral("调度暂停 · 数据库错误");
            else if (indexState == "rebuilding") modeText = QStringLiteral("Redis 重建 · MySQL 接管");
            else if (mode == "redis") modeText = QStringLiteral("Redis 加速");
            else if (mode == "mysql_fallback") modeText = QStringLiteral("MySQL 接管 · Redis 暂不可用");
            else if (mode == "mysql") modeText = QStringLiteral("MySQL 调度");
            else if (mode == "starting") modeText = QStringLiteral("正在启动");
            const auto service = data.value("server_available").toBool() ? QStringLiteral("已连接") : QStringLiteral("暂不可用");
            const auto database = data.value("database_available").toBool() ? QStringLiteral("可用") : QStringLiteral("暂不可用");
            diagnosticsService_->setText(service);
            diagnosticsDatabase_->setText(database);
            diagnosticsMode_->setText(modeText);
            const auto backlog = data.value("due_backlog").toObject();
            const auto pending = backlog.value("pending").toString(QStringLiteral("—"));
            diagnosticsPending_->setText(pending);
            const auto rebuild = scheduler.value("redis_rebuild").toObject();
            const auto lastDelivery = scheduler.value("last_delivery_at_utc").toString();
            QStringList details{QStringLiteral("最近检查 %1").arg(checked)};
            if (pending.toULongLong() > 0) {
                details.append(QStringLiteral("最久等待 %1 秒").arg(backlog.value("oldest_seconds").toString()));
            }
            if (!lastDelivery.isEmpty()) details.append(QStringLiteral("上次自动投递 %1").arg(localDate(lastDelivery)));
            if (!rebuild.isEmpty()) {
                details.append(QStringLiteral("Redis 已扫至任务 #%1，本轮上界 #%2")
                    .arg(rebuild.value("last_id").toString(), rebuild.value("through_id").toString()));
            }
            const auto switched = scheduler.value("transition_at_utc").toString();
            if (!switched.isEmpty()) details.append(QStringLiteral("上次调度切换 %1").arg(localDate(switched)));
            setBanner(diagnosticsChecked_, details.join(QStringLiteral(" · ")));
            if (healthText_) {
                const auto summary = QStringLiteral("通知服务：%1\n数据库：%2\n调度：%3\n到期未完成：%4\n%5")
                    .arg(service, database, modeText, pending, details.join(QStringLiteral("\n")));
                const auto counters = QStringLiteral("\n\n自动调度次数：%1\n启动后自动投递：%2\nMySQL 查询：%3\nRedis 指令：%4\nRedis 补建：%5 页\nMySQL 接管：%6 次")
                    .arg(scheduler.value("ticks").toString(), scheduler.value("delivered").toString(), scheduler.value("mysql_statements").toString(),
                         scheduler.value("redis_commands").toString(), scheduler.value("sync_pages").toString(),
                         scheduler.value("fallback_ticks").toString());
                setBanner(healthText_, summary + counters);
            }
        } else if (healthText_) {
            setBanner(healthText_, QStringLiteral("连接：已连接\n身份：玩家\n当前账号：%1\n我的消息服务：%2")
                .arg(account().value("display_name").toString(), data.value("messages_available").toBool()
                    ? QStringLiteral("可用") : QStringLiteral("暂不可用")));
        }
        updateConnection(QStringLiteral("服务运行中"), true);
    });
}
} // namespace gamenotify::desktop
