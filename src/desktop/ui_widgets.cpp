#include "desktop/ui_widgets.h"
#include <QJsonObject>
#include <QPainter>
#include <QPainterPath>
#include <QLabel>
#include <QGraphicsOpacityEffect>
#include <QPropertyAnimation>
#include <QDateTime>
#include <QApplication>
#include <QStyle>

namespace gamenotify::desktop {
WrappedLabel::WrappedLabel(const QString& value,QWidget* parent):QLabel(value,parent){auto policy=sizePolicy();policy.setHeightForWidth(true);setSizePolicy(policy);}
int WrappedLabel::heightForWidth(int width)const{return fontMetrics().boundingRect(QRect(0,0,qMax(1,width),100000),Qt::TextWrapAnywhere,text()).height();}
QSize WrappedLabel::sizeHint()const{return QSize(160,heightForWidth(160));}
QSize WrappedLabel::minimumSizeHint()const{return QSize(0,fontMetrics().height());}
void WrappedLabel::paintEvent(QPaintEvent*){QPainter painter(this);painter.setFont(font());painter.setPen(palette().color(QPalette::WindowText));painter.drawText(rect(),int(alignment())|Qt::TextWrapAnywhere,text());}
QIcon strokeIcon(const QString& name, QColor color, int size) {
    QPixmap image(size, size); image.fill(Qt::transparent);
    QPainter p(&image);
    p.scale(size / 24.0, size / 24.0);
    p.setRenderHint(QPainter::Antialiasing); p.setPen(QPen(color, 1.65, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    if (name == "brand") {
        p.setPen(Qt::NoPen);
        p.setBrush(QColor("#176755"));
        p.drawRoundedRect(QRectF(0, 0, 24, 24), 6, 6);
        p.setPen(QPen(Qt::white, 1.3, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        const QPointF signal[]{{5, 12}, {8, 12}, {10, 8}, {13, 16}, {15, 11}, {19, 11}};
        p.drawPolyline(signal, 6);
    } else if (name == "diagnosis") {
        const QPointF trace[]{{2, 13}, {6, 13}, {9, 6}, {12, 18}, {15, 11}, {22, 11}};
        p.drawPolyline(trace, 6);
    } else if (name == "mail") {
        p.drawRoundedRect(QRectF(3, 5, 18, 14), 3, 3); p.drawLine(4, 6, 12, 13); p.drawLine(20, 6, 12, 13);
    } else if (name == "user") {
        p.drawEllipse(QRectF(8, 3, 8, 8)); QPainterPath path; path.moveTo(4, 21); path.cubicTo(4, 10, 20, 10, 20, 21); p.drawPath(path);
    } else if (name == "plus") { p.drawLine(12, 4, 12, 20); p.drawLine(4, 12, 20, 12);
    } else if (name == "tasks") {
        p.drawRoundedRect(QRectF(6, 3, 13, 18), 2, 2); p.drawLine(9, 8, 16, 8); p.drawLine(9, 12, 16, 12); p.drawLine(9, 16, 14, 16);
    } else if (name == "refresh") {
        p.drawArc(QRectF(4, 4, 16, 16), 30 * 16, 280 * 16); p.drawLine(20, 3, 20, 9); p.drawLine(15, 8, 20, 9);
    } else if (name == "search") { p.drawEllipse(QRectF(4, 3, 12, 12)); p.drawLine(14, 14, 21, 21);
    } else if (name == "settings") {
        p.drawEllipse(QRectF(5, 5, 14, 14)); p.drawEllipse(QRectF(9, 9, 6, 6));
        for (int i = 0; i < 8; ++i) { p.save(); p.translate(12, 12); p.rotate(i * 45); p.drawLine(0, -9, 0, -7); p.restore(); }
    } else if (name == "bell") {
        QPainterPath path; path.moveTo(5, 17); path.lineTo(7, 14); path.lineTo(7, 9); path.cubicTo(7, 2, 17, 2, 17, 9); path.lineTo(17, 14); path.lineTo(19, 17); path.closeSubpath(); p.drawPath(path); p.drawArc(QRectF(10, 18, 4, 3), 180 * 16, 180 * 16);
    } else if (name == "logout") { p.drawLine(9, 4, 4, 4); p.drawLine(4, 4, 4, 20); p.drawLine(4, 20, 9, 20); p.drawLine(9, 12, 21, 12); p.drawLine(16, 7, 21, 12); p.drawLine(16, 17, 21, 12);
    } else if (name == "sun") { p.drawEllipse(QRectF(8, 8, 8, 8)); for(int i=0;i<8;++i){p.save();p.translate(12,12);p.rotate(i*45);p.drawLine(0,-10,0,-8);p.restore();}
    } else if (name == "close") { p.drawLine(6, 6, 18, 18); p.drawLine(18, 6, 6, 18);
    } else { p.drawEllipse(QRectF(4, 4, 16, 16)); p.drawLine(12, 7, 12, 12); p.drawLine(12, 12, 16, 14); }
    return QIcon(image);
}
void AnimatedStack::stopTransition() {
    if (transition_) { transition_->stop(); transition_->deleteLater(); transition_.clear(); }
    if (snapshot_) { delete snapshot_.data(); snapshot_.clear(); }
    if (currentWidget()) currentWidget()->move(0, 0);
    setProperty("transitionActive", false);
}
void AnimatedStack::navigate(QWidget* page, bool animate) {
    if (page == currentWidget()) return;
    stopTransition();
    const QPixmap previous = animate && currentWidget() ? currentWidget()->grab() : QPixmap();
    setCurrentWidget(page);
    if (!animate || previous.isNull() || !isVisible()) return;
    auto* old = new QLabel(this); old->setPixmap(previous); old->setGeometry(rect()); old->setAttribute(Qt::WA_TransparentForMouseEvents); old->show(); old->raise();
    snapshot_ = old;
    auto* fade = new QGraphicsOpacityEffect(old); old->setGraphicsEffect(fade);
    auto* group = new QParallelAnimationGroup(this); transition_ = group;
    auto* opacity = new QPropertyAnimation(fade, "opacity", group); opacity->setStartValue(1.0); opacity->setEndValue(0.0); opacity->setDuration(160);
    auto* slide = new QPropertyAnimation(old, "pos", group); slide->setStartValue(QPoint()); slide->setEndValue(QPoint(-24, 0)); slide->setDuration(160); slide->setEasingCurve(QEasingCurve::OutCubic);
    connect(group, &QParallelAnimationGroup::finished, this, [this] { stopTransition(); });
    setProperty("transitionActive", true); group->start();
}
QString statusText(const QString& status) {
    if(status=="scheduled")return QStringLiteral("待发送"); if(status=="executing")return QStringLiteral("发送中");
    if(status=="succeeded")return QStringLiteral("已发送"); if(status=="failed")return QStringLiteral("失败");
    if(status=="canceled")return QStringLiteral("已取消"); return status;
}
QString noticeErrorText(const QString& error) {
    if (error == "execution lease expired") return QStringLiteral("上一次执行超时");
    if (error == "maximum attempts reached") return QStringLiteral("已达到最大尝试次数");
    return error;
}
QString noticeTimeline(const QJsonArray& events) {
    static const QHash<QString, QString> names{
        {"created", QStringLiteral("通知已创建")}, {"claimed", QStringLiteral("开始发送")},
        {"delivered", QStringLiteral("完成投递")}, {"succeeded", QStringLiteral("发送成功")},
        {"canceled", QStringLiteral("已取消")}, {"lease_recovered", QStringLiteral("恢复执行")},
        {"lease_expired", QStringLiteral("执行超时，等待再次发送")},
        {"failed", QStringLiteral("发送失败")}, {"retry", QStringLiteral("等待重试")}
    };
    QStringList entries;
    for (const auto& value : events) {
        const auto event = value.toObject();
        const auto type = event.value("event_type").toString();
        const auto detail = noticeErrorText(event.value("detail").toString());
        auto entry = localDate(event.value("created_at_utc").toString()) + "  " + names.value(type, type);
        if (!detail.isEmpty()) entry += "\n" + detail;
        entries.push_back(entry);
    }
    return entries.isEmpty() ? QStringLiteral("暂无执行记录") : entries.join("\n\n");
}
QString localDate(const QString& utc) {
    // MySQL emits six fractional digits; Qt 5 parses milliseconds reliably.
    QString value = utc;
    const int dot = value.indexOf('.'); if (dot >= 0 && value.endsWith('Z')) value = value.left(dot + 4) + 'Z';
    const auto date = QDateTime::fromString(value, Qt::ISODateWithMs);
    return date.isValid() ? date.toLocalTime().toString("yyyy/MM/dd HH:mm") : utc;
}
void TaskDelegate::paint(QPainter* p, const QStyleOptionViewItem& option, const QModelIndex& index) const {
    if (index.column() != 3 || (option.widget && option.widget->window()->property("highContrast").toBool())) {
        QStyledItemDelegate::paint(p, option, index);
        return;
    }
    const QString status = index.data(Qt::UserRole + 1).toString();
    const bool dark = option.widget && option.widget->window()->property("darkTheme").toBool();
    QColor color(dark ? "#afc1bf" : "#526466");
    if (status == "succeeded" || status == "scheduled") color = QColor(dark ? "#9bdcc8" : "#155e52");
    if (status == "failed") color = QColor(dark ? "#ffb4bc" : "#9b3742");
    if (status == "executing") color = QColor(dark ? "#f1c18a" : "#7c511a");
    auto background = option;
    initStyleOption(&background, index);
    background.text.clear();
    const auto* style = option.widget ? option.widget->style() : QApplication::style();
    style->drawControl(QStyle::CE_ItemViewItem, &background, p, option.widget);
    const auto center = QPointF(option.rect.left() + 12, option.rect.center().y());
    p->save();
    p->setRenderHint(QPainter::Antialiasing);
    p->setPen(QPen(color, 1));
    p->setBrush(status == "scheduled" ? QBrush(Qt::NoBrush) : QBrush(color));
    p->drawEllipse(center, 2.5, 2.5);
    p->drawText(option.rect.adjusted(21, 0, -3, 0), Qt::AlignVCenter | Qt::AlignLeft, statusText(status));
    p->restore();
}
} // namespace gamenotify::desktop
