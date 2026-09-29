#include "desktop/fluent_window.h"
#include "app_version.h"
#include <ElaApplication.h>
#include <ElaComboBox.h>
#include <ElaLineEdit.h>
#include <ElaPushButton.h>
#include <ElaRadioButton.h>
#include <ElaScrollArea.h>
#include <ElaTableView.h>
#include <ElaToggleSwitch.h>
#include <QApplication>
#include <QButtonGroup>
#include <QDateTimeEdit>
#include <QDialog>
#include <QGridLayout>
#include <QHeaderView>
#include <QLabel>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QScrollBar>
#include <QShortcut>
#include <QSlider>
#include <QSplitter>
#include <QStandardItemModel>
#include <QStackedWidget>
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
ElaPushButton* button(const QString& value, const char* name, bool primary=false) {
    auto* result = new ElaPushButton(value); result->setObjectName(name); result->setFixedHeight(36); result->setBorderRadius(8);
    if(primary) {
        result->setLightDefaultColor(QColor("#2f76ff"));result->setDarkDefaultColor(QColor("#3983ff"));
        result->setLightHoverColor(QColor("#4788ff"));result->setDarkHoverColor(QColor("#5292ff"));
        result->setLightPressColor(QColor("#1b60df"));result->setDarkPressColor(QColor("#2869d4"));
        result->setLightTextColor(Qt::white);result->setDarkTextColor(Qt::white);
    }
    return result;
}
ElaLineEdit* edit(QWidget* parent, const QString& placeholder, const char* name) {
    // ElaLineEdit shows itself in its constructor. Own it before that happens,
    // so it stays inside the hidden page instead of opening a native window.
    auto* result = new ElaLineEdit(parent); result->setObjectName(name); result->setPlaceholderText(placeholder); result->setFixedHeight(38); result->setBorderRadius(8); return result;
}
ElaComboBox* choices(const char* name, const QList<QPair<QString,QString>>& values) {
    auto* result = new ElaComboBox; result->setObjectName(name); result->setFixedHeight(36); result->setBorderRadius(8);
    for(const auto& pair:values)result->addItem(pair.first,pair.second); return result;
}
ElaScrollArea* makeScroll(QWidget* content) {
    auto* area = new ElaScrollArea;area->setWidgetResizable(true);area->setFrameShape(QFrame::NoFrame);area->setWidget(content);
    area->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);area->setIsAnimation(Qt::Vertical,true);return area;
}
void pairRow(QVBoxLayout* layout,const QString& title,QWidget* input) {
    auto* row=new QHBoxLayout;row->addWidget(text(title),1);row->addWidget(input,1);layout->addLayout(row);
}
}

