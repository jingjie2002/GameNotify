#pragma once

#include "client/notice_client.h"

#include <QHash>
#include <QJsonObject>
#include <QTcpSocket>
#include <QWidget>

class QDateTimeEdit;
class QComboBox;
class QTabWidget;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;
class QSpinBox;
class QTableWidget;

namespace gamenotify::desktop {

class DesktopWindow : public QWidget {
public:
    explicit DesktopWindow(QWidget* parent = nullptr);
    ~DesktopWindow() override;
    void connectToServer(quint16 port = 45832);
    bool login(const QString& username, const QString& password, const QString& role = {});

private:
    void buildUi();
    void setStatus(const QString& message, bool error = false);
    bool sendRequest(const QString& op, const QJsonObject& data,
                     const QString& requestId = {});
    void clearPrivateData();
    void handleResponse(const QString& op, const QJsonObject& response);
    void createNotice();
    void requestNotice(const QString& op);
    void requestNotices(bool more);
    void requestInbox(bool more);
    void showNotice(const QJsonObject& notice);

    client::NoticeClient client_;
    QString listCursor_;
    QString inboxCursor_;
    QString inboxPlayer_;
    bool listBusy_ = false;
    bool inboxBusy_ = false;
    bool listMorePending_ = false;
    bool inboxMorePending_ = false;

    QLabel* status_ = nullptr;
    QLabel* identity_ = nullptr;
    QLineEdit* username_ = nullptr;
    QLineEdit* password_ = nullptr;
    QComboBox* role_ = nullptr;
    QTabWidget* tabs_ = nullptr;
    QSpinBox* port_ = nullptr;
    QLineEdit* requestId_ = nullptr;
    QLineEdit* title_ = nullptr;
    QPlainTextEdit* body_ = nullptr;
    QDateTimeEdit* executeAt_ = nullptr;
    QLineEdit* players_ = nullptr;
    QTableWidget* notices_ = nullptr;
    QPushButton* noticesMore_ = nullptr;
    QLineEdit* noticeId_ = nullptr;
    QPlainTextEdit* detail_ = nullptr;
    QLineEdit* playerId_ = nullptr;
    QTableWidget* inbox_ = nullptr;
    QPushButton* inboxMore_ = nullptr;
    QPlainTextEdit* messageBody_ = nullptr;
};

}  // namespace gamenotify::desktop
