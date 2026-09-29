#pragma once
#include "client/notice_client.h"
#include "desktop/appearance.h"
#include "desktop/ui_widgets.h"
#include <ElaWidget.h>
#include <QHash>
#include <QJsonArray>
#include <QMap>
#include <QPointer>
#include <functional>
#include <optional>

class ElaPushButton;
class ElaLineEdit;
class ElaComboBox;
class ElaRadioButton;
class ElaToggleSwitch;
class ElaTableView;
class QLabel;
class QPlainTextEdit;
class QDateTimeEdit;
class QStandardItemModel;
class QListWidget;
class QDialog;
class QSlider;
class QScrollArea;
class QPropertyAnimation;
class QStackedWidget;

namespace gamenotify::desktop {
class FluentWindow : public ElaWidget {
    Q_OBJECT
public:
    explicit FluentWindow(QWidget* parent = nullptr);
    ~FluentWindow() override;
    void connectToServer(quint16 port = 45832);
    bool navigate(const QString& route);
    bool importBackground(const QString& path);
    QJsonObject account() const { return client_.account(); }
    void enableManagedRuntime(std::function<void()> reconnect, std::function<void()> close);
    void setLaunchStatus(const QString& text, bool error = false);
    void setRetryAvailable(bool available);
signals:
    void connectionLost();
    void connectionReady();
    void connectionRejected(const QString& message);
protected:
    void resizeEvent(QResizeEvent*) override;
    void closeEvent(QCloseEvent*) override;
    bool eventFilter(QObject*, QEvent*) override;
private:
    using Handler = std::function<void(const QJsonObject&)>;
    struct Recovery { QString accountId, requestId, fingerprint; QJsonObject data; QMap<QString,QString> players; bool immediate = false; };
    void buildUi();
    QWidget* buildLogin(); QWidget* buildTasks(); QWidget* buildCreate(); QWidget* buildInbox(); QWidget* buildProfile(); QWidget* buildSettings();
    void buildDrawer();
    void wireClient(); void login(); void logout(); void clearPrivate(const QString& reason);
    void refreshAccountActions(); void setAccountForm(int index);
    void registerPlayer(); void changeUsername(); void changePassword(); void resetAccountActions();
    QString sendGuest(const QString& op, const QJsonObject& data, Handler handler);
    QString send(const QString& op, const QJsonObject& data, Handler handler, const QString& requestId = {});
    void handleResponse(const QString& op, const QJsonObject& response);
    void loadTasks(bool more = false, bool quiet = false); void loadStats(); void loadInbox(bool more = false, bool quiet = false);
    void loadMessage(const QJsonObject& message); void showTask(const QString& id); void fillTask(const QJsonObject& data);
    void closeDrawer(); void cancelTask(); void createNotice(); void clearDraft(); void updatePreview(); void renderTargets(); void choosePlayers(bool single = false);
    void showHealth(); void refreshHealth();
    void applyAppearance(bool save = true); void syncSettings(); void resetAppearance(); void chooseBackground();
    void setBanner(QLabel* label, const QString& text, bool error = false); void notify(const QString& text, bool error = false);
    QString failureMessage(const QJsonObject& response) const;
    bool admin() const { return account().value("role").toString() == "admin"; }
    bool animate() const { return appearance_.animations && systemAnimations(); }
    void updateConnection(const QString& text, bool available);
    void updateProfile();

    client::NoticeClient client_;
    AppearanceStore store_;
    Appearance appearance_;
    std::function<void()> managedReconnect_, managedClose_;
    QWidget* runtimePanel_ = nullptr;
    QLabel* runtimeState_ = nullptr;
    QJsonObject profile_;
    QHash<QString,Handler> jobs_;
    quint16 port_ = 45832;
    bool verifiedServer_ = false, loginBusy_ = false, createBusy_ = false, tasksBusy_ = false, inboxBusy_ = false, settingsSync_ = false;
    bool dark_ = false, appearanceApplied_ = false;
    bool accountFlows_ = false, accountBusy_ = false, changeBusy_ = false;
    bool connecting_ = false;
    QString route_ = "login", tasksCursor_, inboxCursor_, diagnosticPlayer_, currentTask_, currentMessage_, messageSource_, draftRequestId_, submittedFingerprint_;
    QJsonObject submittedData_;
    QMap<QString,QString> selectedPlayers_;
    std::optional<Recovery> recovery_;
    quint64 tasksEpoch_=0,inboxEpoch_=0,messageEpoch_=0,detailEpoch_=0,playersEpoch_=0,toastEpoch_=0;
    int taskPages_=1;
    QTimer refreshTimer_, systemTimer_, searchTimer_, inboxSearchTimer_;