void FluentWindow::buildUi() {
    setObjectName("fluentWindow"); setWindowTitle(QStringLiteral("GameNotify %1 · 活动通知").arg(QString::fromLatin1(kApplicationVersion)));
    resize(1100,760);setMinimumSize(920,640);setAppBarHeight(42);setIsDefaultClosed(true);setIsStayTop(false);
    setWindowButtonFlags(ElaAppBarType::ThemeChangeButtonHint|ElaAppBarType::MinimizeButtonHint|ElaAppBarType::MaximizeButtonHint|ElaAppBarType::CloseButtonHint);
    auto* root=new QVBoxLayout(this);root->setContentsMargins(0,0,0,0);root->setSpacing(0);
    surface_=new BackgroundSurface(this);root->addWidget(surface_,1);
    auto* shell=new QHBoxLayout(surface_);shell->setContentsMargins(10,8,10,8);shell->setSpacing(8);
    auto* side=new Panel(surface_,surface_);sidebar_=side;side->setFixedWidth(182);auto* nav=column(side,12);
    auto* brand=text(QStringLiteral("GameNotify"),21);brand->setObjectName("brand");nav->addWidget(brand);
    nav->addWidget(text(QStringLiteral("活动通知管理"),12,"muted"));
    identity_=text(QString(),14);identity_->setObjectName("accountIdentity");identity_->setMinimumHeight(68);nav->addWidget(identity_);
    const QList<QPair<QString,QString>> routes={{"tasks",QStringLiteral("任务管理")},{"create",QStringLiteral("创建通知")},{"inbox",QStringLiteral("投递诊断")},{"profile",QStringLiteral("个人信息")},{"settings",QStringLiteral("外观与设置")}};
    for(const auto& route:routes){
        auto* item=button(route.second,qPrintable("nav_"+route.first));item->setFixedHeight(44);item->setCheckable(true);
        item->setIcon(strokeIcon(route.first=="create"?"plus":route.first=="profile"?"user":route.first=="inbox"?"mail":route.first));item->setIconSize(QSize(22,22));
        nav->addWidget(item);navigation_.insert(route.first,item);connect(item,&QPushButton::clicked,this,[this,key=route.first]{navigate(key);});
    }
    nav->addStretch();sidebarStatus_=text(QStringLiteral("尚未登录"),11,"muted");nav->addWidget(sidebarStatus_);
    logoutButton_=button(QStringLiteral("切换账号 / 退出登录"),"logoutButton");logoutButton_->setIcon(strokeIcon("logout"));nav->addWidget(logoutButton_);
    connect(logoutButton_,&QPushButton::clicked,this,&FluentWindow::logout);shell->addWidget(side);
    workspace_=new QWidget;auto* work=column(workspace_,14);work->setSpacing(18);
    auto* header=new Panel(surface_,surface_);header->setObjectName("pageHeader");auto* titleRow=new QHBoxLayout(header);titleRow->setContentsMargins(16,10,16,10);
    auto* titles=new QVBoxLayout;heading_=text(QString(),27);subtitle_=text(QString(),12,"muted");titles->addWidget(heading_);titles->addWidget(subtitle_);titleRow->addLayout(titles,1);
    healthButton_=button(QStringLiteral("连接中"),"healthButton");titleRow->addWidget(healthButton_);connect(healthButton_,&QPushButton::clicked,this,&FluentWindow::showHealth);work->addWidget(header);
    pages_=new AnimatedStack;pages_->setObjectName("pageStack");work->addWidget(pages_,1);
    const QList<QPair<QString,QWidget*>> built={{"login",buildLogin()},{"tasks",buildTasks()},{"create",buildCreate()},{"inbox",buildInbox()},{"profile",buildProfile()},{"settings",buildSettings()}};
    for(const auto& page:built){pageMap_.insert(page.first,page.second);pages_->addWidget(page.second);}
    footer_=text(QStringLiteral("连接通知服务后使用应用账号登录"),11,"muted");footer_->setObjectName("footerStatus");work->addWidget(footer_);shell->addWidget(workspace_,1);
    sidebar_->hide();header->hide();pages_->setCurrentWidget(pageMap_["login"]);
    buildDrawer();
    auto* search=new QShortcut(QKeySequence("Ctrl+K"),this);connect(search,&QShortcut::activated,this,[this]{if(route_=="tasks")taskSearch_->setFocus();else if(route_=="inbox")inboxSearch_->setFocus();else if(route_=="login")username_->setFocus();});
    auto* escape=new QShortcut(QKeySequence(Qt::Key_Escape),this);connect(escape,&QShortcut::activated,this,&FluentWindow::closeDrawer);
    connect(this,&ElaWidget::themeChangeButtonClicked,this,[this]{appearance_.theme=dark_?"light":"dark";applyAppearance();syncSettings();});
}

