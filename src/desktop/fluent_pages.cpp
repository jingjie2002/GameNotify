#include "desktop/fluent_window.h"
#include "app_version.h"
#include <ElaApplication.h>
#include <QComboBox.h>
#include <QLineEdit.h>
#include <QPushButton.h>
#include <QRadioButton.h>
#include <ElaScrollArea.h>
#include <ElaToggleSwitch.h>
#include <QApplication>
#include <QButtonGroup>
#include <QCheckBox>
#include <QDateTimeEdit>
#include <QDialog>
#include <QGridLayout>
#include <QHeaderView>
#include <QItemSelectionModel>
#include <QLabel>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollBar>
#include <QShortcut>
#include <QSlider>
#include <QSplitter>
#include <QStandardItemModel>
#include <QStackedWidget>
#include <QTabBar>
#include <QTabWidget>
#include <QTableWidget>
#include <QTextEdit>
#include <QVBoxLayout>

namespace gamenotify::desktop {
namespace {
QLabel* text(const QString& value, int size = 14, const char* kind = "body") {
    QLabel* label = size>=20 ? static_cast<QLabel*>(new WrappedLabel(value)) : new QLabel(value); label->setTextFormat(Qt::PlainText); label->setWordWrap(true);
    QFont font(QStringLiteral("Microsoft YaHei")); font.setStyleHint(QFont::SansSerif); font.setPixelSize(size); if(size>=20)font.setWeight(QFont::DemiBold); label->setFont(font);
    label->setProperty("kind",kind); label->setMinimumWidth(0); return label;
}
QVBoxLayout* column(QWidget* widget, int margin = 18) {
    auto* layout = new QVBoxLayout(widget); layout->setContentsMargins(margin,margin,margin,margin); layout->setSpacing(14); return layout;
}
QPushButton* button(const QString& value, const char* name, bool primary=false) {
    auto* result = new QPushButton(value);
    result->setObjectName(name);
    result->setFixedHeight(35);
    result->setProperty("primary", primary);
    return result;
}
QLineEdit* edit(QWidget* parent, const QString& placeholder, const char* name) {
    auto* result = new QLineEdit(parent);
    result->setObjectName(name);
    result->setPlaceholderText(placeholder);
    result->setAccessibleName(placeholder);
    result->setFixedHeight(36);
    return result;
}
QComboBox* choices(const char* name, const QList<QPair<QString,QString>>& values) {
    auto* result = new QComboBox; result->setObjectName(name); result->setFixedHeight(35);
    for(const auto& pair:values)result->addItem(pair.first,pair.second); return result;
}
ElaScrollArea* makeScroll(QWidget* content) {
    auto* area = new ElaScrollArea;
    area->setWidgetResizable(true);
    area->setFrameShape(QFrame::NoFrame);
    area->setWidget(content);
    area->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    area->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    area->setIsAnimation(Qt::Vertical, true);
    return area;
}
void pairRow(QVBoxLayout* layout,const QString& title,QWidget* input) {
    auto* row = new QHBoxLayout;
    auto* label = text(title, 13);
    label->setBuddy(input);
    row->addWidget(label, 1);
    input->setMinimumWidth(130);
    row->addWidget(input, 1);
    row->addStretch(1);
    layout->addLayout(row);
}
}

void FluentWindow::buildUi() {
    setObjectName("fluentWindow"); setWindowTitle(QStringLiteral("GameNotify %1 · 活动通知").arg(QString::fromLatin1(kApplicationVersion)));
    resize(1100,760);setAppBarHeight(42);setIsDefaultClosed(true);setIsStayTop(false);
    setWindowButtonFlags(ElaAppBarType::ThemeChangeButtonHint|ElaAppBarType::MinimizeButtonHint|ElaAppBarType::MaximizeButtonHint|ElaAppBarType::CloseButtonHint);
    const auto toggleTheme = [this] {
        appearance_.theme = dark_ ? "light" : "dark";
        applyAppearance();
        syncSettings();
    };
    if (auto* appBar = findChild<ElaAppBar*>()) {
        setWindowButtonFlag(ElaAppBarType::ThemeChangeButtonHint, false);
        themeShortcut_ = new QPushButton;
        themeShortcut_->setObjectName("themeShortcut");
        themeShortcut_->setMinimumWidth(40);
        themeShortcut_->setIconSize(QSize(17, 17));
        appBar->setCustomWidget(ElaAppBarType::RightArea, themeShortcut_);
        connect(themeShortcut_, &QPushButton::clicked, this, toggleTheme);
    } else {
        connect(this, &ElaWidget::themeChangeButtonClicked, this, toggleTheme);
    }
    auto* root=new QVBoxLayout(this);root->setContentsMargins(0,0,0,0);root->setSpacing(0);
    surface_=new BackgroundSurface(this);root->addWidget(surface_,1);
    auto* shell = new QHBoxLayout(surface_);
    shell->setContentsMargins(0, 0, 0, 0);
    shell->setSpacing(0);
    auto* side = new Panel(surface_, surface_);
    sidebar_ = side;
    side->setObjectName("workspaceRail");
    side->setFixedWidth(172);
    auto* nav = column(side, 13);
    nav->setSpacing(5);
    auto* brandRow = new QHBoxLayout;
    auto* mark = new QLabel;
    mark->setPixmap(strokeIcon("brand", QColor("#408a77")).pixmap(27, 27));
    brandRow->addWidget(mark);
    brandRow->addWidget(text(QStringLiteral("GameNotify"), 19), 1);
    nav->addLayout(brandRow);
    nav->addSpacing(20);
    const QList<QPair<QString, QString>> routes{
        {"tasks", QStringLiteral("任务管理")}, {"create", QStringLiteral("创建通知")},
        {"inbox", QStringLiteral("投递诊断")}, {"profile", QStringLiteral("账号与外观")}
    };
    for (const auto& route : routes) {
        auto* item = new QPushButton(route.second);
        item->setObjectName("nav_" + route.first);
        item->setProperty("nav", true);
        item->setFixedHeight(37);
        item->setCheckable(true);
        item->setIconSize(QSize(17, 17));
        nav->addWidget(item);
        navigation_.insert(route.first, item);
        connect(item, &QPushButton::clicked, this, [this, key = route.first] { navigate(key); });
    }
    nav->addStretch();
    identity_ = text({}, 13);
    identity_->setObjectName("accountIdentity");
    nav->addWidget(identity_);
    logoutButton_=button(QStringLiteral("退出登录"),"logoutButton");logoutButton_->setIcon(strokeIcon("logout"));nav->addWidget(logoutButton_);
    connect(logoutButton_,&QPushButton::clicked,this,&FluentWindow::logout);shell->addWidget(side);
    workspace_=new QWidget;auto* work=column(workspace_,20);work->setSpacing(14);
    auto* header=new QWidget;header->setObjectName("pageHeader");auto* titleRow=new QHBoxLayout(header);titleRow->setContentsMargins(0,0,0,0);
    heading_=text({},29);titleRow->addWidget(heading_,1);
    healthButton_=button(QStringLiteral("连接中"),"healthButton");titleRow->addWidget(healthButton_);connect(healthButton_,&QPushButton::clicked,this,&FluentWindow::showHealth);work->addWidget(header);
    accountTabs_ = new QWidget;
    auto* tabs = new QHBoxLayout(accountTabs_);
    tabs->setContentsMargins(0, 0, 0, 0);
    accountTab_ = new QPushButton(QStringLiteral("账号"));
    appearanceTab_ = new QPushButton(QStringLiteral("外观"));
    auto* settingsGroup = new QButtonGroup(accountTabs_);
    for (auto* tab : {accountTab_, appearanceTab_}) {
        tab->setCheckable(true);
        tab->setProperty("statusTab", true);
        tab->setFixedHeight(32);
        settingsGroup->addButton(tab);
        tabs->addWidget(tab);
    }
    appearanceTab_->setObjectName("profileAppearance");
    tabs->addStretch();
    connect(accountTab_, &QPushButton::clicked, this, [this] { navigate("profile"); });
    connect(appearanceTab_, &QPushButton::clicked, this, [this] { navigate("settings"); });
    work->addWidget(accountTabs_);
    accountTabs_->hide();
    pages_=new AnimatedStack;pages_->setObjectName("pageStack");work->addWidget(pages_,1);
    const QList<QPair<QString,QWidget*>> built={{"login",buildLogin()},{"tasks",buildTasks()},{"create",buildCreate()},{"inbox",buildInbox()},{"profile",buildProfile()},{"settings",buildSettings()}};
    for(const auto& page:built){pageMap_.insert(page.first,page.second);pages_->addWidget(page.second);}
    footer_=text(QStringLiteral("连接通知服务后使用应用账号登录"),11,"muted");footer_->setObjectName("footerStatus");work->addWidget(footer_);shell->addWidget(workspace_,1);
    sidebar_->hide();header->hide();footer_->hide();pages_->setCurrentWidget(pageMap_["login"]);
    username_->setFocus(Qt::OtherFocusReason);
    auto* search = new QShortcut(QKeySequence("Ctrl+K"), this);
    connect(search, &QShortcut::activated, this, [this] {
        if (route_ == "tasks") taskSearch_->setFocus(Qt::ShortcutFocusReason);
        else if (route_ == "inbox" && inboxSearch_->isVisible()) inboxSearch_->setFocus(Qt::ShortcutFocusReason);
        else if (route_ == "login") {
            auto* input = accountForms_->currentIndex() == 0 ? username_ : registerUsername_;
            input->setFocus(Qt::ShortcutFocusReason);
        }
    });
    auto* escape = new QShortcut(QKeySequence(Qt::Key_Escape), pageMap_["tasks"]);
    escape->setContext(Qt::WidgetWithChildrenShortcut);
    connect(escape, &QShortcut::activated, this, &FluentWindow::clearTaskSelection);
}

QWidget* FluentWindow::buildLogin() {
    auto* page = new QWidget;
    page->setObjectName("loginContent");
    auto* layout = new QHBoxLayout(page);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(38);
    auto* intro = new Panel(surface_, page);
    intro->setObjectName("loginIdentity");
    intro->setMinimumWidth(260);
    intro->setMaximumWidth(365);
    auto* left = column(intro, 30);
    auto* mark = new QLabel;
    mark->setPixmap(strokeIcon("brand", QColor("#2b806b"), 46).pixmap(46, 46));
    left->addWidget(mark);
    left->addWidget(text(QStringLiteral("GameNotify"), 30));
    left->addWidget(text(QStringLiteral("游戏通知与投递"), 14, "muted"));
    left->addStretch();
    layout->addWidget(intro, 2);

    auto* card = new QWidget(page);
    card->setMinimumWidth(360);
    card->setMaximumWidth(500);
    auto* cardLayout = column(card, 17);
    accountForms_ = new QStackedWidget(card);
    accountForms_->setObjectName("accountForms");
    cardLayout->addWidget(accountForms_, 1);
    auto* loginForm = new QWidget;
    auto* form = column(loginForm, 6);
    form->setSpacing(10);
    accountForms_->addWidget(makeScroll(loginForm));
    form->addStretch(1);
    form->addWidget(text(QStringLiteral("登录"), 29));
    auto* usernameLabel = text(QStringLiteral("应用账号"), 13);
    form->addWidget(usernameLabel);
    username_ = edit(loginForm, QStringLiteral("输入账号"), "loginUsername");
    username_->setMaxLength(32);
    usernameLabel->setBuddy(username_);
    form->addWidget(username_);
    auto* passwordLabel = text(QStringLiteral("密码"), 13);
    form->addWidget(passwordLabel);
    password_ = edit(loginForm, QStringLiteral("输入密码"), "loginPassword");
    password_->setEchoMode(QLineEdit::Password);
    password_->setMaxLength(512);
    passwordLabel->setBuddy(password_);
    form->addWidget(password_);
    showPassword_ = new QCheckBox(QStringLiteral("显示密码"));
    showPassword_->setObjectName("showPassword");
    form->addWidget(showPassword_);
    connect(showPassword_, &QCheckBox::toggled, this, [this](bool show) {
        password_->setEchoMode(show ? QLineEdit::Normal : QLineEdit::Password);
    });
    loginError_=text(QString(),13);loginError_->setObjectName("loginError");form->addWidget(loginError_);loginError_->hide();
    loginButton_=button(QStringLiteral("登录"),"loginButton",true);loginButton_->setFixedHeight(42);form->addWidget(loginButton_);connect(loginButton_,&QPushButton::clicked,this,&FluentWindow::login);connect(password_,&QLineEdit::returnPressed,this,&FluentWindow::login);
    registerEntry_=button(QStringLiteral("注册玩家账号"),"registerEntry");registerEntry_->setEnabled(false);form->addWidget(registerEntry_,0,Qt::AlignLeft);
    connect(registerEntry_,&QPushButton::clicked,this,[this]{setAccountForm(1);});form->addStretch(2);

    auto* registration=new QWidget(card);registration->setObjectName("registerForm");auto* signup=column(registration,4);signup->setSpacing(8);accountForms_->addWidget(makeScroll(registration));
    signup->addWidget(text(QStringLiteral("注册玩家账号"),24));signup->addWidget(text(QStringLiteral("系统会创建你的玩家编号，无需填写或绑定已有玩家。"),12,"muted"));
    signup->addWidget(text(QStringLiteral("用户名"),13));registerUsername_=edit(registration,QStringLiteral("3—32 位，以小写字母开头"),"registerUsername");registerUsername_->setMaxLength(32);signup->addWidget(registerUsername_);
    signup->addWidget(text(QStringLiteral("玩家名称"),13));registerName_=edit(registration,QStringLiteral("你在游戏中显示的名称"),"registerName");registerName_->setMaxLength(160);signup->addWidget(registerName_);
    signup->addWidget(text(QStringLiteral("密码"),13));registerPassword_=edit(registration,QStringLiteral("至少 6 位，最多 256 个字符"),"registerPassword");registerPassword_->setEchoMode(QLineEdit::Password);registerPassword_->setMaxLength(512);signup->addWidget(registerPassword_);
    signup->addWidget(text(QStringLiteral("确认密码"),13));registerConfirm_=edit(registration,QStringLiteral("再次输入相同密码"),"registerConfirm");registerConfirm_->setEchoMode(QLineEdit::Password);registerConfirm_->setMaxLength(512);signup->addWidget(registerConfirm_);
    registerState_=text({},12);registerState_->setObjectName("registerState");signup->addWidget(registerState_);registerState_->hide();
    for (auto* field : {registerUsername_, registerName_, registerPassword_, registerConfirm_}) {
        connect(field, &QLineEdit::textChanged, this, [this] {
            if (!accountBusy_ && registerState_->property("severity") == "error") setBanner(registerState_, {});
        });
    }
    registerSubmit_=button(QStringLiteral("注册玩家账号"),"registerSubmit",true);signup->addWidget(registerSubmit_);connect(registerSubmit_,&QPushButton::clicked,this,&FluentWindow::registerPlayer);connect(registerConfirm_,&QLineEdit::returnPressed,this,&FluentWindow::registerPlayer);
    registerBack_=button(QStringLiteral("已有账号，返回登录"),"registerBack");signup->addWidget(registerBack_);connect(registerBack_,&QPushButton::clicked,this,[this]{setAccountForm(0);});signup->addStretch();

    loginStatus_=text(QStringLiteral("正在连接通知服务…"),12,"muted");loginStatus_->setObjectName("loginConnection");left->addWidget(loginStatus_);
    retryConnection_=button(QStringLiteral("重试连接"),"loginReconnect");left->addWidget(retryConnection_,0,Qt::AlignLeft);retryConnection_->hide();connect(retryConnection_,&QPushButton::clicked,this,[this]{if(managedReconnect_)managedReconnect_();else connectToServer(port_);});
    layout->addWidget(card,3);layout->addStretch(1);auto* scroll=makeScroll(page);scroll->setObjectName("loginPage");return scroll;
}

QWidget* FluentWindow::buildTasks() {
    auto* page=new QWidget;page->setObjectName("tasksPage");auto* layout=column(page,0);
    auto* statusBar = new QHBoxLayout;
    statusBar->setSpacing(5);
    const QList<QPair<QString, QString>> groups{
        {"all", QStringLiteral("全部")}, {"scheduled", QStringLiteral("待发送")},
        {"executing", QStringLiteral("发送中")}, {"succeeded", QStringLiteral("已发送")},
        {"failed", QStringLiteral("失败")}, {"canceled", QStringLiteral("已取消")}
    };
    auto* statusGroup = new QButtonGroup(page);
    for (const auto& group : groups) {
        auto* item = new QPushButton(group.second + QStringLiteral("  —"));
        item->setObjectName("stat_" + group.first);
        item->setProperty("statusTab", true);
        item->setFixedHeight(33);
        item->setCheckable(true);
        statusGroup->addButton(item);
        statusBar->addWidget(item);
        stats_.insert(group.first, item);
        connect(item, &QPushButton::clicked, this, [this, key = group.first] {
            if (key == taskStatus_) return;
            taskStatus_ = key;
            clearTaskSelection();
            loadTasks();
        });
    }
    stats_["all"]->setChecked(true);
    statusBar->addStretch();
    layout->addLayout(statusBar);
    auto* toolbar = new QHBoxLayout;
    taskSearch_=edit(page,QStringLiteral("搜索通知标题"),"taskSearch");toolbar->addWidget(taskSearch_,1);
    taskRefresh_=button(QStringLiteral("刷新"),"taskRefresh");taskRefresh_->setIcon(strokeIcon("refresh"));toolbar->addWidget(taskRefresh_);connect(taskRefresh_,&QPushButton::clicked,this,[this]{loadTasks();loadStats();});
    auto* create=button(QStringLiteral("创建通知"),"openCreate",true);create->setIcon(strokeIcon("plus",Qt::white));toolbar->addWidget(create);connect(create,&QPushButton::clicked,this,[this]{navigate("create");});layout->addLayout(toolbar);
    auto* splitter = new QSplitter(Qt::Horizontal, page);
    splitter->setChildrenCollapsible(false);
    splitter->setHandleWidth(9);
    auto* list = new QWidget;
    list->setMinimumWidth(380);
    auto* content = column(list, 0);
    content->setSpacing(7);
    tasksState_=text(QString(),13,"muted");tasksState_->setObjectName("tasksState");content->addWidget(tasksState_);
    tasks_=new QTableView;tasks_->setObjectName("taskTable");taskModel_=new QStandardItemModel(0,4,this);taskModel_->setHorizontalHeaderLabels({QStringLiteral("通知标题"),QStringLiteral("发送时间"),QStringLiteral("接收玩家"),QStringLiteral("状态")});tasks_->setModel(taskModel_);tasks_->setItemDelegate(new TaskDelegate(tasks_));
    tasks_->setAccessibleName(QStringLiteral("通知任务列表"));
    tasks_->setTabKeyNavigation(false);
    tasks_->setSelectionBehavior(QAbstractItemView::SelectRows);tasks_->setSelectionMode(QAbstractItemView::SingleSelection);tasks_->setEditTriggers(QAbstractItemView::NoEditTriggers);tasks_->verticalHeader()->hide();tasks_->setShowGrid(false);tasks_->setWordWrap(true);tasks_->setMinimumHeight(160);content->addWidget(tasks_,1);
    tasks_->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    tasks_->horizontalHeader()->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    tasks_->setColumnWidth(1, 103);
    tasks_->setColumnWidth(2, 72);
    tasks_->setColumnWidth(3, 86);
    connect(tasks_->selectionModel(), &QItemSelectionModel::currentRowChanged, this, [this](const QModelIndex& index) {
        if (index.isValid()) showTask(index.siblingAtColumn(0).data(Qt::UserRole).toString());
    });
    auto* bottom = new QHBoxLayout;
    tasksCount_ = text(QStringLiteral("尚未加载"), 12, "muted");
    tasksCount_->setObjectName("tasksCount");
    bottom->addWidget(tasksCount_, 1);
    auto* top=button(QStringLiteral("顶部"),"tasksTop");bottom->addWidget(top);connect(top,&QPushButton::clicked,this,[this]{tasks_->scrollToTop();});
    tasksMore_=button(QStringLiteral("加载更多"),"tasksMore");tasksMore_->setEnabled(false);bottom->addWidget(tasksMore_);connect(tasksMore_,&QPushButton::clicked,this,[this]{loadTasks(true);});content->addLayout(bottom);
    splitter->addWidget(list);
    splitter->addWidget(buildTaskDetails());
    splitter->setStretchFactor(0, 1);
    splitter->setSizes({550, 320});
    layout->addWidget(splitter, 1);
    searchTimer_.setSingleShot(true);searchTimer_.setInterval(280);connect(taskSearch_,&QLineEdit::textChanged,this,[this]{searchTimer_.start();});connect(&searchTimer_,&QTimer::timeout,this,[this]{loadTasks();});
    return page;
}

QWidget* FluentWindow::buildCreate() {
    auto* page = new QWidget;
    auto* layout = column(page, 0);
    auto* editor = new QHBoxLayout;
    editor->setSpacing(17);
    layout->addLayout(editor, 1);
    auto* panel = new QWidget;
    panel->setObjectName("createContent");
    auto* form = column(panel, 5);
    form->setSpacing(9);
    auto* titleRow=new QHBoxLayout;titleRow->addWidget(text(QStringLiteral("通知标题 *"),13),1);titleCount_=text("0 / 120",12,"muted");titleRow->addWidget(titleCount_);form->addLayout(titleRow);
    title_=edit(panel,QStringLiteral("例如：周末活动奖励提醒"),"noticeTitle");title_->setMaxLength(240);form->addWidget(title_);
    auto* bodyRow=new QHBoxLayout;bodyRow->addWidget(text(QStringLiteral("通知正文 *"),13),1);bodyCount_=text(QStringLiteral("0 / 4096 字节"),12,"muted");bodyRow->addWidget(bodyCount_);form->addLayout(bodyRow);
    body_ = new QPlainTextEdit;
    body_->setObjectName("noticeBody");
    body_->setPlaceholderText(QStringLiteral("输入玩家将收到的消息内容"));
    body_->setAccessibleName(QStringLiteral("通知正文"));
    body_->setTabChangesFocus(true);
    body_->setMinimumHeight(96);
    body_->setMaximumHeight(177);
    form->addWidget(body_, 1);
    form->addWidget(text(QStringLiteral("发送安排 *"),13));auto* mode=new QHBoxLayout;
    immediate_=new QRadioButton(QStringLiteral("立即发送"));immediate_->setObjectName("sendImmediate");scheduled_=new QRadioButton(QStringLiteral("定时发送"));scheduled_->setObjectName("sendScheduled");
    auto* group=new QButtonGroup(this);group->addButton(immediate_);group->addButton(scheduled_);scheduled_->setChecked(true);mode->addWidget(immediate_);mode->addWidget(scheduled_);mode->addStretch();form->addLayout(mode);
    executeAt_ = new QDateTimeEdit;
    executeAt_->setTimeSpec(Qt::UTC);
    executeAt_->setObjectName("sendTime");
    executeAt_->setDisplayFormat("yyyy/MM/dd HH:mm:ss");
    executeAt_->setCalendarPopup(true);
    executeAt_->setAccessibleName(QStringLiteral("计划发送时间"));
    executeAt_->setMinimumSize(204, 36);
    form->addWidget(executeAt_, 0, Qt::AlignLeft);
    scheduleOffset_ = choices("scheduleUtcOffset", {});
    scheduleZone_ = text({}, 11, "muted");
    form->addWidget(scheduleOffset_);
    form->addWidget(scheduleZone_);
    auto* timeHelp = text(QStringLiteral("按本机时间输入，发送时间最多为未来 30 天。"), 11, "muted");
    form->addWidget(timeHelp);
    auto* playersRow=new QHBoxLayout;playersRow->addWidget(text(QStringLiteral("接收玩家 *"),13),1);targetCount_=text(QStringLiteral("已选 0 位"),12,"muted");playersRow->addWidget(targetCount_);form->addLayout(playersRow);
    targets_=new QWidget;targets_->setObjectName("selectedTargets");auto* targetLayout=new QGridLayout(targets_);targetLayout->setContentsMargins(0,0,0,0);form->addWidget(targets_);
    auto* chooser=button(QStringLiteral("选择玩家"),"choosePlayers");chooser->setIcon(strokeIcon("plus"));form->addWidget(chooser,0,Qt::AlignLeft);connect(chooser,&QPushButton::clicked,this,[this]{choosePlayers();});
    form->addWidget(text(QStringLiteral("支持多选；同一玩家只会收到一份，最多 100 位。"),11,"muted"));
    form->addStretch();
    auto* editScroll = makeScroll(panel);
    editScroll->setObjectName("createPage");
    editor->addWidget(editScroll, 3);

    auto* preview = new Panel(surface_, page);
    preview->setObjectName("createPreview");
    preview->setMinimumWidth(224);
    auto* sample = column(preview, 17);
    sample->addWidget(text(QStringLiteral("通知预览"), 14, "muted"));
    previewTitle_ = text(QStringLiteral("通知标题"), 22);
    sample->addWidget(previewTitle_);
    previewBody_ = new QPlainTextEdit;
    previewBody_->setObjectName("previewBody");
    previewBody_->setReadOnly(true);
    previewBody_->setTabChangesFocus(true);
    previewBody_->setAccessibleName(QStringLiteral("通知正文预览"));
    previewBody_->setPlaceholderText(QStringLiteral("填写正文后查看预览。"));
    previewBody_->setMinimumHeight(75);
    sample->addWidget(previewBody_, 1);
    previewTime_ = text({}, 13);
    sample->addWidget(previewTime_);
    previewTargets_ = text({}, 12, "muted");
    sample->addWidget(previewTargets_);
    editor->addWidget(preview, 2);

    auto* footer = new QWidget(page);
    footer->setObjectName("composeFooter");
    auto* footerLayout = column(footer, 6);
    footerLayout->setSpacing(5);
    createState_=text({},13,"muted");createState_->setObjectName("createState");footerLayout->addWidget(createState_);createState_->hide();
    auto* recovery = new QHBoxLayout;
    checkCreationButton_ = button(QStringLiteral("核对原提交结果"), "checkCreation");
    recoverCreationButton_ = button(QStringLiteral("查看待确认通知"), "recoverCreation");
    recovery->addWidget(checkCreationButton_);
    recovery->addWidget(recoverCreationButton_);
    recovery->addStretch();
    footerLayout->addLayout(recovery);
    connect(checkCreationButton_, &QPushButton::clicked, this, &FluentWindow::checkCreation);
    connect(recoverCreationButton_, &QPushButton::clicked, this, [this] { restoreCreation(true); });
    auto* actions = new QHBoxLayout;
    actions->addWidget(text(QStringLiteral("切换页面时保留草稿"), 12, "muted"), 1);
    auto* clear = button(QStringLiteral("清空草稿"), "clearDraft");
    actions->addWidget(clear);
    connect(clear, &QPushButton::clicked, this, &FluentWindow::discardDraft);
    createButton_ = button(QStringLiteral("创建通知"), "createNotice", true);
    createButton_->setMinimumWidth(130);
    actions->addWidget(createButton_);
    connect(createButton_, &QPushButton::clicked, this, &FluentWindow::createNotice);
    footerLayout->addLayout(actions);
    layout->addWidget(footer);
    connect(title_, &QLineEdit::textChanged, this, &FluentWindow::updatePreview);
    connect(body_, &QPlainTextEdit::textChanged, this, &FluentWindow::updatePreview);
    connect(scheduleOffset_, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &FluentWindow::updatePreview);
    connect(executeAt_, &QDateTimeEdit::dateTimeChanged, this, [this] {
        updateScheduleChoices();
        updatePreview();
    });
    connect(immediate_, &QRadioButton::toggled, this, [this, timeHelp](bool immediate) {
        executeAt_->setEnabled(!immediate);
        executeAt_->setVisible(!immediate);
        timeHelp->setVisible(!immediate);
        updateScheduleChoices();
        updatePreview();
    });
    return page;
}

QWidget* FluentWindow::buildInbox() {
    auto* page = new QWidget;
    page->setObjectName("inboxPage");
    auto* layout = column(page, 0);
    diagnosticsHealth_ = new Panel(surface_, page);
    diagnosticsHealth_->setObjectName("diagnosticsHealth");
    auto* health = new QGridLayout(diagnosticsHealth_);
    health->setContentsMargins(12, 9, 12, 9);
    health->setVerticalSpacing(4);
    diagnosticsService_ = text(QStringLiteral("待检查"), 15);
    diagnosticsDatabase_ = text(QStringLiteral("待检查"), 15);
    diagnosticsMode_ = text(QStringLiteral("待检查"), 15);
    diagnosticsPending_ = text(QStringLiteral("—"), 15);
    diagnosticsPending_->setObjectName("diagnosticsPending");
    const QList<QPair<QString, QLabel*>> healthFields{
        {QStringLiteral("通知服务"), diagnosticsService_}, {QStringLiteral("数据库"), diagnosticsDatabase_},
        {QStringLiteral("调度"), diagnosticsMode_}, {QStringLiteral("到期未完成"), diagnosticsPending_}
    };
    int index = 0;
    for (const auto& field : healthFields) {
        health->addWidget(text(field.first, 11, "muted"), 0, index);
        health->addWidget(field.second, 1, index);
        health->setColumnStretch(index++, 1);
    }
    diagnosticsMode_->setObjectName("diagnosticsMode");
    layout->addWidget(diagnosticsHealth_);
    diagnosticsChecked_ = text({}, 12, "muted");
    diagnosticsChecked_->setObjectName("diagnosticsChecked");
    layout->addWidget(diagnosticsChecked_);

    inboxTabs_ = new QTabWidget;
    inboxTabs_->setObjectName("inboxTabs");
    inboxTabs_->setDocumentMode(true);
    inboxTabs_->addTab(buildDeliveryRecords(), QStringLiteral("任务投递"));
    auto* panel = new QWidget;
    auto* contents = column(panel, 0);
    contents->setSpacing(10);
    diagnosticRow_=new QWidget;auto* diagnostic=new QHBoxLayout(diagnosticRow_);diagnostic->setContentsMargins(0,0,0,0);diagnosticName_=edit(diagnosticRow_,QStringLiteral("选择要查询的玩家"),"diagnosticPlayer");diagnosticName_->setReadOnly(true);diagnostic->addWidget(diagnosticName_,1);auto* pick=button(QStringLiteral("选择玩家"),"chooseDiagnosticPlayer");diagnostic->addWidget(pick);connect(pick,&QPushButton::clicked,this,[this]{choosePlayers(true);});contents->addWidget(diagnosticRow_);
    auto* toolbar=new QHBoxLayout;inboxSearch_=edit(panel,QStringLiteral("搜索消息标题"),"inboxSearch");toolbar->addWidget(inboxSearch_,1);inboxRefresh_=button(QStringLiteral("刷新"),"inboxRefresh");inboxRefresh_->setIcon(strokeIcon("refresh"));toolbar->addWidget(inboxRefresh_);connect(inboxRefresh_,&QPushButton::clicked,this,[this]{loadInbox();});contents->addLayout(toolbar);
    inboxState_=text(QString(),13,"muted");inboxState_->setObjectName("inboxState");contents->addWidget(inboxState_);
    auto* splitter=new QSplitter;splitter->setObjectName("inboxSplitter");splitter->setChildrenCollapsible(false);splitter->setHandleWidth(9);
    messages_=new QListWidget;messages_->setObjectName("messageList");messages_->setMinimumWidth(190);messages_->setMaximumWidth(340);messages_->setSelectionMode(QAbstractItemView::SingleSelection);messages_->setWordWrap(false);messages_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);splitter->addWidget(messages_);
    messages_->setAccessibleName(QStringLiteral("收到的通知"));
    auto* reading = new Panel(surface_);
    reading->setObjectName("inboxReading");
    auto* body = column(reading, 18);
    messageTitle_=text(QStringLiteral("选择一条消息阅读"),24);messageTitle_->setObjectName("messageTitle");body->addWidget(messageTitle_);messageDate_=text({},12,"muted");body->addWidget(messageDate_);
    messageBody_ = new QTextEdit;
    messageBody_->setObjectName("messageBody");
    messageBody_->setReadOnly(true);
    messageBody_->setTabChangesFocus(true);
    messageBody_->setAcceptRichText(false);
    messageBody_->setWordWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    messageBody_->setAccessibleName(QStringLiteral("通知正文"));
    auto readingFont = messageBody_->font();
    readingFont.setPixelSize(16);
    messageBody_->setFont(readingFont);
    body->addWidget(messageBody_, 1);
    sourceButton_=button(QStringLiteral("查看来源任务"),"messageSource");sourceButton_->hide();body->addWidget(sourceButton_,0,Qt::AlignLeft);connect(sourceButton_,&QPushButton::clicked,this,[this]{if(admin()&&!messageSource_.isEmpty()){navigate("tasks");showTask(messageSource_);}});splitter->addWidget(reading);splitter->setStretchFactor(1,1);splitter->setSizes({275,550});contents->addWidget(splitter,1);
    connect(messages_,&QListWidget::currentItemChanged,this,[this](QListWidgetItem* item,QListWidgetItem*){if(item)loadMessage(QJsonObject::fromVariantMap(item->data(Qt::UserRole).toMap()));});
    auto* bottom = new QHBoxLayout;
    inboxCount_ = text(QStringLiteral("尚未加载"), 12, "muted");
    bottom->addWidget(inboxCount_, 1);
    inboxMore_=button(QStringLiteral("加载更多"),"inboxMore");inboxMore_->setEnabled(false);bottom->addWidget(inboxMore_);connect(inboxMore_,&QPushButton::clicked,this,[this]{loadInbox(true);});contents->addLayout(bottom);
    inboxTabs_->addTab(panel, QStringLiteral("玩家收件"));
    connect(inboxTabs_, &QTabWidget::currentChanged, this, [this](int tab) {
        if (route_ != "inbox") return;
        if (tab == 0) loadDeliveryRecords();
        else loadInbox();
    });
    layout->addWidget(inboxTabs_, 1);
    inboxSearchTimer_.setSingleShot(true);inboxSearchTimer_.setInterval(280);connect(inboxSearch_,&QLineEdit::textChanged,this,[this]{inboxSearchTimer_.start();});connect(&inboxSearchTimer_,&QTimer::timeout,this,[this]{loadInbox();});return page;
}

