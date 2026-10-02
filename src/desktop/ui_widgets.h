#pragma once
#include <QIcon>
#include <QColor>
#include <QStackedWidget>
#include <QStyledItemDelegate>
#include <QPointer>
#include <QParallelAnimationGroup>
#include <QLabel>

namespace gamenotify::desktop {
QIcon strokeIcon(const QString& name, QColor color = QColor("#7b8ca8"));
class WrappedLabel : public QLabel {
public:
    explicit WrappedLabel(const QString& text = {}, QWidget* parent = nullptr);
    int heightForWidth(int width) const override;
    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;
protected:
    void paintEvent(QPaintEvent*) override;
};
class AnimatedStack : public QStackedWidget {
public:
    using QStackedWidget::QStackedWidget;
    void navigate(QWidget* page, bool animate);
    void stopTransition();
private:
    QPointer<QWidget> snapshot_;
    QPointer<QParallelAnimationGroup> transition_;
};
class TaskDelegate : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override;
};
QString statusText(const QString& status);
QString localDate(const QString& utc);
} // namespace gamenotify::desktop
