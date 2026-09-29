#include "desktop/ui_widgets.h"
#include <QPainter>
#include <QPainterPath>
#include <QLabel>
#include <QGraphicsOpacityEffect>
#include <QPropertyAnimation>
#include <QDateTime>
#include <QApplication>

namespace gamenotify::desktop {
WrappedLabel::WrappedLabel(const QString& value,QWidget* parent):QLabel(value,parent){auto policy=sizePolicy();policy.setHeightForWidth(true);setSizePolicy(policy);}
int WrappedLabel::heightForWidth(int width)const{return fontMetrics().boundingRect(QRect(0,0,qMax(1,width),100000),Qt::TextWrapAnywhere,text()).height();}
QSize WrappedLabel::sizeHint()const{return QSize(160,heightForWidth(160));}
QSize WrappedLabel::minimumSizeHint()const{return QSize(0,fontMetrics().height());}
void WrappedLabel::paintEvent(QPaintEvent*){QPainter painter(this);painter.setFont(font());painter.setPen(palette().color(QPalette::WindowText));painter.drawText(rect(),int(alignment())|Qt::TextWrapAnywhere,text());}
QIcon strokeIcon(const QString& name, QColor color) {
    QPixmap image(24, 24); image.fill(Qt::transparent);
    QPainter p(&image); p.setRenderHint(QPainter::Antialiasing); p.setPen(QPen(color, 1.65, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    if (name == "mail") {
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
QString localDate(const QString& utc) {
    // MySQL emits six fractional digits; Qt 5 parses milliseconds reliably.
    QString value = utc;
    const int dot = value.indexOf('.'); if (dot >= 0 && value.endsWith('Z')) value = value.left(dot + 4) + 'Z';
    const auto date = QDateTime::fromString(value, Qt::ISODateWithMs);
    return date.isValid() ? date.toLocalTime().toString("yyyy/MM/dd HH:mm") : utc;
}
void TaskDelegate::paint(QPainter* p, const QStyleOptionViewItem& option, const QModelIndex& index) const {
    if(index.column()!=3) { QStyledItemDelegate::paint(p,option,index); return; }
    const QString status = index.data(Qt::UserRole + 1).toString();
    QColor color = status == "succeeded" ? QColor("#159c70") : status == "failed" ? QColor("#ef536a") : status == "executing" ? QColor("#ba8b24") : status == "scheduled" ? QColor("#347cff") : QColor("#8391a7");
    p->save(); p->setRenderHint(QPainter::Antialiasing);
    if(option.state & QStyle::State_Selected) p->fillRect(option.rect, option.palette.highlight());
    const QRect badge = QRect(option.rect.center().x()-40,option.rect.center().y()-13,80,26);
    QColor fill=color;fill.setAlpha(24);p->setPen(Qt::NoPen);p->setBrush(fill);p->drawRoundedRect(badge,6,6);
    p->setBrush(color);p->drawEllipse(badge.left()+9,badge.center().y()-2,4,4);
    p->setPen(color);p->drawText(badge.adjusted(15,0,0,0),Qt::AlignCenter,statusText(status));p->restore();
}
} // namespace gamenotify::desktop