QWidget* FluentWindow::buildLogin() {
    auto* page=new QWidget;page->setObjectName("loginContent");auto* layout=new QHBoxLayout(page);layout->setContentsMargins(24,20,24,20);layout->setSpacing(30);layout->addStretch();
    auto* intro=new QWidget;intro->setMaximumWidth(320);auto* left=column(intro,8);
    auto* mark=text(QStringLiteral("GN"),42);mark->setProperty("kind","accent");left->addWidget(mark);
    left->addWidget(text(QStringLiteral("让活动通知\n准时抵达。"),32));
    left->addWidget(text(QStringLiteral("管理通知、安排发送，或在自己的信箱里查看活动消息。"),15,"muted"));left->addSpacing(28);
    left->addWidget(text(QStringLiteral("活动信箱"),16));left->addWidget(text(QStringLiteral("登录后查看属于你的活动消息，及时掌握游戏动态。"),13,"muted"));
    left->addWidget(text(QStringLiteral("通知与账号"),16));left->addWidget(text(QStringLiteral("通知发布、投递管理与个人设置集中在同一个桌面。"),13,"muted"));left->addStretch();layout->addWidget(intro,1);
    auto* card=new Panel(surface_,page);card->setMinimumWidth(340);card->setMaximumWidth(440);auto* cardLayout=column(card,22);cardLayout->setSpacing(10);
    auto* accountHeader=new QHBoxLayout;accountHeader->addWidget(text(QStringLiteral("账号中心"),13,"muted"),1);
    cardLayout->addLayout(accountHeader);
    accountForms_=new QStackedWidget(card);accountForms_->setObjectName("accountForms");cardLayout->addWidget(accountForms_,1);
    auto* loginForm=new QWidget(card);auto* form=column(loginForm,4);form->setSpacing(10);accountForms_->addWidget(makeScroll(loginForm));
    form->addWidget(text(QStringLiteral("欢迎使用 GameNotify"),24));form->addSpacing(8);
    form->addWidget(text(QStringLiteral("应用账号"),13));username_=edit(card,QStringLiteral("输入账号"),"loginUsername");username_->setMaxLength(32);form->addWidget(username_);
    form->addWidget(text(QStringLiteral("密码"),13));password_=edit(card,QStringLiteral("输入应用账号密码"),"loginPassword");password_->setEchoMode(QLineEdit::Password);password_->setMaxLength(512);form->addWidget(password_);
    showPassword_=new ElaToggleSwitch;showPassword_->setObjectName("showPassword");pairRow(form,QStringLiteral("显示密码"),showPassword_);
    connect(showPassword_,&ElaToggleSwitch::toggled,this,[this](bool show){password_->setEchoMode(show?QLineEdit::Normal:QLineEdit::Password);});
    loginError_=text(QString(),13);loginError_->setObjectName("loginError");form->addWidget(loginError_);loginError_->hide();
    loginButton_=button(QStringLiteral("登录"),"loginButton",true);loginButton_->setFixedHeight(42);form->addWidget(loginButton_);connect(loginButton_,&QPushButton::clicked,this,&FluentWindow::login);connect(password_,&QLineEdit::returnPressed,this,&FluentWindow::login);
    registerEntry_=button(QStringLiteral("注册"),"registerEntry");registerEntry_->setFixedHeight(42);registerEntry_->setEnabled(false);form->addWidget(registerEntry_);
    connect(registerEntry_,&QPushButton::clicked,this,[this]{setAccountForm(1);});form->addStretch();

    auto* registration=new QWidget(card);registration->setObjectName("registerForm");auto* signup=column(registration,4);signup->setSpacing(8);accountForms_->addWidget(makeScroll(registration));
    signup->addWidget(text(QStringLiteral("注册玩家账号"),24));signup->addWidget(text(QStringLiteral("系统会创建你的玩家编号，无需填写或绑定已有玩家。"),12,"muted"));
    signup->addWidget(text(QStringLiteral("用户名"),13));registerUsername_=edit(registration,QStringLiteral("3—32 位，以小写字母开头"),"registerUsername");registerUsername_->setMaxLength(32);signup->addWidget(registerUsername_);
    signup->addWidget(text(QStringLiteral("玩家名称"),13));registerName_=edit(registration,QStringLiteral("你在游戏中显示的名称"),"registerName");registerName_->setMaxLength(160);signup->addWidget(registerName_);
    signup->addWidget(text(QStringLiteral("密码"),13));registerPassword_=edit(registration,QStringLiteral("至少 6 位，最多 256 个字符"),"registerPassword");registerPassword_->setEchoMode(QLineEdit::Password);registerPassword_->setMaxLength(512);signup->addWidget(registerPassword_);
    signup->addWidget(text(QStringLiteral("确认密码"),13));registerConfirm_=edit(registration,QStringLiteral("再次输入相同密码"),"registerConfirm");registerConfirm_->setEchoMode(QLineEdit::Password);registerConfirm_->setMaxLength(512);signup->addWidget(registerConfirm_);
    registerState_=text({},12);registerState_->setObjectName("registerState");signup->addWidget(registerState_);registerState_->hide();
    registerSubmit_=button(QStringLiteral("注册玩家账号"),"registerSubmit",true);signup->addWidget(registerSubmit_);connect(registerSubmit_,&QPushButton::clicked,this,&FluentWindow::registerPlayer);connect(registerConfirm_,&QLineEdit::returnPressed,this,&FluentWindow::registerPlayer);
    registerBack_=button(QStringLiteral("已有账号，返回登录"),"registerBack");signup->addWidget(registerBack_);connect(registerBack_,&QPushButton::clicked,this,[this]{setAccountForm(0);});signup->addStretch();

    auto* connection=new QHBoxLayout;loginStatus_=text(QStringLiteral("正在连接通知服务…"),12,"muted");loginStatus_->setObjectName("loginConnection");connection->addWidget(loginStatus_,1);
    retryConnection_=button(QStringLiteral("重试"),"loginReconnect");connection->addWidget(retryConnection_);retryConnection_->hide();connect(retryConnection_,&QPushButton::clicked,this,[this]{if(managedReconnect_)managedReconnect_();else connectToServer(port_);});cardLayout->addLayout(connection);
    layout->addWidget(card,1);layout->addStretch();auto* scroll=makeScroll(page);scroll->setObjectName("loginPage");return scroll;
}