    BackgroundSurface* surface_ = nullptr;
    QWidget* sidebar_ = nullptr; QWidget* workspace_ = nullptr;
    AnimatedStack* pages_ = nullptr;
    QMap<QString,QWidget*> pageMap_;
    QMap<QString,ElaPushButton*> navigation_;
    QLabel* identity_ = nullptr; QLabel* sidebarStatus_ = nullptr;
    QLabel* heading_ = nullptr; QLabel* subtitle_ = nullptr; ElaPushButton* healthButton_ = nullptr;
    QLabel* footer_ = nullptr;
    ElaPushButton* logoutButton_ = nullptr;

    ElaLineEdit* username_ = nullptr; ElaLineEdit* password_ = nullptr;
    ElaPushButton* loginButton_ = nullptr; QLabel* loginStatus_ = nullptr; QLabel* loginError_ = nullptr;
    ElaToggleSwitch* showPassword_ = nullptr;
    QStackedWidget* accountForms_ = nullptr;
    ElaPushButton* registerEntry_ = nullptr;
    ElaPushButton* retryConnection_ = nullptr;
    ElaLineEdit* registerUsername_ = nullptr; ElaLineEdit* registerName_ = nullptr;
    ElaLineEdit* registerPassword_ = nullptr; ElaLineEdit* registerConfirm_ = nullptr;
    ElaPushButton* registerSubmit_ = nullptr; ElaPushButton* registerBack_ = nullptr; QLabel* registerState_ = nullptr;
    QWidget* usernamePanel_ = nullptr;
    ElaLineEdit* newUsername_ = nullptr; ElaLineEdit* usernamePassword_ = nullptr;
    ElaPushButton* changeUsernameButton_ = nullptr; QLabel* usernameState_ = nullptr;
    ElaLineEdit* oldPassword_ = nullptr; ElaLineEdit* newPassword_ = nullptr; ElaLineEdit* confirmPassword_ = nullptr;
    ElaPushButton* changePasswordButton_ = nullptr; QLabel* passwordState_ = nullptr;

    ElaLineEdit* taskSearch_ = nullptr; ElaComboBox* taskFilter_ = nullptr; ElaTableView* tasks_ = nullptr;
    QStandardItemModel* taskModel_ = nullptr; QLabel* tasksState_ = nullptr; QLabel* tasksCount_ = nullptr;
    ElaPushButton* tasksMore_ = nullptr; ElaPushButton* taskRefresh_ = nullptr;
    QMap<QString,ElaPushButton*> stats_;

    ElaLineEdit* title_ = nullptr; QPlainTextEdit* body_ = nullptr; QDateTimeEdit* executeAt_ = nullptr;
    ElaRadioButton* immediate_ = nullptr; ElaRadioButton* scheduled_ = nullptr;
    QWidget* targets_ = nullptr; QLabel* targetCount_ = nullptr; QLabel* titleCount_ = nullptr; QLabel* bodyCount_ = nullptr;
    QLabel* createState_ = nullptr; ElaPushButton* createButton_ = nullptr;
    QLabel* previewTitle_ = nullptr; QLabel* previewBody_ = nullptr; QLabel* previewTime_ = nullptr; QLabel* previewTargets_ = nullptr;

    QWidget* diagnosticRow_ = nullptr; ElaLineEdit* diagnosticName_ = nullptr;
    ElaLineEdit* inboxSearch_ = nullptr; QListWidget* messages_ = nullptr; QLabel* inboxState_ = nullptr; QLabel* inboxCount_ = nullptr; QLabel* welcome_ = nullptr;
    ElaPushButton* inboxMore_ = nullptr; ElaPushButton* inboxRefresh_ = nullptr;
    QLabel* messageTitle_ = nullptr; QLabel* messageDate_ = nullptr; QPlainTextEdit* messageBody_ = nullptr; ElaPushButton* sourceButton_ = nullptr;

    QLabel* profileInfo_ = nullptr;
    ElaComboBox* themeChoice_ = nullptr; ElaComboBox* backgroundChoice_ = nullptr; ElaComboBox* materialChoice_ = nullptr; ElaComboBox* fitChoice_ = nullptr;
    QSlider* opacitySlider_ = nullptr; QSlider* blurSlider_ = nullptr; QSlider* maskSlider_ = nullptr;
    QLabel* opacityValue_ = nullptr; QLabel* blurValue_ = nullptr; QLabel* maskValue_ = nullptr; QLabel* backgroundState_ = nullptr;
    ElaToggleSwitch* animationChoice_ = nullptr; ElaToggleSwitch* compactChoice_ = nullptr;

    QWidget* detailOverlay_ = nullptr; Panel* drawer_ = nullptr;
    QLabel* detailTitle_ = nullptr; QLabel* detailMeta_ = nullptr; QPlainTextEdit* detailBody_ = nullptr; QLabel* detailTargets_ = nullptr; QLabel* detailEvents_ = nullptr;
    ElaPushButton* cancelButton_ = nullptr; QLabel* detailState_ = nullptr;
    QPointer<QDialog> playerDialog_, healthDialog_;
    QPointer<QPropertyAnimation> drawerAnimation_;
    QLabel* healthText_ = nullptr;
};
} // namespace gamenotify::desktop