QWidget* FluentWindow::buildDeliveryRecords() {
    auto* page = new QWidget;
    auto* layout = column(page, 0);
    auto* toolbar = new QHBoxLayout;
    deliveryFilter_ = choices("deliveryFilter", {
        {QStringLiteral("近期任务"), "all"}, {QStringLiteral("投递失败"), "failed"},
        {QStringLiteral("待发送"), "scheduled"}, {QStringLiteral("已发送"), "succeeded"}
    });
    deliveryFilter_->setAccessibleName(QStringLiteral("筛选投递记录"));
    toolbar->addWidget(deliveryFilter_);
    auto* refresh = button(QStringLiteral("刷新诊断"), "deliveryRefresh");
    refresh->setIcon(strokeIcon("refresh"));
    toolbar->addWidget(refresh);
    toolbar->addStretch();
    deliveryMore_ = button(QStringLiteral("加载更多"), "deliveryMore");
    deliveryMore_->setEnabled(false);
    toolbar->addWidget(deliveryMore_);
    layout->addLayout(toolbar);
    deliveryState_ = text({}, 12, "muted");
    deliveryState_->setObjectName("deliveryState");
    layout->addWidget(deliveryState_);

    auto* split = new QSplitter;
    split->setChildrenCollapsible(false);
    split->setHandleWidth(9);
    deliveryRecords_ = new QTableWidget(0, 3);
    deliveryRecords_->setObjectName("deliveryRecords");
    deliveryRecords_->setAccessibleName(QStringLiteral("任务投递记录"));
    deliveryRecords_->setTabKeyNavigation(false);
    deliveryRecords_->setHorizontalHeaderLabels({QStringLiteral("计划发送"), QStringLiteral("来源任务"), QStringLiteral("结果")});
    deliveryRecords_->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    deliveryRecords_->horizontalHeader()->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    deliveryRecords_->setColumnWidth(0, 105);
    deliveryRecords_->setColumnWidth(2, 72);
    deliveryRecords_->verticalHeader()->hide();
    deliveryRecords_->verticalHeader()->setDefaultSectionSize(36);
    deliveryRecords_->setShowGrid(false);
    deliveryRecords_->setSelectionMode(QAbstractItemView::SingleSelection);
    deliveryRecords_->setSelectionBehavior(QAbstractItemView::SelectRows);
    deliveryRecords_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    split->addWidget(deliveryRecords_);
    auto* record = new Panel(surface_);
    record->setObjectName("taskInspection");
    record->setMinimumWidth(260);
    auto* detail = column(record, 14);
    detail->addWidget(text(QStringLiteral("处理记录"), 16));
    deliveryTitle_ = text({}, 19);
    deliveryTitle_->setObjectName("deliveryTitle");
    detail->addWidget(deliveryTitle_);
    deliveryTimeline_ = new QPlainTextEdit;
    deliveryTimeline_->setObjectName("deliveryTimeline");
    deliveryTimeline_->setPlaceholderText(QStringLiteral("选择任务，查看执行时间、失败原因和重试记录。"));
    deliveryTimeline_->setReadOnly(true);
    deliveryTimeline_->setTabChangesFocus(true);
    deliveryTimeline_->setAccessibleName(QStringLiteral("投递处理记录"));
    detail->addWidget(deliveryTimeline_, 1);
    deliverySource_ = button(QStringLiteral("打开来源任务"), "deliverySource");
    deliverySource_->setEnabled(false);
    detail->addWidget(deliverySource_, 0, Qt::AlignLeft);
    split->addWidget(record);
    split->setStretchFactor(0, 1);
    split->setSizes({550, 270});
    layout->addWidget(split, 1);
    connect(refresh, &QPushButton::clicked, this, [this] { refreshHealth(); loadDeliveryRecords(); });
    connect(deliveryMore_, &QPushButton::clicked, this, [this] { loadDeliveryRecords(true); });
    connect(deliveryFilter_, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this] { loadDeliveryRecords(); });
    connect(deliveryRecords_, &QTableWidget::currentCellChanged, this, [this](int row) {
        const auto* item = deliveryRecords_->item(row, 1);
        if (item) loadDeliveryRecord(item->data(Qt::UserRole).toString());
    });
    connect(deliverySource_, &QPushButton::clicked, this, [this] {
        if (admin() && !deliveryNoticeId_.isEmpty() && navigate("tasks")) showTask(deliveryNoticeId_);
    });
    return page;
}

