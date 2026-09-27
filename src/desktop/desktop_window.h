#pragma once

#include "protocol/frame.h"

#include <QHash>
#include <QJsonObject>
#include <QTcpSocket>
#include <QWidget>

class QDateTimeEdit;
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

private:
    void buildUi();
    void setStatus(const QString& message, bool error = false);
    bool sendRequest(const QString& op, const QJsonObject& data,
                     const QString& requestId = {});
    void readResponses();
    void handleResponse(const QJsonObject& response);
    void createNotice();
    void requestNotice(const QString& op);
    void requestNotices(bool more);
    void requestInbox(bool more);
    void showNotice(const QJsonObject& notice);

    QTcpSocket socket_;
    protocol::FrameDecoder decoder_;
    QHash<QString, QString> pending_;
    QString listCursor_;
    QString inboxCursor_;
    QString inboxPlayer_;
    bool listBusy_ = false;
    bool inboxBusy_ = false;
    bool listMorePending_ = false;
    bool inboxMorePending_ = false;

    QLabel* status_ = nullptr;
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