QWidget* FluentWindow::buildTasks() {
    auto* page=new QWidget;page->setObjectName("tasksPage");auto* layout=column(page,0);
    auto* cards=new QHBoxLayout;cards->setSpacing(12);
    const QList<QPair<QString,QString>> groups={{"all",QStringLiteral("全部任务")},{"scheduled",QStringLiteral("待发送")},{"succeeded",QStringLiteral("已发送")},{"failed",QStringLiteral("失败")}};
    for(const auto& group:groups){auto* item=button(group.second+"\n—",qPrintable("stat_"+group.first));item->setFixedHeight(84);QFont f=item->font();f.setPixelSize(18);f.setWeight(QFont::DemiBold);item->setFont(f);cards->addWidget(item,1);stats_.insert(group.first,item);connect(item,&QPushButton::clicked,this,[this,key=group.first]{taskFilter_->setCurrentIndex(taskFilter_->findData(key));});}layout->addLayout(cards);
    auto* panel=new Panel(surface_,page);auto* content=column(panel,14);auto* toolbar=new QHBoxLayout;
    taskSearch_=edit(panel,QStringLiteral("搜索通知标题"),"taskSearch");toolbar->addWidget(taskSearch_,1);
    taskRefresh_=button(QStringLiteral("刷新"),"taskRefresh");taskRefresh_->setIcon(strokeIcon("refresh"));toolbar->addWidget(taskRefresh_);connect(taskRefresh_,&QPushButton::clicked,this,[this]{loadTasks();loadStats();});
    auto* create=button(QStringLiteral("创建通知"),"openCreate",true);create->setIcon(strokeIcon("plus",Qt::white));toolbar->addWidget(create);connect(create,&QPushButton::clicked,this,[this]{navigate("create");});content->addLayout(toolbar);
    taskFilter_=choices("taskFilter",{{QStringLiteral("全部状态"),"all"},{QStringLiteral("待发送"),"scheduled"},{QStringLiteral("发送中"),"executing"},{QStringLiteral("已发送"),"succeeded"},{QStringLiteral("失败"),"failed"},{QStringLiteral("已取消"),"canceled"}});taskFilter_->setMaximumWidth(200);content->addWidget(taskFilter_);
    tasksState_=text(QString(),13,"muted");tasksState_->setObjectName("tasksState");content->addWidget(tasksState_);
    tasks_=new ElaTableView;tasks_->setObjectName("taskTable");taskModel_=new QStandardItemModel(0,4,this);taskModel_->setHorizontalHeaderLabels({QStringLiteral("通知标题"),QStringLiteral("发送时间"),QStringLiteral("接收玩家"),QStringLiteral("状态")});tasks_->setModel(taskModel_);tasks_->setItemDelegate(new TaskDelegate(tasks_));
    tasks_->setSelectionBehavior(QAbstractItemView::SelectRows);tasks_->setSelectionMode(QAbstractItemView::SingleSelection);tasks_->setEditTriggers(QAbstractItemView::NoEditTriggers);tasks_->verticalHeader()->hide();tasks_->verticalHeader()->setDefaultSectionSize(64);tasks_->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);tasks_->setShowGrid(false);tasks_->setWordWrap(true);tasks_->setMinimumHeight(160);content->addWidget(tasks_,1);
    connect(tasks_,&QTableView::clicked,this,[this](const QModelIndex& index){showTask(taskModel_->item(index.row(),0)->data(Qt::UserRole).toString());});
    auto* bottom=new QHBoxLayout;tasksCount_=text(QStringLiteral("尚未加载"),12,"muted");bottom->addWidget(tasksCount_,1);
    auto* top=button(QStringLiteral("顶部"),"tasksTop");bottom->addWidget(top);connect(top,&QPushButton::clicked,this,[this]{tasks_->scrollToTop();});
    tasksMore_=button(QStringLiteral("加载更多"),"tasksMore");tasksMore_->setEnabled(false);bottom->addWidget(tasksMore_);connect(tasksMore_,&QPushButton::clicked,this,[this]{loadTasks(true);});content->addLayout(bottom);layout->addWidget(panel,1);
    searchTimer_.setSingleShot(true);searchTimer_.setInterval(280);connect(taskSearch_,&QLineEdit::textChanged,this,[this]{searchTimer_.start();});connect(&searchTimer_,&QTimer::timeout,this,[this]{loadTasks();});connect(taskFilter_,QOverload<int>::of(&QComboBox::currentIndexChanged),this,[this]{loadTasks();});return page;
}