QWidget* FluentWindow::buildProfile() {
    auto* content = new QWidget;
    auto* layout = column(content, 0);
    auto* panel = new Panel(surface_, content);
    panel->setObjectName("accountSummary");
    auto* details = new QHBoxLayout(panel);
    details->setContentsMargins(13, 11, 13, 11);
    auto* mark = new QLabel;
    mark->setPixmap(strokeIcon("user", QColor("#438d79")).pixmap(26, 26));
    details->addWidget(mark, 0, Qt::AlignTop);
    profileInfo_ = text({}, 14);
    profileInfo_->setObjectName("profileInfo");
    details->addWidget(profileInfo_, 1);
    auto* exit = button(QStringLiteral("退出当前账号"), "profileLogout");
    details->addWidget(exit);
    connect(exit, &QPushButton::clicked, this, &FluentWindow::logout);
    layout->addWidget(panel);

    auto* forms = new QHBoxLayout;
    forms->setSpacing(18);
    layout->addLayout(forms);
    usernamePanel_=new QWidget(content);usernamePanel_->setObjectName("usernamePanel");auto* accountForm=column(usernamePanel_,4);accountForm->addWidget(text(QStringLiteral("登录账号"),19));accountForm->addWidget(text(QStringLiteral("保存后使用新账号重新登录。"),12,"muted"));
    accountForm->addWidget(text(QStringLiteral("新账号"),13));newUsername_=edit(usernamePanel_,QStringLiteral("3—32 位，以小写字母开头"),"newUsername");newUsername_->setMaxLength(32);accountForm->addWidget(newUsername_);
    accountForm->addWidget(text(QStringLiteral("当前密码"),13));usernamePassword_=edit(usernamePanel_,QStringLiteral("输入当前账号密码"),"usernamePassword");usernamePassword_->setEchoMode(QLineEdit::Password);usernamePassword_->setMaxLength(512);accountForm->addWidget(usernamePassword_);
    usernameState_=text({},13);usernameState_->setObjectName("usernameState");usernameState_->hide();accountForm->addWidget(usernameState_);changeUsernameButton_=button(QStringLiteral("保存新账号"),"changeUsernameButton");accountForm->addWidget(changeUsernameButton_,0,Qt::AlignLeft);connect(changeUsernameButton_,&QPushButton::clicked,this,&FluentWindow::changeUsername);connect(usernamePassword_,&QLineEdit::returnPressed,this,&FluentWindow::changeUsername);forms->addWidget(usernamePanel_,1,Qt::AlignTop);usernamePanel_->hide();
    auto* passwordPanel=new QWidget(content);passwordPanel->setObjectName("passwordPanel");passwordPanel->setMaximumWidth(490);auto* security=column(passwordPanel,4);security->addWidget(text(QStringLiteral("修改密码"),19));security->addWidget(text(QStringLiteral("保存后使用新密码重新登录。"),12,"muted"));
    auto addPassword=[&](const QString& title,const char* name,QLineEdit*& field){security->addWidget(text(title,13));field=edit(passwordPanel,title,name);field->setEchoMode(QLineEdit::Password);field->setMaxLength(512);security->addWidget(field);};
    addPassword(QStringLiteral("原密码"),"oldPassword",oldPassword_);addPassword(QStringLiteral("新密码（至少 6 位）"),"newPassword",newPassword_);addPassword(QStringLiteral("确认新密码"),"confirmPassword",confirmPassword_);
    passwordState_=text({},13);passwordState_->setObjectName("passwordState");passwordState_->hide();security->addWidget(passwordState_);changePasswordButton_=button(QStringLiteral("保存新密码"),"changePasswordButton");security->addWidget(changePasswordButton_,0,Qt::AlignLeft);connect(changePasswordButton_,&QPushButton::clicked,this,&FluentWindow::changePassword);connect(confirmPassword_,&QLineEdit::returnPressed,this,&FluentWindow::changePassword);
    forms->addWidget(passwordPanel,1,Qt::AlignTop);
    layout->addStretch();auto* page=makeScroll(content);page->setObjectName("profilePage");return page;
}

