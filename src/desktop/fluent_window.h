#pragma once
#include "client/notice_client.h"
#include "desktop/appearance.h"
#include "desktop/creation_journal.h"
#include "desktop/ui_widgets.h"
#include <ElaWidget.h>
#include <QHash>
#include <QJsonArray>
#include <QMap>
#include <QPointer>
#include <QTimeZone>
#include <functional>
#include <optional>

class QPushButton;
class QLineEdit;
class QComboBox;
class QRadioButton;
class ElaToggleSwitch;
class QTableView;
class QLabel;
class QPlainTextEdit;
class QDateTimeEdit;
class QStandardItemModel;
class QListWidget;
class QDialog;
class QSlider;
class QTableWidget;
class QTabWidget;
class QTextEdit;
class QCheckBox;
class QStackedWidget;
class QScreen;
class QShowEvent;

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
    void closeEvent(QCloseEvent*) override;
    void showEvent(QShowEvent*) override;
private:
    using Handler = std::function<void(const QJsonObject&)>;
    void buildUi();
    void fitToWorkArea(QScreen* display, bool center);
    QWidget* buildLogin(); QWidget* buildTasks(); QWidget* buildCreate(); QWidget* buildInbox(); QWidget* buildProfile(); QWidget* buildSettings();
    QWidget* buildTaskDetails();
    QWidget* buildDeliveryRecords();
    void wireClient(); void login(); void logout();
    void clearPrivate(client::SessionEnd reason, const QString& message);
    void refreshAccountActions(); void setAccountForm(int index);
    void registerPlayer();
    void changeUsername();
    void changePassword();
    void resetAccountActions();
    void setCredentialChangeBusy(bool busy);
    QString send(const QString& op, const QJsonObject& data, Handler handler, const QString& requestId = {});
    void handleResponse(const QString& op, const QJsonObject& response);
    void loadTasks(bool more = false, bool quiet = false);
    void loadStats();
    void loadInbox(bool more = false, bool quiet = false);
    void loadMessage(const QJsonObject& message);
    void clearMessageSelection();
    void showTask(const QString& id);
    void fillTask(const QJsonObject& data);
    void clearTaskSelection(); void cancelTask(); void createNotice(); void clearDraft(); void discardDraft();
    void restoreCreation(bool next = false);
    void checkCreation();
    void finishCreation(const CreationAttempt& attempt, const QString& noticeId);
    void updateRecoveryActions();
    void setCreateBusy(bool busy);
    void setScheduledTime(const QDateTime& utc);
    void updateScheduleChoices(const QDateTime& preferred = {});
    QDateTime scheduledUtc() const;
    bool confirm(const QString& title, const QString& message, const char* name);
    void updatePreview(); void renderTargets(); void choosePlayers(bool single = false);
    void showHealth(); void refreshHealth();
    void loadDeliveryRecords(bool more = false);
    void loadDeliveryRecord(const QString& id);
    void clearDiagnostics();
    void applyAppearance(bool save = true); void syncSettings(); void resetAppearance(); void chooseBackground();
    void applyPalette();
    void updateNavigation();
    void setBanner(QLabel* label, const QString& text, bool error = false); void notify(const QString& text, bool error = false);
    QString failureMessage(const QJsonObject& response) const;
    bool admin() const { return account().value("role").toString() == "admin"; }
    bool animate() const { return appearance_.animations && systemAnimations(); }
    void updateConnection(const QString& text, bool available);
    void updateProfile();

    client::NoticeClient client_;
    AppearanceStore store_;
    CreationJournal journal_;
    Appearance appearance_;
    std::optional<QPalette> contrastPalette_;
    std::function<void()> managedReconnect_, managedClose_;
    QWidget* runtimePanel_ = nullptr;
    QLabel* runtimeState_ = nullptr;
    QHash<QString,Handler> jobs_;
    quint16 port_ = 45832;
    bool verifiedServer_ = false, loginBusy_ = false, createBusy_ = false, tasksBusy_ = false, inboxBusy_ = false, settingsSync_ = false;
    bool dark_ = false, appearanceApplied_ = false;
    bool accountFlows_ = false, accountBusy_ = false, changeBusy_ = false;
    bool connecting_ = false;
    bool createInputInvalid_ = false;
    QString route_ = "login", tasksCursor_, inboxCursor_, diagnosticPlayer_, currentTask_, currentMessage_, messageSource_;
    QJsonObject tasksQuery_, inboxQuery_;
    QMap<QString,QString> selectedPlayers_;
    std::optional<CreationAttempt> pendingCreation_;
    QString legacyCreationAccount_;
    quint16 legacyCreationPort_ = 0;
    int recoverableCount_ = 0;
    bool journalUnreadable_ = false;
    QTimeZone schedulingZone_;
    QVector<QDateTime> scheduleChoices_;
    quint64 tasksEpoch_ = 0, inboxEpoch_ = 0, messageEpoch_ = 0, detailEpoch_ = 0;
    int taskPages_=1;
    QString taskStatus_ = "all";
    QTimer refreshTimer_, systemTimer_, searchTimer_, inboxSearchTimer_, statusMessageTimer_;

    BackgroundSurface* surface_ = nullptr;
    QWidget* sidebar_ = nullptr; QWidget* workspace_ = nullptr;
    AnimatedStack* pages_ = nullptr;
    QMap<QString,QWidget*> pageMap_;
    QMap<QString,QPushButton*> navigation_;
    QLabel* identity_ = nullptr;
    QLabel* heading_ = nullptr; QPushButton* healthButton_ = nullptr;
    QWidget* accountTabs_ = nullptr;
    QPushButton* accountTab_ = nullptr;
    QPushButton* appearanceTab_ = nullptr;
    QPushButton* themeShortcut_ = nullptr;
    QLabel* footer_ = nullptr;
    QPushButton* logoutButton_ = nullptr;

    QLineEdit* username_ = nullptr; QLineEdit* password_ = nullptr;
    QPushButton* loginButton_ = nullptr; QLabel* loginStatus_ = nullptr; QLabel* loginError_ = nullptr;
    QCheckBox* showPassword_ = nullptr;
    QStackedWidget* accountForms_ = nullptr;
    QPushButton* registerEntry_ = nullptr;
    QPushButton* retryConnection_ = nullptr;
    QLineEdit* registerUsername_ = nullptr; QLineEdit* registerName_ = nullptr;
    QLineEdit* registerPassword_ = nullptr; QLineEdit* registerConfirm_ = nullptr;
    QPushButton* registerSubmit_ = nullptr; QPushButton* registerBack_ = nullptr; QLabel* registerState_ = nullptr;
    QWidget* usernamePanel_ = nullptr;
    QLineEdit* newUsername_ = nullptr; QLineEdit* usernamePassword_ = nullptr;
    QPushButton* changeUsernameButton_ = nullptr; QLabel* usernameState_ = nullptr;
    QLineEdit* oldPassword_ = nullptr; QLineEdit* newPassword_ = nullptr; QLineEdit* confirmPassword_ = nullptr;
    QPushButton* changePasswordButton_ = nullptr; QLabel* passwordState_ = nullptr;

    QLineEdit* taskSearch_ = nullptr; QTableView* tasks_ = nullptr;
    QStandardItemModel* taskModel_ = nullptr; QLabel* tasksState_ = nullptr; QLabel* tasksCount_ = nullptr;
    QPushButton* tasksMore_ = nullptr; QPushButton* taskRefresh_ = nullptr;
    QMap<QString,QPushButton*> stats_;

    QLineEdit* title_ = nullptr; QPlainTextEdit* body_ = nullptr; QDateTimeEdit* executeAt_ = nullptr;
    QRadioButton* immediate_ = nullptr; QRadioButton* scheduled_ = nullptr;
    QComboBox* scheduleOffset_ = nullptr;
    QLabel* scheduleZone_ = nullptr;
    QWidget* targets_ = nullptr; QLabel* targetCount_ = nullptr; QLabel* titleCount_ = nullptr; QLabel* bodyCount_ = nullptr;
    QLabel* createState_ = nullptr; QPushButton* createButton_ = nullptr;
    QPushButton* recoverCreationButton_ = nullptr;
    QPushButton* checkCreationButton_ = nullptr;
    QLabel* previewTitle_ = nullptr; QPlainTextEdit* previewBody_ = nullptr;
    QLabel* previewTime_ = nullptr; QLabel* previewTargets_ = nullptr;

    QWidget* diagnosticRow_ = nullptr; QLineEdit* diagnosticName_ = nullptr;
    QLineEdit* inboxSearch_ = nullptr; QListWidget* messages_ = nullptr; QLabel* inboxState_ = nullptr; QLabel* inboxCount_ = nullptr;
    QPushButton* inboxMore_ = nullptr; QPushButton* inboxRefresh_ = nullptr;
    QLabel* messageTitle_ = nullptr; QLabel* messageDate_ = nullptr; QTextEdit* messageBody_ = nullptr; QPushButton* sourceButton_ = nullptr;

    QWidget* diagnosticsHealth_ = nullptr;
    QLabel* diagnosticsService_ = nullptr;
    QLabel* diagnosticsDatabase_ = nullptr;
    QLabel* diagnosticsMode_ = nullptr;
    QLabel* diagnosticsPending_ = nullptr;
    QLabel* diagnosticsChecked_ = nullptr;
    QTabWidget* inboxTabs_ = nullptr;
    QTableWidget* deliveryRecords_ = nullptr;
    QComboBox* deliveryFilter_ = nullptr;
    QPushButton* deliveryMore_ = nullptr;
    QPushButton* deliverySource_ = nullptr;
    QLabel* deliveryState_ = nullptr;
    QLabel* deliveryTitle_ = nullptr;
    QPlainTextEdit* deliveryTimeline_ = nullptr;
    QString deliveryPageCursor_, deliveryNoticeId_;
    quint64 deliveryPageEpoch_ = 0, deliveryDetailEpoch_ = 0;
    bool healthBusy_ = false, deliveryBusy_ = false;

    QLabel* profileInfo_ = nullptr;
    QComboBox* themeChoice_ = nullptr; QComboBox* backgroundChoice_ = nullptr; QComboBox* materialChoice_ = nullptr; QComboBox* fitChoice_ = nullptr;
    QSlider* opacitySlider_ = nullptr; QSlider* blurSlider_ = nullptr; QSlider* maskSlider_ = nullptr;
    QLabel* opacityValue_ = nullptr; QLabel* blurValue_ = nullptr; QLabel* maskValue_ = nullptr; QLabel* backgroundState_ = nullptr;
    ElaToggleSwitch* animationChoice_ = nullptr; ElaToggleSwitch* compactChoice_ = nullptr;

    QWidget* taskDetails_ = nullptr;
    QLabel* detailPlaceholder_ = nullptr;
    QLabel* detailTitle_ = nullptr; QLabel* detailMeta_ = nullptr; QPlainTextEdit* detailBody_ = nullptr; QLabel* detailTargets_ = nullptr; QLabel* detailEvents_ = nullptr;
    QPushButton* cancelButton_ = nullptr; QLabel* detailState_ = nullptr;
    QPointer<QDialog> playerDialog_, healthDialog_;
    QLabel* healthText_ = nullptr;
};
} // namespace gamenotify::desktop