QWidget* FluentWindow::buildCreate() {
    auto* content=new QWidget;content->setObjectName("createContent");auto* layout=new QHBoxLayout(content);layout->setContentsMargins(0,0,0,0);layout->setSpacing(16);layout->setAlignment(Qt::AlignTop);
    auto* panel=new Panel(surface_,content);auto* form=column(panel,20);
    auto* titleRow=new QHBoxLayout;titleRow->addWidget(text(QStringLiteral("通知标题 *"),13),1);titleCount_=text("0 / 120",12,"muted");titleRow->addWidget(titleCount_);form->addLayout(titleRow);
    title_=edit(panel,QStringLiteral("例如：周末活动奖励提醒"),"noticeTitle");title_->setMaxLength(240);form->addWidget(title_);
    auto* bodyRow=new QHBoxLayout;bodyRow->addWidget(text(QStringLiteral("通知正文 *"),13),1);bodyCount_=text(QStringLiteral("0 / 4096 字节"),12,"muted");bodyRow->addWidget(bodyCount_);form->addLayout(bodyRow);
    body_=new QPlainTextEdit;body_->setObjectName("noticeBody");body_->setPlaceholderText(QStringLiteral("输入玩家将收到的消息内容"));body_->setMinimumHeight(145);body_->setMaximumHeight(175);form->addWidget(body_);
    form->addWidget(text(QStringLiteral("发送安排 *"),13));auto* mode=new QHBoxLayout;
    immediate_=new ElaRadioButton(QStringLiteral("立即发送"));immediate_->setObjectName("sendImmediate");scheduled_=new ElaRadioButton(QStringLiteral("定时发送"));scheduled_->setObjectName("sendScheduled");
    auto* group=new QButtonGroup(this);group->addButton(immediate_);group->addButton(scheduled_);scheduled_->setChecked(true);mode->addWidget(immediate_);mode->addWidget(scheduled_);mode->addStretch();form->addLayout(mode);
    executeAt_=new QDateTimeEdit(QDateTime::currentDateTime().addSecs(300));executeAt_->setObjectName("sendTime");executeAt_->setDisplayFormat("yyyy/MM/dd HH:mm:ss");executeAt_->setCalendarPopup(true);executeAt_->setMinimumHeight(36);form->addWidget(executeAt_);
    form->addWidget(text(QStringLiteral("按本机时间输入，发送时间最多为未来 30 天。"),11,"muted"));
    auto* playersRow=new QHBoxLayout;playersRow->addWidget(text(QStringLiteral("接收玩家 *"),13),1);targetCount_=text(QStringLiteral("已选 0 位"),12,"muted");playersRow->addWidget(targetCount_);form->addLayout(playersRow);
    targets_=new QWidget;targets_->setObjectName("selectedTargets");new QGridLayout(targets_);form->addWidget(targets_);
    auto* chooser=button(QStringLiteral("选择玩家"),"choosePlayers");chooser->setIcon(strokeIcon("plus"));form->addWidget(chooser);connect(chooser,&QPushButton::clicked,this,[this]{choosePlayers();});
    form->addWidget(text(QStringLiteral("支持多选；同一玩家只会收到一份，最多 100 位。"),11,"muted"));
    createState_=text(QString(),13,"muted");createState_->setObjectName("createState");form->addWidget(createState_);createState_->hide();
    auto* actions=new QHBoxLayout;auto* clear=button(QStringLiteral("清空草稿"),"clearDraft");actions->addWidget(clear);connect(clear,&QPushButton::clicked,this,[this]{if(!createBusy_)clearDraft();});actions->addStretch();createButton_=button(QStringLiteral("创建通知"),"createNotice",true);actions->addWidget(createButton_);connect(createButton_,&QPushButton::clicked,this,&FluentWindow::createNotice);form->addLayout(actions);
    form->addWidget(text(QStringLiteral("离开此页会保留当前账号的草稿。"),11,"muted"));layout->addWidget(panel,1);
    auto* preview=new Panel(surface_,content);preview->setFixedWidth(240);auto* sample=column(preview,20);sample->addWidget(text(QStringLiteral("通知预览"),13,"muted"));sample->addSpacing(10);previewTitle_=text(QStringLiteral("通知标题"),22);sample->addWidget(previewTitle_);previewBody_=text(QStringLiteral("填写正文后，在这里预览玩家收到的内容。"),14,"muted");sample->addWidget(previewBody_);sample->addSpacing(80);previewTime_=text(QString(),13);sample->addWidget(previewTime_);previewTargets_=text(QStringLiteral("尚未选择玩家"),13,"muted");sample->addWidget(previewTargets_);layout->addWidget(preview);
    connect(title_,&QLineEdit::textChanged,this,&FluentWindow::updatePreview);connect(body_,&QPlainTextEdit::textChanged,this,&FluentWindow::updatePreview);connect(executeAt_,&QDateTimeEdit::dateTimeChanged,this,&FluentWindow::updatePreview);connect(immediate_,&QRadioButton::toggled,this,[this](bool immediate){executeAt_->setEnabled(!immediate);updatePreview();});
    auto* page=makeScroll(content);page->setObjectName("createPage");return page;
}

