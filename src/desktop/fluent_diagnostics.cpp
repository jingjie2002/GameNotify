#include "desktop/fluent_window.h"
#include <QComboBox.h>
#include <QPushButton.h>
#include <QLabel>
#include <QPlainTextEdit>
#include <QSignalBlocker>
#include <QTableWidget>

namespace gamenotify::desktop {

void FluentWindow::loadDeliveryRecords(bool more) {
    if (!admin() || (more && (deliveryBusy_ || deliveryPageCursor_.isEmpty()))) return;
    const auto epoch = ++deliveryPageEpoch_;
    const auto selectedId = deliveryNoticeId_;
    deliveryBusy_ = true;
    deliveryMore_->setEnabled(false);
    QJsonObject query{{"limit", 30}, {"summary_only", true}};
    const auto status = deliveryFilter_->currentData().toString();
    if (status != "all") query.insert("status", status);
    if (more) {
        query.insert("before_id", deliveryPageCursor_);
    } else {
        deliveryPageCursor_.clear();
        ++deliveryDetailEpoch_;
        deliveryNoticeId_.clear();
        deliveryTitle_->clear();
        deliveryTimeline_->clear();
        deliverySource_->setEnabled(false);
        const QSignalBlocker blocked(deliveryRecords_);
        deliveryRecords_->setRowCount(0);
    }
    setBanner(deliveryState_, QStringLiteral("正在读取投递记录…"));
    send("list_notices", query, [this, epoch, more, selectedId](const QJsonObject& response) {
        if (epoch != deliveryPageEpoch_) return;
        deliveryBusy_ = false;
        if (!response.value("ok").toBool()) {
            setBanner(deliveryState_, failureMessage(response), true);
            deliveryMore_->setEnabled(!deliveryPageCursor_.isEmpty());
            return;
        }
        const auto result = response.value("data").toObject();
        int selected = 0;
        {
            const QSignalBlocker blocked(deliveryRecords_);
            for (const auto& value : result.value("notices").toArray()) {
                const auto notice = value.toObject();
                const int row = deliveryRecords_->rowCount();
                deliveryRecords_->insertRow(row);
                const auto id = notice.value("id").toString();
                const auto time = localDate(notice.value("execute_at_utc").toString());
                const auto title = notice.value("title").toString().simplified();
                auto* dateCell = new QTableWidgetItem(time.mid(5));
                dateCell->setToolTip(time);
                auto* taskCell = new QTableWidgetItem(title);
                taskCell->setData(Qt::UserRole, id);
                taskCell->setToolTip((title + " · #" + id).toHtmlEscaped());
                auto* resultCell = new QTableWidgetItem(statusText(notice.value("status").toString()));
                resultCell->setToolTip(noticeErrorText(notice.value("last_error").toString()).toHtmlEscaped());
                deliveryRecords_->setItem(row, 0, dateCell);
                deliveryRecords_->setItem(row, 1, taskCell);
                deliveryRecords_->setItem(row, 2, resultCell);
                if (id == selectedId) selected = row;
            }
        }
        deliveryPageCursor_ = result.value("next_before_id").toString();
        deliveryMore_->setEnabled(!deliveryPageCursor_.isEmpty());
        if (deliveryRecords_->rowCount() == 0) {
            setBanner(deliveryState_, QStringLiteral("暂无符合条件的投递记录。"));
            return;
        }
        setBanner(deliveryState_, {});
        if (!more) deliveryRecords_->selectRow(selected);
    });
}

void FluentWindow::loadDeliveryRecord(const QString& id) {
    if (!admin() || id.isEmpty()) return;
    deliveryNoticeId_ = id;
    const auto epoch = ++deliveryDetailEpoch_;
    deliveryTitle_->setText(QStringLiteral("任务 #") + id);
    deliveryTimeline_->setPlainText(QStringLiteral("正在读取处理记录…"));
    deliverySource_->setEnabled(true);
    send("get_notice", {{"notice_id", id}}, [this, id, epoch](const QJsonObject& response) {
        if (epoch != deliveryDetailEpoch_) return;
        if (!response.value("ok").toBool()) {
            deliveryTimeline_->setPlainText(failureMessage(response));
            return;
        }
        const auto notice = response.value("data").toObject();
        deliveryTitle_->setText(notice.value("title").toString());
        auto details = QStringLiteral("任务 #%1 · %2 · %3 位接收玩家")
            .arg(id, statusText(notice.value("status").toString()))
            .arg(notice.value("target_count").toInt());
        const auto error = noticeErrorText(notice.value("last_error").toString());
        if (!error.isEmpty()) details += "\n" + error;
        details += "\n\n" + noticeTimeline(notice.value("events").toArray());
        deliveryTimeline_->setPlainText(details);
    });
}

void FluentWindow::clearDiagnostics() {
    ++deliveryPageEpoch_;
    ++deliveryDetailEpoch_;
    healthBusy_ = deliveryBusy_ = false;
    deliveryNoticeId_.clear();
    deliveryPageCursor_.clear();
    const QSignalBlocker filterSignals(deliveryFilter_);
    const QSignalBlocker tableSignals(deliveryRecords_);
    deliveryFilter_->setCurrentIndex(0);
    deliveryRecords_->setRowCount(0);
    deliveryMore_->setEnabled(false);
    deliverySource_->setEnabled(false);
    deliveryTitle_->clear();
    deliveryTimeline_->clear();
    setBanner(deliveryState_, {});
    diagnosticsService_->setText(QStringLiteral("待检查"));
    diagnosticsDatabase_->setText(QStringLiteral("待检查"));
    diagnosticsMode_->setText(QStringLiteral("待检查"));
    diagnosticsPending_->setText(QStringLiteral("—"));
    diagnosticsChecked_->clear();
}
} // namespace gamenotify::desktop
