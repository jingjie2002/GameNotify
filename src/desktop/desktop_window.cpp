#include "desktop/desktop_window.h"

#include <QDateTimeEdit>
#include <QComboBox>
#include <QFormLayout>
#include <QHeaderView>
#include <QHostAddress>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QSpinBox>
#include <QTableWidget>
#include <QTabWidget>
#include <QUuid>
#include <QVBoxLayout>

#include <stdexcept>

namespace gamenotify::desktop {
namespace {

QString freshId() { return QUuid::createUuid().toString(QUuid::WithoutBraces); }

void put(QTableWidget* table, int row, int column, const QString& value) {
    table->setItem(row, column, new QTableWidgetItem(value));
}

QString pretty(const QJsonObject& value) {
    return QString::fromUtf8(QJsonDocument(value).toJson(QJsonDocument::Indented));
}

}  // namespace

DesktopWindow::DesktopWindow(QWidget* parent) : QWidget(parent), client_(this) {
    buildUi();
    clearPrivateData();
    connect(&client_, &client::NoticeClient::connected, this, [this] {
        setStatus(QStringLiteral("已连接，请登录应用账号"));
    });
    connect(&client_, &client::NoticeClient::response, this, &DesktopWindow::handleResponse);
    connect(&client_, &client::NoticeClient::sessionEnded, this, [this](const QString& reason) {
        clearPrivateData();
        setStatus(reason, true);
    });
    connect(&client_, &client::NoticeClient::authenticated, this, [this](const QJsonObject& account) {
        const bool admin = account.value("role").toString() == "admin";
        identity_->setText(account.value("display_name").toString() + (admin ? QStringLiteral(" · 管理员") : QStringLiteral(" · 玩家")));
        password_->clear();
        tabs_->setTabEnabled(0, admin);
        tabs_->setTabEnabled(1, true);
        tabs_->setCurrentIndex(admin ? 0 : 1);
        inbox_->setColumnHidden(1, !admin);
        playerId_->setReadOnly(!admin);
        if (!admin) playerId_->setText(account.value("player_id").toString());
        if (admin) requestNotices(false); else requestInbox(false);
    });
    connect(&client_, &client::NoticeClient::transportError, this, [this](const QString& error) {
                setStatus(QStringLiteral("连接／请求错误：") + error, true);
            });
}

DesktopWindow::~DesktopWindow() { QObject::disconnect(&client_, nullptr, this, nullptr); }

void DesktopWindow::buildUi() {
    setWindowTitle(QStringLiteral("GameNotify · 游戏活动通知"));
    resize(1040, 760);
    auto* root = new QVBoxLayout(this);
    auto* connection = new QHBoxLayout;
    connection->addWidget(new QLabel(QStringLiteral("服务端：127.0.0.1")));
    port_ = new QSpinBox;
    port_->setObjectName(QStringLiteral("serverPort"));
    port_->setRange(1, 65535);
    port_->setValue(45832);
    connection->addWidget(port_);
    auto* connectButton = new QPushButton(QStringLiteral("连接/重连"));
    connectButton->setObjectName(QStringLiteral("connectButton"));
    connection->addWidget(connectButton);
    connection->addStretch();
    root->addLayout(connection);
    status_ = new QLabel(QStringLiteral("尚未连接"));
    status_->setObjectName(QStringLiteral("statusLabel"));
    status_->setWordWrap(true);
    root->addWidget(status_);
    connect(connectButton, &QPushButton::clicked, this, [this] {
        connectToServer(static_cast<quint16>(port_->value()));
    });

    auto* loginRow = new QHBoxLayout;
    username_ = new QLineEdit;
    username_->setObjectName("accountUsername");
    username_->setPlaceholderText(QStringLiteral("应用账号"));
    password_ = new QLineEdit;
    password_->setObjectName("accountPassword");
    password_->setEchoMode(QLineEdit::Password);
    password_->setPlaceholderText(QStringLiteral("应用账号密码"));
    role_ = new QComboBox;
    role_->setObjectName("accountRole");
    role_->addItem(QStringLiteral("管理员"), "admin");
    role_->addItem(QStringLiteral("玩家"), "player");
    auto* loginButton = new QPushButton(QStringLiteral("登录"));
    loginButton->setObjectName("loginButton");
    auto* logoutButton = new QPushButton(QStringLiteral("退出登录"));
    logoutButton->setObjectName("logoutButton");
    identity_ = new QLabel(QStringLiteral("尚未登录"));
    identity_->setObjectName("accountIdentity");
    loginRow->addWidget(username_);
    loginRow->addWidget(password_);
    loginRow->addWidget(role_);
    loginRow->addWidget(loginButton);
    loginRow->addWidget(logoutButton);
    loginRow->addWidget(identity_);
    root->addLayout(loginRow);
    connect(loginButton, &QPushButton::clicked, this, [this] { login(username_->text(), password_->text(), role_->currentData().toString()); });
    connect(password_, &QLineEdit::returnPressed, loginButton, &QPushButton::click);
    connect(logoutButton, &QPushButton::clicked, this, [this] { client_.logout(); });
    auto* tabs = new QTabWidget;
    tabs_ = tabs;
    tabs->setObjectName(QStringLiteral("mainTabs"));
    root->addWidget(tabs, 1);
    auto* noticesPage = new QWidget;
    auto* noticesLayout = new QVBoxLayout(noticesPage);
    auto* createForm = new QFormLayout;
    requestId_ = new QLineEdit(freshId());
    requestId_->setObjectName(QStringLiteral("createRequestId"));
    auto* requestRow = new QHBoxLayout;
    requestRow->addWidget(requestId_);
    auto* freshButton = new QPushButton(QStringLiteral("新请求 ID"));
    freshButton->setObjectName(QStringLiteral("newRequestIdButton"));
    requestRow->addWidget(freshButton);
    createForm->addRow(QStringLiteral("请求 ID（重试时保持不变）"), requestRow);
    connect(freshButton, &QPushButton::clicked, this, [this] { requestId_->setText(freshId()); });
    title_ = new QLineEdit;
    title_->setObjectName(QStringLiteral("titleEdit"));
    createForm->addRow(QStringLiteral("标题"), title_);
    body_ = new QPlainTextEdit;
    body_->setObjectName(QStringLiteral("bodyEdit"));
    body_->setMaximumHeight(85);
    createForm->addRow(QStringLiteral("正文"), body_);
    executeAt_ = new QDateTimeEdit;
    executeAt_->setObjectName(QStringLiteral("executeAtEdit"));
    executeAt_->setDisplayFormat(QStringLiteral("yyyy-MM-dd HH:mm:ss"));
    executeAt_->setTimeSpec(Qt::UTC);
    executeAt_->setDateTime(QDateTime::currentDateTimeUtc().addSecs(300));
    executeAt_->setCalendarPopup(true);
    createForm->addRow(QStringLiteral("执行时间（UTC）"), executeAt_);
    players_ = new QLineEdit(QStringLiteral("1001, 1002"));
    players_->setObjectName(QStringLiteral("playersEdit"));
    createForm->addRow(QStringLiteral("玩家 ID（逗号分隔）"), players_);
    noticesLayout->addLayout(createForm);
    auto* actions = new QHBoxLayout;
    auto* createButton = new QPushButton(QStringLiteral("创建通知"));
    createButton->setObjectName(QStringLiteral("createButton"));
    actions->addWidget(createButton);
    auto* refreshButton = new QPushButton(QStringLiteral("刷新任务列表"));
    refreshButton->setObjectName(QStringLiteral("refreshNoticesButton"));
    actions->addWidget(refreshButton);
    auto* dueButton = new QPushButton(QStringLiteral("立即检查到期任务"));
    dueButton->setObjectName(QStringLiteral("runDueButton"));
    actions->addWidget(dueButton);
    actions->addStretch();
    noticesLayout->addLayout(actions);
    notices_ = new QTableWidget(0, 5);
    notices_->setObjectName(QStringLiteral("noticesTable"));
    notices_->setHorizontalHeaderLabels({QStringLiteral("ID"), QStringLiteral("标题"),
        QStringLiteral("状态"), QStringLiteral("执行时间 UTC"), QStringLiteral("目标数")});
    notices_->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    notices_->setSelectionBehavior(QAbstractItemView::SelectRows);
    notices_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    noticesLayout->addWidget(notices_, 1);
    noticesMore_ = new QPushButton(QStringLiteral("加载更早任务"));
    noticesMore_->setObjectName(QStringLiteral("moreNoticesButton"));
    noticesMore_->setEnabled(false);
    noticesLayout->addWidget(noticesMore_);
    auto* noticeLookup = new QHBoxLayout;
    noticeId_ = new QLineEdit;
    noticeId_->setObjectName(QStringLiteral("noticeIdEdit"));
    noticeId_->setPlaceholderText(QStringLiteral("任务 ID"));
    noticeLookup->addWidget(noticeId_);
    auto* getButton = new QPushButton(QStringLiteral("查询详情"));
    getButton->setObjectName(QStringLiteral("getNoticeButton"));
    noticeLookup->addWidget(getButton);
    auto* cancelButton = new QPushButton(QStringLiteral("取消选中任务"));
    cancelButton->setObjectName(QStringLiteral("cancelNoticeButton"));
    noticeLookup->addWidget(cancelButton);
    noticesLayout->addLayout(noticeLookup);
    detail_ = new QPlainTextEdit;
    detail_->setObjectName(QStringLiteral("noticeDetail"));
    detail_->setReadOnly(true);
    detail_->setMaximumHeight(130);
    noticesLayout->addWidget(detail_);
    tabs->addTab(noticesPage, QStringLiteral("通知任务"));

    auto* inboxPage = new QWidget;
    auto* inboxLayout = new QVBoxLayout(inboxPage);
    auto* inboxLookup = new QHBoxLayout;
    inboxLookup->addWidget(new QLabel(QStringLiteral("玩家 ID")));
    playerId_ = new QLineEdit(QStringLiteral("1001"));
    playerId_->setObjectName(QStringLiteral("inboxPlayerId"));
    inboxLookup->addWidget(playerId_);
    auto* inboxButton = new QPushButton(QStringLiteral("查询信箱"));
    inboxButton->setObjectName(QStringLiteral("loadInboxButton"));
    inboxLookup->addWidget(inboxButton);
    inboxLayout->addLayout(inboxLookup);
    inbox_ = new QTableWidget(0, 4);
    inbox_->setObjectName(QStringLiteral("inboxTable"));
    inbox_->setHorizontalHeaderLabels({QStringLiteral("信件 ID"), QStringLiteral("任务 ID"),
        QStringLiteral("标题"), QStringLiteral("收到时间 UTC")});
    inbox_->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    inbox_->setSelectionBehavior(QAbstractItemView::SelectRows);
    inbox_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    inboxLayout->addWidget(inbox_, 1);
    inboxMore_ = new QPushButton(QStringLiteral("加载更早信件"));
    inboxMore_->setObjectName(QStringLiteral("moreInboxButton"));
    inboxMore_->setEnabled(false);
    inboxLayout->addWidget(inboxMore_);
    messageBody_ = new QPlainTextEdit;
    messageBody_->setObjectName(QStringLiteral("messageBody"));
    messageBody_->setReadOnly(true);
    messageBody_->setMaximumHeight(120);
    inboxLayout->addWidget(messageBody_);
    tabs->addTab(inboxPage, QStringLiteral("玩家信箱"));

    connect(createButton, &QPushButton::clicked, this, [this] { createNotice(); });
    connect(refreshButton, &QPushButton::clicked, this, [this] { requestNotices(false); });
    connect(noticesMore_, &QPushButton::clicked, this, [this] { requestNotices(true); });
    connect(getButton, &QPushButton::clicked, this, [this] { requestNotice(QStringLiteral("get_notice")); });
    connect(cancelButton, &QPushButton::clicked, this, [this] { requestNotice(QStringLiteral("cancel_notice")); });
    connect(dueButton, &QPushButton::clicked, this, [this] {
        sendRequest(QStringLiteral("run_due"), {});
    });
    connect(notices_, &QTableWidget::cellClicked, this, [this](int row, int) {
        if (notices_->item(row, 0)) {
            noticeId_->setText(notices_->item(row, 0)->text());
            requestNotice(QStringLiteral("get_notice"));
        }
    });
    connect(inboxButton, &QPushButton::clicked, this, [this] { requestInbox(false); });
    connect(inboxMore_, &QPushButton::clicked, this, [this] { requestInbox(true); });
    connect(inbox_, &QTableWidget::cellClicked, this, [this](int row, int) {
        const auto* item = inbox_->item(row, 2);
        if (item) messageBody_->setPlainText(item->data(Qt::UserRole).toString());
    });
}

void DesktopWindow::setStatus(const QString& message, bool error) {
    status_->setText(message);
    status_->setStyleSheet(error ? QStringLiteral("color: #b42318;")
                                 : QStringLiteral("color: #176b3a;"));
}

void DesktopWindow::connectToServer(quint16 port) {
    client_.connectToServer(port);
    setStatus(QStringLiteral("正在连接…"));
}

bool DesktopWindow::login(const QString& username, const QString& password, const QString& role) {
    return client_.login(username, password, role);
}

void DesktopWindow::clearPrivateData() {
    listBusy_ = false;
    inboxBusy_ = false;
    listCursor_.clear();
    inboxCursor_.clear();
    inboxPlayer_.clear();
    notices_->setRowCount(0);
    inbox_->setRowCount(0);
    detail_->clear();
    messageBody_->clear();
    title_->clear();
    body_->clear();
    noticeId_->clear();
    playerId_->clear();
    password_->clear();
    players_->setText(QStringLiteral("1001, 1002"));
    requestId_->setText(freshId());
    identity_->setText(QStringLiteral("尚未登录"));
    tabs_->setTabEnabled(0, false);
    tabs_->setTabEnabled(1, false);
    noticesMore_->setEnabled(false);
    inboxMore_->setEnabled(false);
}

bool DesktopWindow::sendRequest(const QString& op, const QJsonObject& data, const QString& requestId) {
    const QString id = client_.request(op, data, requestId);
    if (id.isEmpty()) return false;
    setStatus(QStringLiteral("请求已发送：") + op);
    return true;
}

void DesktopWindow::createNotice() {
    const QString id = requestId_->text().trimmed();
    if (id.isEmpty()) {
        setStatus(QStringLiteral("请生成或填写请求 ID"), true);
        return;
    }
    const QStringList rawPlayers = players_->text().split(QRegularExpression(QStringLiteral("[,;\\s]+")),
                                                          Qt::SkipEmptyParts);
    QJsonArray playerIds;
    const QRegularExpression positive(QStringLiteral("^[1-9][0-9]*$"));
    for (const QString& raw : rawPlayers) {
        if (!positive.match(raw).hasMatch()) {
            setStatus(QStringLiteral("玩家 ID 必须是正整数，以逗号分隔"), true);
            return;
        }
        playerIds.append(raw);
    }
    const QJsonObject data{{QStringLiteral("title"), title_->text()},
                           {QStringLiteral("body"), body_->toPlainText()},
                           {QStringLiteral("execute_at"), executeAt_->dateTime().toUTC().toString(
                                QStringLiteral("yyyy-MM-ddTHH:mm:ss.zzz'Z'"))},
                           {QStringLiteral("player_ids"), playerIds}};
    sendRequest(QStringLiteral("create_notice"), data, id);
}

void DesktopWindow::requestNotice(const QString& op) {
    sendRequest(op, {{QStringLiteral("notice_id"), noticeId_->text().trimmed()}});
}

void DesktopWindow::requestNotices(bool more) {
    if (listBusy_ || (more && listCursor_.isEmpty())) return;
    QJsonObject data{{QStringLiteral("limit"), 30}};
    if (more) data.insert(QStringLiteral("before_id"), listCursor_);
    listBusy_ = true;
    listMorePending_ = more;
    if (!sendRequest(QStringLiteral("list_notices"), data)) listBusy_ = false;
}

void DesktopWindow::requestInbox(bool more) {
    if (inboxBusy_ || (more && inboxCursor_.isEmpty())) return;
    if (!more) inboxPlayer_ = playerId_->text().trimmed();
    const bool admin = client_.account().value("role").toString() == "admin";
    QJsonObject data{{QStringLiteral("limit"), 30}};
    if (admin) data.insert(QStringLiteral("player_id"), inboxPlayer_);
    if (more) data.insert(QStringLiteral("before_id"), inboxCursor_);
    inboxBusy_ = true;
    inboxMorePending_ = more;
    if (!sendRequest(admin ? QStringLiteral("list_inbox") : QStringLiteral("list_my_inbox"), data)) inboxBusy_ = false;
}

void DesktopWindow::showNotice(const QJsonObject& notice) {
    detail_->setPlainText(pretty(notice));
    noticeId_->setText(notice.value(QStringLiteral("id")).toString());
}

void DesktopWindow::handleResponse(const QString& op, const QJsonObject& response) {
    if (op == QStringLiteral("logout")) return;
    if (op == QStringLiteral("list_notices")) listBusy_ = false;
    if (op == QStringLiteral("list_inbox") || op == QStringLiteral("list_my_inbox")) inboxBusy_ = false;
    if (!response.value(QStringLiteral("ok")).toBool()) {
        setStatus(QStringLiteral("错误 [%1] %2").arg(response.value(QStringLiteral("code")).toString(),
            response.value(QStringLiteral("message")).toString()), true);
        return;
    }
    const QJsonObject data = response.value(QStringLiteral("data")).toObject();
    if (op == QStringLiteral("list_notices")) {
        if (!listMorePending_) notices_->setRowCount(0);
        for (const QJsonValue& value : data.value(QStringLiteral("notices")).toArray()) {
            const QJsonObject notice = value.toObject();
            const int row = notices_->rowCount();
            notices_->insertRow(row);
            put(notices_, row, 0, notice.value(QStringLiteral("id")).toString());
            put(notices_, row, 1, notice.value(QStringLiteral("title")).toString());
            put(notices_, row, 2, notice.value(QStringLiteral("status")).toString());
            put(notices_, row, 3, notice.value(QStringLiteral("execute_at_utc")).toString());
            put(notices_, row, 4, QString::number(notice.value(QStringLiteral("target_count")).toInt()));
        }
        listCursor_ = data.value(QStringLiteral("has_more")).toBool()
            ? data.value(QStringLiteral("next_before_id")).toString() : QString();
        noticesMore_->setEnabled(!listCursor_.isEmpty());
        setStatus(QStringLiteral("任务列表已更新"));
    } else if (op == QStringLiteral("list_inbox") || op == QStringLiteral("list_my_inbox")) {
        if (!inboxMorePending_) inbox_->setRowCount(0);
        for (const QJsonValue& value : data.value(QStringLiteral("messages")).toArray()) {
            const QJsonObject message = value.toObject();
            const int row = inbox_->rowCount();
            inbox_->insertRow(row);
            put(inbox_, row, 0, message.value(QStringLiteral("id")).toString());
            put(inbox_, row, 1, message.value(QStringLiteral("notice_id")).toString());
            put(inbox_, row, 2, message.value(QStringLiteral("title")).toString());
            put(inbox_, row, 3, message.value(QStringLiteral("created_at_utc")).toString());
            inbox_->item(row, 2)->setData(Qt::UserRole, message.value(QStringLiteral("body")).toString());
        }
        inboxCursor_ = data.value(QStringLiteral("has_more")).toBool()
            ? data.value(QStringLiteral("next_before_id")).toString() : QString();
        inboxMore_->setEnabled(!inboxCursor_.isEmpty());
        setStatus(QStringLiteral("信箱已加载"));
    } else if (op == QStringLiteral("run_due")) {
        detail_->setPlainText(pretty(data));
        setStatus(QStringLiteral("到期任务处理已完成"));
        requestNotices(false);
        if (!inboxPlayer_.isEmpty()) requestInbox(false);
    } else {
        showNotice(data);
        setStatus(QStringLiteral("操作成功：") + op);
        if (op == QStringLiteral("create_notice")) requestId_->setText(freshId());
        if (op == QStringLiteral("create_notice") || op == QStringLiteral("cancel_notice")) {
            requestNotices(false);
        }
    }
}

}  // namespace gamenotify::desktop