QWidget* FluentWindow::buildInbox() {
    auto* page=new QWidget;page->setObjectName("inboxPage");auto* layout=column(page,0);
    auto* greeting=new Panel(surface_,page);auto* greetingRow=new QHBoxLayout(greeting);greetingRow->setContentsMargins(18,16,18,16);welcome_=text(QString(),16);greetingRow->addWidget(welcome_,1);inboxCount_=text(QStringLiteral("尚未加载"),13,"muted");greetingRow->addWidget(inboxCount_);layout->addWidget(greeting);
    auto* panel=new Panel(surface_,page);auto* contents=column(panel,14);
    diagnosticRow_=new QWidget;auto* diagnostic=new QHBoxLayout(diagnosticRow_);diagnostic->setContentsMargins(0,0,0,0);diagnosticName_=edit(diagnosticRow_,QStringLiteral("选择要查询的玩家"),"diagnosticPlayer");diagnosticName_->setReadOnly(true);diagnostic->addWidget(diagnosticName_,1);auto* pick=button(QStringLiteral("选择玩家"),"chooseDiagnosticPlayer");diagnostic->addWidget(pick);connect(pick,&QPushButton::clicked,this,[this]{choosePlayers(true);});contents->addWidget(diagnosticRow_);
    auto* toolbar=new QHBoxLayout;inboxSearch_=edit(panel,QStringLiteral("搜索消息标题"),"inboxSearch");toolbar->addWidget(inboxSearch_,1);inboxRefresh_=button(QStringLiteral("刷新"),"inboxRefresh");inboxRefresh_->setIcon(strokeIcon("refresh"));toolbar->addWidget(inboxRefresh_);connect(inboxRefresh_,&QPushButton::clicked,this,[this]{loadInbox();});contents->addLayout(toolbar);
    inboxState_=text(QString(),13,"muted");inboxState_->setObjectName("inboxState");contents->addWidget(inboxState_);
    auto* splitter=new QSplitter;splitter->setObjectName("inboxSplitter");messages_=new QListWidget;messages_->setObjectName("messageList");messages_->setMinimumWidth(190);messages_->setMaximumWidth(330);messages_->setSelectionMode(QAbstractItemView::SingleSelection);messages_->setWordWrap(true);messages_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);splitter->addWidget(messages_);
    auto* reading=new QWidget;auto* body=column(reading,20);body->addWidget(text(QStringLiteral("GAME NOTICE · 活动通知"),11,"muted"));messageTitle_=text(QStringLiteral("选择一条消息阅读"),24);messageTitle_->setObjectName("messageTitle");body->addWidget(messageTitle_);messageDate_=text(QString(),12,"muted");body->addWidget(messageDate_);
    messageBody_=new QPlainTextEdit;messageBody_->setObjectName("messageBody");messageBody_->setReadOnly(true);messageBody_->setFrameShape(QFrame::NoFrame);body->addWidget(messageBody_,1);sourceButton_=button(QStringLiteral("查看来源任务"),"messageSource");sourceButton_->hide();body->addWidget(sourceButton_);connect(sourceButton_,&QPushButton::clicked,this,[this]{if(admin()&&!messageSource_.isEmpty()){navigate("tasks");showTask(messageSource_);}});splitter->addWidget(reading);splitter->setStretchFactor(1,1);splitter->setSizes({250,500});contents->addWidget(splitter,1);
    connect(messages_,&QListWidget::currentItemChanged,this,[this](QListWidgetItem* item,QListWidgetItem*){if(item)loadMessage(QJsonObject::fromVariantMap(item->data(Qt::UserRole).toMap()));});
    auto* bottom=new QHBoxLayout;bottom->addStretch();inboxMore_=button(QStringLiteral("加载更多"),"inboxMore");inboxMore_->setEnabled(false);bottom->addWidget(inboxMore_);connect(inboxMore_,&QPushButton::clicked,this,[this]{loadInbox(true);});contents->addLayout(bottom);layout->addWidget(panel,1);
    inboxSearchTimer_.setSingleShot(true);inboxSearchTimer_.setInterval(280);connect(inboxSearch_,&QLineEdit::textChanged,this,[this]{inboxSearchTimer_.start();});connect(&inboxSearchTimer_,&QTimer::timeout,this,[this]{loadInbox();});return page;
}

QWidget* FluentWindow::buildProfile() {
    auto* content=new QWidget;auto* layout=column(content,0);auto* panel=new Panel(surface_,content);auto* details=column(panel,28);details->addWidget(text(QStringLiteral("当前账号"),22));profileInfo_=text(QString(),16);profileInfo_->setObjectName("profileInfo");details->addWidget(profileInfo_);details->addSpacing(20);
    auto* appearance=button(QStringLiteral("调整我的外观"),"profileAppearance",true);details->addWidget(appearance);connect(appearance,&QPushButton::clicked,this,[this]{navigate("settings");});
    auto* status=button(QStringLiteral("查看服务状态"),"profileHealth");details->addWidget(status);connect(status,&QPushButton::clicked,this,&FluentWindow::showHealth);
    auto* exit=button(QStringLiteral("退出当前账号"),"profileLogout");details->addWidget(exit);connect(exit,&QPushButton::clicked,this,&FluentWindow::logout);layout->addWidget(panel);
    usernamePanel_=new Panel(surface_,content);usernamePanel_->setObjectName("usernamePanel");auto* accountForm=column(usernamePanel_,24);accountForm->addWidget(text(QStringLiteral("修改管理员账号"),22));accountForm->addWidget(text(QStringLiteral("修改用于登录的账号名，需要填写当前密码。保存后使用新账号重新登录。"),12,"muted"));
    accountForm->addWidget(text(QStringLiteral("新账号"),13));newUsername_=edit(usernamePanel_,QStringLiteral("3—32 位，以小写字母开头"),"newUsername");newUsername_->setMaxLength(32);accountForm->addWidget(newUsername_);
    accountForm->addWidget(text(QStringLiteral("当前密码"),13));usernamePassword_=edit(usernamePanel_,QStringLiteral("输入当前账号密码"),"usernamePassword");usernamePassword_->setEchoMode(QLineEdit::Password);usernamePassword_->setMaxLength(512);accountForm->addWidget(usernamePassword_);
    usernameState_=text({},13);usernameState_->setObjectName("usernameState");usernameState_->hide();accountForm->addWidget(usernameState_);changeUsernameButton_=button(QStringLiteral("保存新账号"),"changeUsernameButton",true);accountForm->addWidget(changeUsernameButton_);connect(changeUsernameButton_,&QPushButton::clicked,this,&FluentWindow::changeUsername);connect(usernamePassword_,&QLineEdit::returnPressed,this,&FluentWindow::changeUsername);layout->addWidget(usernamePanel_);usernamePanel_->hide();
    auto* passwordPanel=new Panel(surface_,content);passwordPanel->setObjectName("passwordPanel");auto* security=column(passwordPanel,24);security->addWidget(text(QStringLiteral("修改密码"),22));security->addWidget(text(QStringLiteral("填写原密码验证身份。保存成功后，请用新密码重新登录。"),12,"muted"));
    auto addPassword=[&](const QString& title,const char* name,ElaLineEdit*& field){security->addWidget(text(title,13));field=edit(passwordPanel,title,name);field->setEchoMode(QLineEdit::Password);field->setMaxLength(512);security->addWidget(field);};
    addPassword(QStringLiteral("原密码"),"oldPassword",oldPassword_);addPassword(QStringLiteral("新密码（至少 6 位）"),"newPassword",newPassword_);addPassword(QStringLiteral("确认新密码"),"confirmPassword",confirmPassword_);
    passwordState_=text({},13);passwordState_->setObjectName("passwordState");passwordState_->hide();security->addWidget(passwordState_);changePasswordButton_=button(QStringLiteral("保存新密码"),"changePasswordButton",true);security->addWidget(changePasswordButton_);connect(changePasswordButton_,&QPushButton::clicked,this,&FluentWindow::changePassword);connect(confirmPassword_,&QLineEdit::returnPressed,this,&FluentWindow::changePassword);
    layout->addWidget(passwordPanel);layout->addStretch();auto* page=makeScroll(content);page->setObjectName("profilePage");return page;
}

