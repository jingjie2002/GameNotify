#include "desktop/fluent_window.h"

#include "business/scheduled_time.h"

#include <QComboBox.h>
#include <QLineEdit.h>
#include <QPushButton.h>
#include <QRadioButton.h>
#include <QDateTimeEdit>
#include <QGridLayout>
#include <QLabel>
#include <QPlainTextEdit>
#include <QSignalBlocker>
#include <QStyle>
#include <QUuid>

#include <algorithm>
#include <cstdlib>

namespace gamenotify::desktop {
namespace {

bool matchesDraft(const CreationAttempt& attempt, const QJsonObject& data, bool immediate) {
    if (attempt.immediate != immediate) return false;
    auto original = attempt.data;
    if (immediate) original["execute_at"] = data.value("execute_at");
    return original == data;
}

bool positiveNoticeId(const QString& value) {
    bool ok = false;
    const auto id = value.toULongLong(&ok);
    return ok && id > 0;
}

QString utcOffset(int seconds) {
    const auto minutes = std::abs(seconds) / 60;
    return QStringLiteral("UTC%1%2:%3").arg(QLatin1Char(seconds < 0 ? '-' : '+'))
        .arg(minutes / 60, 2, 10, QLatin1Char('0')).arg(minutes % 60, 2, 10, QLatin1Char('0'));
}

}  // namespace

void FluentWindow::updatePreview() {
    if (createInputInvalid_) {
        createInputInvalid_ = false;
        setBanner(createState_, {});
    }
    const auto title = title_->text();
    const auto body = body_->toPlainText();
    const auto characters = title.toUcs4().size();
    const auto bytes = body.toUtf8().size();
    titleCount_->setText(QString::number(characters) + " / 120");
    bodyCount_->setText(QString::number(bytes) + QStringLiteral(" / 4096 字节"));
    titleCount_->setProperty("severity", characters > 120 ? "error" : "muted");
    bodyCount_->setProperty("severity", bytes > 4096 ? "error" : "muted");
    for (auto* count : {titleCount_, bodyCount_}) {
        count->style()->unpolish(count);
        count->style()->polish(count);
    }
    previewTitle_->setText(title.isEmpty() ? QStringLiteral("通知标题") : title);
    previewBody_->setPlainText(body);
    const auto when = scheduledUtc();
    previewTime_->setText(immediate_->isChecked() ? QStringLiteral("立即发送")
        : when.isValid() ? when.toTimeZone(schedulingZone_).toString("yyyy/MM/dd HH:mm t")
                         : QStringLiteral("请选择有效的发送时间"));
    previewTargets_->setText(QStringLiteral("已选择 %1 位玩家").arg(selectedPlayers_.size()));
    targetCount_->setText(QStringLiteral("已选 %1 位").arg(selectedPlayers_.size()));
}

void FluentWindow::renderTargets() {
    auto* layout = qobject_cast<QGridLayout*>(targets_->layout());
    while (auto* item = layout->takeAt(0)) {
        item->widget()->hide();
        item->widget()->deleteLater();
        delete item;
    }
    int index = 0;
    for (auto it = selectedPlayers_.cbegin(); it != selectedPlayers_.cend(); ++it, ++index) {
        const auto id = it.key();
        auto* chip = new QPushButton(it.value().left(12) + QStringLiteral("  ×"));
        chip->setObjectName("target_" + id);
        chip->setFixedHeight(30);
        chip->setToolTip((it.value() + " · " + id).toHtmlEscaped());
        chip->setAccessibleName(QStringLiteral("移除玩家 %1").arg(it.value()));
        connect(chip, &QPushButton::clicked, this, [this, id] {
            if (createBusy_) return;
            selectedPlayers_.remove(id);
            renderTargets();
        });
        layout->addWidget(chip, index / 3, index % 3, Qt::AlignLeft);
    }
    updatePreview();
}

void FluentWindow::setScheduledTime(const QDateTime& utc) {
    schedulingZone_ = QTimeZone::systemTimeZone();
    const auto local = utc.toTimeZone(schedulingZone_);
    {
        const QSignalBlocker blocked(executeAt_);
        // The widget carries civil fields. A neutral time spec keeps Qt from adjusting a missing hour.
        executeAt_->setDateTime(QDateTime(local.date(), local.time(), Qt::UTC));
    }
    updateScheduleChoices(utc);
}

void FluentWindow::updateScheduleChoices(const QDateTime& preferred) {
    const QSignalBlocker blocked(scheduleOffset_);
    const auto previous = preferred.isValid() ? preferred : scheduleOffset_->currentData().toDateTime();
    scheduleChoices_ = business::scheduledInstants(executeAt_->date(), executeAt_->time(), schedulingZone_);
    scheduleOffset_->clear();
    if (scheduleChoices_.size() > 1) {
        scheduleOffset_->addItem(QStringLiteral("选择此时间对应的 UTC 偏移"));
        for (const auto& time : scheduleChoices_) {
            scheduleOffset_->addItem(utcOffset(schedulingZone_.offsetFromUtc(time)), time);
            if (time == previous) scheduleOffset_->setCurrentIndex(scheduleOffset_->count() - 1);
        }
    }
    scheduleOffset_->setVisible(!immediate_->isChecked() && scheduleChoices_.size() > 1);
    if (scheduleChoices_.isEmpty()) {
        setBanner(scheduleZone_, QStringLiteral("该本地时刻不存在，请选择另一个时间。"), true);
    } else {
        const auto name = schedulingZone_.displayName(QTimeZone::GenericTime, QTimeZone::ShortName);
        setBanner(scheduleZone_, QStringLiteral("时区 %1").arg(name.isEmpty() ? QString::fromUtf8(schedulingZone_.id()) : name));
    }
    scheduleZone_->setVisible(!immediate_->isChecked());
}

QDateTime FluentWindow::scheduledUtc() const {
    if (scheduleChoices_.size() == 1) return scheduleChoices_.first();
    const auto selected = scheduleOffset_->currentData().toDateTime();
    return scheduleChoices_.contains(selected) ? selected : QDateTime{};
}

void FluentWindow::setCreateBusy(bool busy) {
    createBusy_ = busy;
    pageMap_["create"]->setEnabled(!busy);
    executeAt_->setEnabled(!busy && !immediate_->isChecked());
    createButton_->setText(busy ? QStringLiteral("正在处理…") : QStringLiteral("创建通知"));
}

void FluentWindow::updateRecoveryActions() {
    const bool active = pendingCreation_ && pendingCreation_->durable;
    checkCreationButton_->setVisible(active);
    recoverCreationButton_->setVisible(recoverableCount_ > (active ? 1 : 0));
}

void FluentWindow::clearDraft() {
    pendingCreation_.reset();
    selectedPlayers_.clear();
    title_->clear();
    body_->clear();
    scheduled_->setChecked(true);
    setScheduledTime(QDateTime::currentDateTimeUtc().addSecs(300));
    setCreateBusy(false);
    setBanner(createState_, {});
    renderTargets();
    updateRecoveryActions();
}

void FluentWindow::discardDraft() {
    if (createBusy_) return;
    if (pendingCreation_) {
        const auto message = pendingCreation_->durable
            ? QStringLiteral("清空当前表单后，仍可从待确认记录查回原通知。是否清空？")
            : QStringLiteral("这条通知的提交结果尚未确认。清空后可在任务管理中核对，是否清空？");
        if (!confirm(QStringLiteral("清空草稿"), message, "discardPendingConfirm")) return;
    }
    if (client_.isAuthenticated()) clearDraft();
}

void FluentWindow::restoreCreation(bool next) {
    if (!admin()) {
        pendingCreation_.reset();
        return;
    }
    const auto key = client_.creationRecoveryKey();
    if (!key.isEmpty()) {
        const auto records = journal_.load(key);
        recoverableCount_ = records.attempts.size();
        journalUnreadable_ = records.unreadable;
        if (records.attempts.isEmpty()) {
            pendingCreation_.reset();
            updateRecoveryActions();
            if (journalUnreadable_) {
                navigate("create");
                setBanner(createState_, QStringLiteral("无法读取本机待确认记录。请检查记录和任务列表后再提交。"), true);
            }
            return;
        }
        int index = 0;
        if (next && pendingCreation_) {
            const auto current = std::find_if(records.attempts.cbegin(), records.attempts.cend(),
                [this](const auto& entry) { return entry.requestId == pendingCreation_->requestId; });
            if (current != records.attempts.cend()) {
                index = (current - records.attempts.cbegin() + 1) % records.attempts.size();
            }
        }
        if (next && (!title_->text().isEmpty() || !body_->toPlainText().isEmpty()) &&
            !confirm(QStringLiteral("打开待确认通知"), QStringLiteral("此操作会替换表单中尚未提交的输入。是否继续？"),
                "switchPendingConfirm")) return;
        if (!client_.isAuthenticated() || client_.creationRecoveryKey() != key) return;
        pendingCreation_ = records.attempts.at(index);
    } else if (!pendingCreation_ || pendingCreation_->durable || legacyCreationPort_ != port_ ||
               legacyCreationAccount_ != account().value("id").toString()) {
        pendingCreation_.reset();
        return;
    }

    const auto& attempt = *pendingCreation_;
    title_->setText(attempt.data.value("title").toString());
    body_->setPlainText(attempt.data.value("body").toString());
    selectedPlayers_ = attempt.players;
    if (attempt.immediate) {
        immediate_->setChecked(true);
    } else {
        scheduled_->setChecked(true);
        setScheduledTime(QDateTime::fromString(attempt.data.value("execute_at").toString(), Qt::ISODateWithMs));
    }
    renderTargets();
    updateRecoveryActions();
    navigate("create");
    setBanner(createState_, attempt.durable ? QStringLiteral("上次提交结果尚未确认。可先核对结果，或用原内容重试。")
                                            : QStringLiteral("上次提交结果尚未确认。可在本次运行中用原内容重试。"));
}

void FluentWindow::checkCreation() {
    if (!admin() || createBusy_ || !pendingCreation_ || !pendingCreation_->durable) return;
    const auto attempt = *pendingCreation_;
    setCreateBusy(true);
    setBanner(createState_, QStringLiteral("正在核对提交结果…"));
    send("get_creation_result", {{"creation_request_id", attempt.requestId}}, [this, attempt](const QJsonObject& response) {
        setCreateBusy(false);
        const auto id = response.value("data").toObject().value("notice_id").toString();
        if (response.value("ok").toBool() && positiveNoticeId(id)) {
            finishCreation(attempt, id);
        } else if (response.value("code") == "NOT_FOUND") {
            setBanner(createState_, QStringLiteral("暂未查到原请求。可以保留原内容和发送时间重试。"));
        } else {
            setBanner(createState_, QStringLiteral("暂时无法核对。待确认记录已保留，可以稍后再查。"), true);
        }
    });
}

void FluentWindow::finishCreation(const CreationAttempt& attempt, const QString& noticeId) {
    const auto& key = client_.creationRecoveryKey();
    const bool removed = !attempt.durable || journal_.remove(key, attempt.requestId);
    if (attempt.durable) {
        const auto records = journal_.load(key);
        recoverableCount_ = records.attempts.size();
        journalUnreadable_ = records.unreadable;
    }
    const bool reveal = route_ == "create";
    clearDraft();
    if (reveal) {
        navigate("tasks");
        showTask(noticeId);
    } else {
        loadTasks(false, true);
        loadStats();
    }
    notify(removed ? QStringLiteral("通知已确认，发送进度以服务记录为准。")
                   : QStringLiteral("通知已确认。本机待确认记录未能清除，再次核对会显示同一条通知。"), !removed);
}

void FluentWindow::createNotice() {
    if (!admin() || createBusy_) return;
    const auto title = title_->text().trimmed();
    const auto body = body_->toPlainText();
    if (title.isEmpty() || body.trimmed().isEmpty() || title.toUcs4().size() > 120 ||
        body.toUtf8().size() > 4096 || selectedPlayers_.isEmpty() || selectedPlayers_.size() > 100) {
        createInputInvalid_ = true;
        setBanner(createState_, QStringLiteral("请填写标题和正文，检查字数，并选择 1–100 位玩家。"), true);
        return;
    }
    const bool immediate = immediate_->isChecked();
    const auto when = immediate ? QDateTime{} : scheduledUtc();
    if (!immediate && (!when.isValid() || when > QDateTime::currentDateTimeUtc().addDays(30))) {
        createInputInvalid_ = true;
        setBanner(createState_, QStringLiteral("请选择有效的发送时间，最远可安排到未来 30 天。"), true);
        return;
    }
    QJsonArray players;
    for (auto it = selectedPlayers_.cbegin(); it != selectedPlayers_.cend(); ++it) players.append(it.key());
    QJsonObject data{{"title", title}, {"body", body}, {"player_ids", players}, {"execute_at", when.toString(Qt::ISODateWithMs)}};

    const auto accountId = account().value("id");
    const auto key = client_.creationRecoveryKey();
    auto records = journal_.load(key);
    recoverableCount_ = records.attempts.size();
    journalUnreadable_ = records.unreadable;
    std::optional<CreationAttempt> original;
    if (pendingCreation_ && matchesDraft(*pendingCreation_, data, immediate)) original = pendingCreation_;
    if (!original) {
        for (const auto& entry : records.attempts) {
            if (matchesDraft(entry, data, immediate)) {
                original = entry;
                break;
            }
        }
    }
    if (journalUnreadable_ && !original) {
        setBanner(createState_, QStringLiteral("待确认记录无法读取。本次未发送，请检查本机记录后重试。"), true);
        return;
    }
    if (!original && (pendingCreation_ || recoverableCount_ > 0) &&
        !confirm(QStringLiteral("创建另一条通知"),
                 QStringLiteral("先前的提交仍待确认。继续会新建一条通知，是否提交？"), "newAttemptConfirm")) return;
    if (!client_.isAuthenticated() || account().value("id") != accountId || client_.creationRecoveryKey() != key) return;

    if (immediate) data["execute_at"] = QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
    const bool retry = original.has_value();
    const CreationAttempt attempt = retry ? *original
        : CreationAttempt{QUuid::createUuid().toString(QUuid::WithoutBraces), data, selectedPlayers_, immediate, !key.isEmpty()};
    if (attempt.durable && !journal_.save(key, attempt)) {
        setBanner(createState_, QStringLiteral("无法保存待确认记录。本次未发送，请检查本机资料目录或先核对已有记录。"), true);
        return;
    }
    pendingCreation_ = attempt;
    if (attempt.durable && !retry) ++recoverableCount_;
    if (!attempt.durable) {
        legacyCreationAccount_ = accountId.toString();
        legacyCreationPort_ = port_;
    }
    updateRecoveryActions();
    setCreateBusy(true);
    setBanner(createState_, attempt.durable ? QStringLiteral("正在提交通知…")
        : QStringLiteral("正在提交通知。当前服务支持在本次运行中重试。"));
    send("create_notice", attempt.data, [this, attempt, retry](const QJsonObject& response) {
        setCreateBusy(false);
        const auto id = response.value("data").toObject().value("id").toString();
        if (response.value("ok").toBool() && positiveNoticeId(id)) {
            finishCreation(attempt, id);
            return;
        }
        const auto code = response.value("code").toString();
        const bool uncertain = response.value("ok").toBool() || code == "CLIENT_TIMEOUT" ||
                               code == "DATABASE_ERROR" || code == "INTERNAL_ERROR";
        if (uncertain || retry) {
            setBanner(createState_, code == "REQUEST_CONFLICT"
                ? failureMessage(response)
                : QStringLiteral("提交结果尚未确认。请保留原内容重试，或在任务管理中核对。"), true);
            return;
        }
        if (attempt.durable && journal_.remove(client_.creationRecoveryKey(), attempt.requestId)) --recoverableCount_;
        pendingCreation_.reset();
        updateRecoveryActions();
        setBanner(createState_, failureMessage(response), true);
    }, attempt.requestId);
}

}  // namespace gamenotify::desktop