QWidget* FluentWindow::buildSettings() {
    auto* content=new QWidget;auto* layout=column(content,0);
    runtimePanel_=new Panel(surface_,content);runtimePanel_->setObjectName("runtimeSettings");auto* runtimeForm=column(runtimePanel_,22);
    runtimeForm->addWidget(text(QStringLiteral("窗口与运行"),21));
    auto* closePolicy=text(QStringLiteral("关闭窗口时退出应用，并停止本应用启动的后台服务。"),13);closePolicy->setObjectName("closePolicy");runtimeForm->addWidget(closePolicy);
    store_.settings().remove("runtime/close_behavior");store_.settings().sync();
    runtimeState_=text(QString(),12,"muted");runtimeState_->setObjectName("runtimeState");runtimeForm->addWidget(runtimeState_);
    layout->addWidget(runtimePanel_);runtimePanel_->hide();
    auto* theme=new QWidget(content);auto* themeForm=column(theme,13);themeForm->addWidget(text(QStringLiteral("主题与背景"),19));
    themeChoice_=choices("themeChoice",{{QStringLiteral("浅色"),"light"},{QStringLiteral("深色"),"dark"},{QStringLiteral("跟随系统"),"system"}});pairRow(themeForm,QStringLiteral("界面主题"),themeChoice_);
    backgroundChoice_=choices("backgroundChoice",{{QStringLiteral("清晰纯色"),"none"},{QStringLiteral("雾色山谷"),"mist"},{QStringLiteral("暮色山峰"),"dusk"},{QStringLiteral("极光海岸"),"aurora"},{QStringLiteral("我的图片"),"custom"}});pairRow(themeForm,QStringLiteral("桌面背景"),backgroundChoice_);
    auto* choose=button(QStringLiteral("选择本地图片…"),"importBackground");themeForm->addWidget(choose,0,Qt::AlignLeft);connect(choose,&QPushButton::clicked,this,&FluentWindow::chooseBackground);
    backgroundState_=text(QStringLiteral("支持 PNG、JPEG、WebP，最大 10 MB。图片只用于当前应用。"),12,"muted");backgroundState_->setObjectName("backgroundState");themeForm->addWidget(backgroundState_);
    fitChoice_=choices("backgroundFit",{{QStringLiteral("填充窗口"),"cover"},{QStringLiteral("完整适应"),"contain"}});pairRow(themeForm,QStringLiteral("图片显示"),fitChoice_);
    auto* mask=new QHBoxLayout;mask->addWidget(text(QStringLiteral("背景遮罩")),1);maskSlider_=new QSlider(Qt::Horizontal);maskSlider_->setObjectName("backgroundMask");maskSlider_->setRange(0,55);mask->addWidget(maskSlider_,2);maskValue_=text(QString(),12,"muted");maskValue_->setFixedWidth(48);mask->addWidget(maskValue_);themeForm->addLayout(mask);layout->addWidget(theme);
    auto* materials=new QWidget(content);auto* material=column(materials,13);material->addWidget(text(QStringLiteral("面板与磨砂"),19));materialChoice_=choices("materialChoice",{{QStringLiteral("清晰纯色"),"plain"},{QStringLiteral("磨砂透明"),"glass"},{QStringLiteral("柔和磨砂"),"soft"}});pairRow(material,QStringLiteral("面板风格"),materialChoice_);
    auto slider=[&](const QString& title,const char* name,int low,int high,QSlider*& target,QLabel*& value){auto* row=new QHBoxLayout;row->addWidget(text(title),1);target=new QSlider(Qt::Horizontal);target->setObjectName(name);target->setRange(low,high);row->addWidget(target,2);value=text(QString(),12,"muted");value->setFixedWidth(48);row->addWidget(value);material->addLayout(row);};
    slider(QStringLiteral("面板不透明度"),"panelOpacity",65,100,opacitySlider_,opacityValue_);slider(QStringLiteral("背景模糊"),"backgroundBlur",0,32,blurSlider_,blurValue_);material->addWidget(text(QStringLiteral("磨砂只处理面板背景，文字和操作按钮保持清晰。"),12,"muted"));layout->addWidget(materials);
    auto* behavior=new QWidget(content);auto* behaviorForm=column(behavior,13);behaviorForm->addWidget(text(QStringLiteral("显示与交互"),19));animationChoice_=new ElaToggleSwitch;animationChoice_->setObjectName("animationChoice");pairRow(behaviorForm,QStringLiteral("页面切换动画"),animationChoice_);compactChoice_=new ElaToggleSwitch;compactChoice_->setObjectName("compactChoice");pairRow(behaviorForm,QStringLiteral("紧凑列表"),compactChoice_);behaviorForm->addWidget(text(QStringLiteral("系统减少动画时，页面直接切换。"),12,"muted"));
    auto* reset=button(QStringLiteral("恢复我的默认外观"),"resetAppearance");behaviorForm->addWidget(reset,0,Qt::AlignLeft);connect(reset,&QPushButton::clicked,this,&FluentWindow::resetAppearance);layout->addWidget(behavior);
    auto change=[this]{if(settingsSync_)return;appearance_.theme=themeChoice_->currentData().toString();appearance_.background=backgroundChoice_->currentData().toString();appearance_.material=materialChoice_->currentData().toString();appearance_.fit=fitChoice_->currentData().toString();appearance_.opacity=opacitySlider_->value();appearance_.blur=blurSlider_->value();appearance_.mask=maskSlider_->value();appearance_.animations=animationChoice_->getIsToggled();appearance_.compact=compactChoice_->getIsToggled();applyAppearance();};
    for(auto* item:{themeChoice_,backgroundChoice_,materialChoice_,fitChoice_})connect(item,QOverload<int>::of(&QComboBox::currentIndexChanged),this,[change](int){change();});
    for(auto* item:{opacitySlider_,blurSlider_,maskSlider_})connect(item,&QSlider::valueChanged,this,[change](int){change();});
    connect(animationChoice_,&ElaToggleSwitch::toggled,this,[change](bool){change();});connect(compactChoice_,&ElaToggleSwitch::toggled,this,[change](bool){change();});
    auto* page=makeScroll(content);page->setObjectName("settingsPage");return page;
}