QWidget* FluentWindow::buildSettings() {
    auto* content=new QWidget;auto* layout=column(content,0);
    runtimePanel_=new Panel(surface_,content);runtimePanel_->setObjectName("runtimeSettings");auto* runtimeForm=column(runtimePanel_,22);
    runtimeForm->addWidget(text(QStringLiteral("窗口与运行"),21));
    auto* closePolicy=text(QStringLiteral("关闭窗口时退出应用，并停止本应用启动的后台服务。"),13);closePolicy->setObjectName("closePolicy");runtimeForm->addWidget(closePolicy);
    store_.settings().remove("runtime/close_behavior");store_.settings().sync();
    runtimeState_=text(QString(),12,"muted");runtimeState_->setObjectName("runtimeState");runtimeForm->addWidget(runtimeState_);
    layout->addWidget(runtimePanel_);runtimePanel_->hide();
    auto* theme=new Panel(surface_,content);auto* themeForm=column(theme,22);themeForm->addWidget(text(QStringLiteral("主题与背景"),21));
    themeChoice_=choices("themeChoice",{{QStringLiteral("浅色"),"light"},{QStringLiteral("深色"),"dark"},{QStringLiteral("跟随系统"),"system"}});pairRow(themeForm,QStringLiteral("界面主题"),themeChoice_);
    backgroundChoice_=choices("backgroundChoice",{{QStringLiteral("清晰纯色"),"none"},{QStringLiteral("雾色山谷"),"mist"},{QStringLiteral("暮色山峰"),"dusk"},{QStringLiteral("极光海岸"),"aurora"},{QStringLiteral("我的图片"),"custom"}});pairRow(themeForm,QStringLiteral("桌面背景"),backgroundChoice_);
    auto* choose=button(QStringLiteral("选择本地图片…"),"importBackground");themeForm->addWidget(choose);connect(choose,&QPushButton::clicked,this,&FluentWindow::chooseBackground);
    backgroundState_=text(QStringLiteral("支持 PNG、JPEG、WebP，最大 10 MB。图片只用于当前应用。"),12,"muted");backgroundState_->setObjectName("backgroundState");themeForm->addWidget(backgroundState_);
    fitChoice_=choices("backgroundFit",{{QStringLiteral("填充窗口"),"cover"},{QStringLiteral("完整适应"),"contain"}});pairRow(themeForm,QStringLiteral("图片显示"),fitChoice_);
    auto* mask=new QHBoxLayout;mask->addWidget(text(QStringLiteral("背景遮罩")),1);maskSlider_=new QSlider(Qt::Horizontal);maskSlider_->setObjectName("backgroundMask");maskSlider_->setRange(0,55);mask->addWidget(maskSlider_,2);maskValue_=text(QString(),12,"muted");maskValue_->setFixedWidth(48);mask->addWidget(maskValue_);themeForm->addLayout(mask);layout->addWidget(theme);
    auto* materials=new Panel(surface_,content);auto* material=column(materials,22);material->addWidget(text(QStringLiteral("面板与磨砂"),21));materialChoice_=choices("materialChoice",{{QStringLiteral("清晰纯色"),"plain"},{QStringLiteral("磨砂透明"),"glass"},{QStringLiteral("柔和磨砂"),"soft"}});pairRow(material,QStringLiteral("面板风格"),materialChoice_);
    auto slider=[&](const QString& title,const char* name,int low,int high,QSlider*& target,QLabel*& value){auto* row=new QHBoxLayout;row->addWidget(text(title),1);target=new QSlider(Qt::Horizontal);target->setObjectName(name);target->setRange(low,high);row->addWidget(target,2);value=text(QString(),12,"muted");value->setFixedWidth(48);row->addWidget(value);material->addLayout(row);};
    slider(QStringLiteral("面板不透明度"),"panelOpacity",65,100,opacitySlider_,opacityValue_);slider(QStringLiteral("背景模糊"),"backgroundBlur",0,32,blurSlider_,blurValue_);material->addWidget(text(QStringLiteral("磨砂只处理面板背景，文字和操作按钮保持清晰。"),12,"muted"));layout->addWidget(materials);
    auto* behavior=new Panel(surface_,content);auto* behaviorForm=column(behavior,22);behaviorForm->addWidget(text(QStringLiteral("显示与交互"),21));animationChoice_=new ElaToggleSwitch;animationChoice_->setObjectName("animationChoice");pairRow(behaviorForm,QStringLiteral("页面与详情动画"),animationChoice_);compactChoice_=new ElaToggleSwitch;compactChoice_->setObjectName("compactChoice");pairRow(behaviorForm,QStringLiteral("紧凑列表"),compactChoice_);behaviorForm->addWidget(text(QStringLiteral("关闭动画或系统减少动画时，页面直接切换。关闭窗口会结束桌面程序，独立启动的通知服务继续运行。"),12,"muted"));
    auto* reset=button(QStringLiteral("恢复我的默认外观"),"resetAppearance");behaviorForm->addWidget(reset);connect(reset,&QPushButton::clicked,this,&FluentWindow::resetAppearance);layout->addWidget(behavior);
    auto change=[this]{if(settingsSync_)return;appearance_.theme=themeChoice_->currentData().toString();appearance_.background=backgroundChoice_->currentData().toString();appearance_.material=materialChoice_->currentData().toString();appearance_.fit=fitChoice_->currentData().toString();appearance_.opacity=opacitySlider_->value();appearance_.blur=blurSlider_->value();appearance_.mask=maskSlider_->value();appearance_.animations=animationChoice_->getIsToggled();appearance_.compact=compactChoice_->getIsToggled();applyAppearance();};
    for(auto* item:{themeChoice_,backgroundChoice_,materialChoice_,fitChoice_})connect(item,QOverload<int>::of(&QComboBox::currentIndexChanged),this,[change](int){change();});
    for(auto* item:{opacitySlider_,blurSlider_,maskSlider_})connect(item,&QSlider::valueChanged,this,[change](int){change();});
    connect(animationChoice_,&ElaToggleSwitch::toggled,this,[change](bool){change();});connect(compactChoice_,&ElaToggleSwitch::toggled,this,[change](bool){change();});
    auto* page=makeScroll(content);page->setObjectName("settingsPage");return page;
}

