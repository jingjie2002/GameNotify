#include "desktop/desktop_window.h"

#include <QDateTimeEdit>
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

DesktopWindow::DesktopWindow(QWidget* parent) : QWidget(parent) {
    buildUi();
    connect(&socket_, &QTcpSocket::connected, this, [this] {
        setStatus(QStringLiteral("已连接到 127.0.0.1:%1").arg(socket_.peerPort()));
        requestNotices(false);
    });
    connect(&socket_, &QTcpSocket::readyRead, this, [this] { readResponses(); });
    connect(&socket_, &QTcpSocket::disconnected, this, [this] {
        pending_.clear();
        listBusy_ = false;
        inboxBusy_ = false;
        setStatus(QStringLiteral("连接已断开；可点击“连接/重连”继续"), true);
    });
    connect(&socket_, QOverload<QAbstractSocket::SocketError>::of(&QTcpSocket::error),
            this, [this](QAbstractSocket::SocketError) {
                setStatus(QStringLiteral("连接错误：") + socket_.errorString(), true);
            });
}

DesktopWindow::~DesktopWindow() {
    QObject::disconnect(&socket_, nullptr, this, nullptr);
    socket_.abort();
}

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

    auto* tabs = new QTabWidget;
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
    auto* dueButton = new QPushButton(QStringLiteral("手动处理到期任务"));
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
    socket_.abort();
    decoder_ = protocol::FrameDecoder{};
    pending_.clear();
    listBusy_ = false;
    inboxBusy_ = false;
    setStatus(QStringLiteral("正在连接…"));
    socket_.connectToHost(QHostAddress::LocalHost, port);
}

bool DesktopWindow::sendRequest(const QString& op, const QJsonObject& data,
                                const QString& requestId) {
    if (socket_.state() != QAbstractSocket::ConnectedState) {
        setStatus(QStringLiteral("尚未连接服务端"), true);
        return false;
    }
    const QString id = requestId.isEmpty() ? freshId() : requestId;
    if (pending_.contains(id)) {
        setStatus(QStringLiteral("该请求 ID 正在处理中；请等待响应后再试"), true);
        return false;
    }
    const QJsonObject request{{QStringLiteral("request_id"), id},
                              {QStringLiteral("op"), op}, {QStringLiteral("data"), data}};
    const QByteArray payload = QJsonDocument(request).toJson(QJsonDocument::Compact);
    QByteArray framed;
    try {
        framed = protocol::encodeFrame(payload);
    } catch (const std::invalid_argument&) {
        setStatus(QStringLiteral("请求超过 1 MiB 协议上限"), true);
        return false;
    }
    if (socket_.write(framed) < 0) {
        setStatus(QStringLiteral("发送失败：") + socket_.errorString(), true);
        return false;
    }
    pending_.insert(id, op);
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
    QJsonObject data{{QStringLiteral("player_id"), inboxPlayer_},
                     {QStringLiteral("limit"), 30}};
    if (more) data.insert(QStringLiteral("before_id"), inboxCursor_);
    inboxBusy_ = true;
    inboxMorePending_ = more;
    if (!sendRequest(QStringLiteral("list_inbox"), data)) inboxBusy_ = false;
}

void DesktopWindow::readResponses() {
    QString error;
    if (!decoder_.append(socket_.readAll(), &error)) {
        setStatus(QStringLiteral("响应超出缓冲区：") + error, true);
        socket_.abort();
        return;
    }
    while (true) {
        error.clear();
        const auto payload = decoder_.take(&error);
        if (!error.isEmpty()) {
            setStatus(QStringLiteral("响应帧错误：") + error, true);
            socket_.abort();
            return;
        }
        if (!payload) return;
        QJsonParseError parseError;
        const QJsonDocument document = QJsonDocument::fromJson(*payload, &parseError);
        if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
            setStatus(QStringLiteral("服务端返回了无效 JSON"), true);
            socket_.abort();
            return;
        }
        handleResponse(document.object());
    }
}

void DesktopWindow::showNotice(const QJsonObject& notice) {
    detail_->setPlainText(pretty(notice));
    noticeId_->setText(notice.value(QStringLiteral("id")).toString());
}

void DesktopWindow::handleResponse(const QJsonObject& response) {
    const QString id = response.value(QStringLiteral("request_id")).toString();
    const QString op = pending_.take(id);
    if (op.isEmpty()) {
        setStatus(QStringLiteral("收到无法匹配的响应"), true);
        return;
    }
    if (op == QStringLiteral("list_notices")) listBusy_ = false;
    if (op == QStringLiteral("list_inbox")) inboxBusy_ = false;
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
    } else if (op == QStringLiteral("list_inbox")) {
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