QWidget* FluentWindow::buildTaskDetails() {
    auto* panel = new Panel(surface_);
    panel->setObjectName("taskInspection");
    panel->setMinimumWidth(284);
    auto* inspection = column(panel, 14);
    inspection->addWidget(text(QStringLiteral("通知详情"), 16));
    detailPlaceholder_ = text(QStringLiteral("选择一条任务，查看接收玩家、执行记录和异常信息。"), 13, "muted");
    detailPlaceholder_->setAlignment(Qt::AlignTop | Qt::AlignLeft);
    inspection->addWidget(detailPlaceholder_, 1);
    taskDetails_ = new QWidget;
    taskDetails_->setObjectName("taskDetails");
    auto* root = column(taskDetails_, 0);
    inspection->addWidget(taskDetails_, 1);
    taskDetails_->hide();
    auto* content=new QWidget;auto* layout=column(content,4);layout->setSpacing(8);detailTitle_=text(QString(),22);detailTitle_->setObjectName("detailTitle");layout->addWidget(detailTitle_);detailMeta_=text(QString(),12,"muted");layout->addWidget(detailMeta_);
    detailBody_ = new QPlainTextEdit;
    detailBody_->setObjectName("detailBody");
    detailBody_->setReadOnly(true);
    detailBody_->setTabChangesFocus(true);
    detailBody_->setAccessibleName(QStringLiteral("任务通知正文"));
    detailBody_->setMinimumHeight(76);
    detailBody_->setMaximumHeight(118);
    layout->addWidget(detailBody_);
    layout->addWidget(text(QStringLiteral("接收玩家"),15));detailTargets_=text(QString(),13,"muted");layout->addWidget(detailTargets_);layout->addWidget(text(QStringLiteral("执行记录"),15));detailEvents_=text(QString(),12,"muted");detailEvents_->setObjectName("detailEvents");layout->addWidget(detailEvents_);layout->addStretch();root->addWidget(makeScroll(content),1);
    detailState_=text(QString(),13,"muted");detailState_->setObjectName("detailState");root->addWidget(detailState_);
    auto* actions = new QHBoxLayout;
    cancelButton_ = button(QStringLiteral("取消待发送通知"), "cancelTask");
    actions->addWidget(cancelButton_);
    connect(cancelButton_, &QPushButton::clicked, this, &FluentWindow::cancelTask);
    auto* close = button(QStringLiteral("清除选择"), "closeTask");
    actions->addWidget(close);
    connect(close, &QPushButton::clicked, this, &FluentWindow::clearTaskSelection);
    root->addLayout(actions);
    return panel;
}
} // namespace gamenotify::desktop