void FluentWindow::buildDrawer() {
    detailOverlay_=new QWidget(surface_);detailOverlay_->setObjectName("detailOverlay");detailOverlay_->setStyleSheet("QWidget#detailOverlay{background:rgba(10,20,35,45);}");detailOverlay_->installEventFilter(this);detailOverlay_->hide();
    drawer_=new Panel(surface_,detailOverlay_);drawer_->setObjectName("taskDrawer");auto* root=column(drawer_,18);
    auto* top=new QHBoxLayout;top->addWidget(text(QStringLiteral("通知详情"),17),1);auto* close=button(QStringLiteral("关闭"),"closeTask");top->addWidget(close);connect(close,&QPushButton::clicked,this,&FluentWindow::closeDrawer);root->addLayout(top);
    auto* content=new QWidget;auto* layout=column(content,4);detailTitle_=text(QString(),24);detailTitle_->setObjectName("detailTitle");layout->addWidget(detailTitle_);detailMeta_=text(QString(),12,"muted");layout->addWidget(detailMeta_);
    detailBody_=new QPlainTextEdit;detailBody_->setObjectName("detailBody");detailBody_->setReadOnly(true);detailBody_->setMinimumHeight(110);detailBody_->setMaximumHeight(190);layout->addWidget(detailBody_);
    layout->addWidget(text(QStringLiteral("接收玩家"),15));detailTargets_=text(QString(),13,"muted");layout->addWidget(detailTargets_);layout->addWidget(text(QStringLiteral("执行记录"),15));detailEvents_=text(QString(),12,"muted");detailEvents_->setObjectName("detailEvents");layout->addWidget(detailEvents_);layout->addStretch();root->addWidget(makeScroll(content),1);
    detailState_=text(QString(),13,"muted");detailState_->setObjectName("detailState");root->addWidget(detailState_);cancelButton_=button(QStringLiteral("取消待发送通知"),"cancelTask");root->addWidget(cancelButton_);connect(cancelButton_,&QPushButton::clicked,this,&FluentWindow::cancelTask);
}
} // namespace gamenotify::desktop
