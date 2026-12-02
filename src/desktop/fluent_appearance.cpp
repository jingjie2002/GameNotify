#include "desktop/fluent_window.h"
#include <ElaApplication.h>
#include <QComboBox.h>
#include <QPushButton.h>
#include <ElaScrollArea.h>
#include <ElaTheme.h>
#include <ElaToggleSwitch.h>
#include <QApplication>
#include <QFileDialog>
#include <QFileInfo>
#include <QHeaderView>
#include <QLabel>
#include <QListWidget>
#include <QMessageBox>
#include <QPalette>
#include <QPushButton>
#include <QSlider>
#include <QStyle>
#include <QTableView>

namespace gamenotify::desktop {
void FluentWindow::applyPalette() {
    const bool darkFrame = contrastPalette_ ? contrastPalette_->color(QPalette::Window).lightness() < 128 : dark_;
    eTheme->setThemeMode(darkFrame ? ElaThemeType::Dark : ElaThemeType::Light);
    // Local background blur is reproducible on this Qt build. System backdrops
    // are not exposed until their visible result has been verified on Windows.
    eApp->setWindowDisplayMode(ElaApplicationType::Normal);
    const auto color = [this](QPalette::ColorRole role, const char* fallback) {
        return contrastPalette_ ? contrastPalette_->color(role).name() : QString::fromLatin1(fallback);
    };
    const QString text = color(QPalette::WindowText, dark_ ? "#eef4f4" : "#1b2529");
    const QString muted = color(QPalette::WindowText, dark_ ? "#afc1bf" : "#526466");
    const QString field = color(QPalette::Window, dark_ ? "#171e21" : "#ffffff");
    const QString border = color(QPalette::WindowText, dark_ ? "#354644" : "#dce5e2");
    const QString selected = color(QPalette::Highlight, dark_ ? "#2b433e" : "#e2f1eb");
    const QString selectedText = color(QPalette::HighlightedText, dark_ ? "#eef4f4" : "#1b2529");
    const QString secondary = color(QPalette::Window, dark_ ? "#202b2e" : "#f7faf9");
    const QString accent = color(QPalette::Link, dark_ ? "#9bdcc8" : "#155e52");
    const QString error = color(QPalette::WindowText, dark_ ? "#ffb4bc" : "#9b3742");
    QPalette palette = contrastPalette_.value_or(QApplication::style()->standardPalette());
    palette.setColor(QPalette::Window, QColor(field));
    palette.setColor(QPalette::WindowText, QColor(text));
    palette.setColor(QPalette::Text, QColor(text));
    palette.setColor(QPalette::Base, QColor(field));
    palette.setColor(QPalette::Button, QColor(field));
    palette.setColor(QPalette::ButtonText, QColor(text));
    palette.setColor(QPalette::PlaceholderText, QColor(muted));
    palette.setColor(QPalette::Highlight, QColor(selected));
    palette.setColor(QPalette::HighlightedText, QColor(selectedText));
    QApplication::setPalette(palette);
    auto style = QStringLiteral(
        "QWidget{color:%1;}"
        "QLabel[kind='muted']{color:%2;} QLabel[kind='accent']{color:%8;} QLabel[severity='error']{color:%7;}"
        "QLabel#footerStatus{border-top:1px solid %4;padding:5px 0;}"
        "QWidget#composeFooter{border-top:1px solid %4;}"
        "QPushButton{background:%3;border:1px solid %4;border-radius:6px;padding:0 10px;}"
        "QPushButton:hover{background:%6;border-color:%8;}"
        "QPushButton:pressed{background:%5;} QPushButton:focus{border-color:%8;}"
        "QPushButton:disabled{color:%2;background:%6;border-color:%4;}"
        "QPushButton[primary='true']:enabled{background:#155e52;color:#ffffff;border-color:#155e52;}"
        "QPushButton[primary='true']:hover{background:#226f61;}"
        "QPushButton[primary='true']:focus{border-color:#76c0ac;}"
        "QPushButton[primary='true']:pressed{background:#104c41;}"
        "QPushButton#themeShortcut{background:transparent;border-color:transparent;}"
        "QPushButton#themeShortcut:hover,QPushButton#themeShortcut:focus{background:%6;border-color:%8;}"
        "QPushButton[nav='true']{border:1px solid transparent;background:transparent;border-radius:6px;text-align:left;"
        "padding:0 10px;color:%2;}"
        "QPushButton[nav='true']:hover,QPushButton[nav='true']:checked{background:%5;color:%8;}"
        "QPushButton[nav='true']:focus{border-color:%8;}"
        "QPushButton[statusTab='true']{background:transparent;color:%2;border:0;border-bottom:2px solid transparent;padding:0 7px;}"
        "QPushButton[statusTab='true']:hover,QPushButton[statusTab='true']:focus{background:%6;}"
        "QPushButton[statusTab='true']:checked{color:%8;border-bottom-color:%8;font-weight:600;}"
        "QDialog{background:%3;} QScrollArea,QScrollArea>QWidget>QWidget{background:transparent;}"
        "QPlainTextEdit,QTextEdit,QDateTimeEdit,QLineEdit,QComboBox{background:%3;border:1px solid %4;border-radius:6px;selection-background-color:%5;selection-color:%1;}"
        "QPlainTextEdit:focus,QDateTimeEdit:focus,QLineEdit:focus,QComboBox:focus{border-color:%8;}"
        "QLineEdit,QComboBox{padding:0 9px;}"
        "QComboBox QAbstractItemView{background:%3;border:1px solid %4;selection-background-color:%5;selection-color:%1;}"
        "QRadioButton{spacing:7px;} QRadioButton::indicator{width:13px;height:13px;background:%3;border:1px solid %2;border-radius:7px;}"
        "QRadioButton::indicator:checked{width:7px;height:7px;border:4px solid %8;}"
        "QRadioButton:focus,QCheckBox:focus,QSlider:focus{outline:1px solid %8;}"
        "QTableView,QListWidget{background:%3;border:0;selection-background-color:%5;selection-color:%1;}"
        "QPlainTextEdit{padding:7px;} QDateTimeEdit{padding:4px 8px;}"
        "QTextEdit#messageBody,QPlainTextEdit#detailBody,QPlainTextEdit#previewBody,QPlainTextEdit#deliveryTimeline{background:transparent;border:1px solid transparent;padding:0;}"
        "QTextEdit#messageBody:focus,QPlainTextEdit#detailBody:focus,QPlainTextEdit#previewBody:focus,QPlainTextEdit#deliveryTimeline:focus{border-color:%8;}"
        "QTabWidget::pane{border:0;border-top:1px solid %4;top:-1px;padding-top:8px;}"
        "QTabBar::tab{background:transparent;color:%2;padding:7px 12px;border-bottom:2px solid transparent;}"
        "QTabBar::tab:selected{color:%8;border-bottom-color:%8;font-weight:600;}"
        "QTableView::item{padding:5px 7px;border-bottom:1px solid %4;} QTableView::item:selected{background:%5;}"
        "QHeaderView::section{background:%6;color:%2;border:0;border-bottom:1px solid %4;padding:5px 7px;font-weight:600;}"
        "QListWidget::item{padding:6px 9px;border-bottom:1px solid %4;} QListWidget::item:selected{background:%5;}"
        "QScrollBar:vertical{width:7px;background:transparent;margin:2px;} QScrollBar::handle:vertical{background:%4;border-radius:3px;min-height:24px;} QScrollBar::add-line:vertical,QScrollBar::sub-line:vertical{height:0;} QScrollBar::add-page:vertical,QScrollBar::sub-page:vertical{background:transparent;}"
        "QSlider::groove:horizontal{height:5px;background:%4;border-radius:2px;} QSlider::sub-page:horizontal{background:%8;border-radius:2px;} QSlider::handle:horizontal{background:%8;width:15px;margin:-5px 0;border-radius:7px;}"
        "QSlider::sub-page:horizontal:disabled,QSlider::handle:horizontal:disabled{background:%4;}"
        "QToolTip{background:%3;color:%1;border:1px solid %4;padding:6px;} QMessageBox{background:%3;}"
    ).arg(text, muted, field, border, selected, secondary, error, accent);
    if (contrastPalette_) {
        style += QStringLiteral(
            "QPushButton[primary='true']:enabled,QPushButton[nav='true']:checked{background:%1;color:%2;border-color:%3;}"
            "QPushButton[primary='true']:focus,QPushButton[nav='true']:focus{border:2px solid %3;}"
            "QCheckBox::indicator,QListView::indicator{width:13px;height:13px;border:1px solid %3;background:%4;}"
            "QCheckBox::indicator:checked,QListView::indicator:checked{background:%1;}"
            "QPlainTextEdit,QTextEdit,QLineEdit,QComboBox,QDateTimeEdit,QComboBox QAbstractItemView{selection-color:%2;}"
            "QListWidget::item:selected,QTableView::item:selected{color:%2;background:%1;}"
        ).arg(selected, selectedText, text, field);
    }
    setStyleSheet(style);
    appearanceApplied_ = true;
}

void FluentWindow::applyAppearance(bool save) {
    const auto accountId = account().value("id").toString();
    const bool newDark = appearance_.theme == "dark" || (appearance_.theme == "system" && systemDark());
    const auto systemContrast = systemContrastPalette();
    const bool restyle = !appearanceApplied_ || newDark != dark_ || contrastPalette_ != systemContrast;
    dark_ = newDark;
    contrastPalette_ = systemContrast;
    setProperty("darkTheme", dark_);
    setProperty("highContrast", contrastPalette_.has_value());
    setProperty("appearanceMaterial", appearance_.material);
    if (restyle) applyPalette();
    surface_->setAppearance(appearance_, dark_, store_.imagePath(accountId), contrastPalette_.has_value());
    if (themeShortcut_) {
        const QString action = contrastPalette_ ? QStringLiteral("正在使用 Windows 对比主题")
            : dark_ ? QStringLiteral("切换为浅色主题") : QStringLiteral("切换为深色主题");
        const auto iconColor = contrastPalette_ ? contrastPalette_->color(QPalette::WindowText)
                                               : QColor(dark_ ? "#afc1bf" : "#526466");
        themeShortcut_->setEnabled(!contrastPalette_);
        themeShortcut_->setAccessibleName(action);
        themeShortcut_->setToolTip(action);
        themeShortcut_->setIcon(strokeIcon("sun", iconColor));
    }
    updateNavigation();
    tasks_->verticalHeader()->setDefaultSectionSize(appearance_.compact ? 36 : 44);
    for(int row=0;row<messages_->count();++row)messages_->item(row)->setSizeHint(QSize(0,appearance_.compact ? 57 : 69));
    for(auto* area:findChildren<ElaScrollArea*>())area->setIsAnimation(Qt::Vertical,animate());
    if(!animate())pages_->stopTransition();
    opacityValue_->setText(QString::number(appearance_.opacity)+"%");blurValue_->setText(QString::number(appearance_.blur));maskValue_->setText(QString::number(appearance_.mask)+"%");
    opacitySlider_->setEnabled(appearance_.material!="plain");blurSlider_->setEnabled(appearance_.material!="plain");
    if (contrastPalette_) setBanner(backgroundState_, QStringLiteral("Windows 对比主题已启用。退出后将恢复你的背景和主题设置。"));
    else if(appearance_.background=="custom")setBanner(backgroundState_,surface_->backgroundAvailable()?QStringLiteral("使用本机缓存的自定义背景。"):QStringLiteral("自定义背景缓存不可用或无法读取，正在使用默认底色；可以重新导入。"),!surface_->backgroundAvailable());
    else setBanner(backgroundState_,QStringLiteral("外观按当前账号保存在本机，登录密码和令牌不会保存。"));
    if (save) {
        store_.save(accountId, appearance_);
        if (store_.settings().status() != QSettings::NoError) {
            setBanner(backgroundState_, QStringLiteral("当前外观已应用，但本机偏好保存失败。"), true);
        }
    }
}

void FluentWindow::updateNavigation() {
    for (auto it = navigation_.begin(); it != navigation_.end(); ++it) {
        const auto& page = it.key();
        const bool selected = page == route_ || (page == "profile" && route_ == "settings");
        const auto color = contrastPalette_ ? contrastPalette_->color(selected ? QPalette::HighlightedText : QPalette::WindowText)
            : QColor(selected ? (dark_ ? "#9bdcc8" : "#155e52") : (dark_ ? "#afc1bf" : "#526466"));
        const auto icon = page == "create" ? QString("plus") : page == "inbox" ? (admin() ? "diagnosis" : "mail")
            : page == "profile" ? QString("settings") : page;
        it.value()->setChecked(selected);
        it.value()->setIcon(strokeIcon(icon, color));
    }
}
void FluentWindow::syncSettings() {
    settingsSync_=true;
    auto choose=[](QComboBox* box,const QString& value){const int index=box->findData(value);box->setCurrentIndex(index<0?0:index);};
    choose(themeChoice_,appearance_.theme);choose(backgroundChoice_,appearance_.background);choose(materialChoice_,appearance_.material);choose(fitChoice_,appearance_.fit);
    opacitySlider_->setValue(appearance_.opacity);blurSlider_->setValue(appearance_.blur);maskSlider_->setValue(appearance_.mask);animationChoice_->setIsToggled(appearance_.animations);compactChoice_->setIsToggled(appearance_.compact);
    settingsSync_=false;
}
void FluentWindow::resetAppearance() {
    QMessageBox box(QMessageBox::Question,QStringLiteral("恢复默认外观"),QStringLiteral("恢复当前账号的默认外观？其他账号的偏好会保留。"),QMessageBox::Yes|QMessageBox::No,this);box.setObjectName("appearanceResetConfirm");box.setButtonText(QMessageBox::Yes,QStringLiteral("恢复"));box.setButtonText(QMessageBox::No,QStringLiteral("保留"));box.setDefaultButton(QMessageBox::No);
    const auto owner = account().value("id");
    if (box.exec() != QMessageBox::Yes || owner != account().value("id")) return;
    appearance_=Appearance{};syncSettings();applyAppearance();notify(QStringLiteral("已恢复默认外观。"));
}
void FluentWindow::chooseBackground() {
    if(!client_.isAuthenticated())return;
    const auto owner = account().value("id");
    const auto path = QFileDialog::getOpenFileName(this, QStringLiteral("选择桌面背景"), {}, QStringLiteral("背景图片 (*.png *.jpg *.jpeg *.webp)"));
    if (!path.isEmpty() && owner == account().value("id")) importBackground(path);
}
bool FluentWindow::importBackground(const QString& path) {
    if(!client_.isAuthenticated())return false;
    QString error;if(!store_.importImage(account().value("id").toString(),path,&error)){setBanner(backgroundState_,error,true);notify(error,true);return false;}
    appearance_.background="custom";syncSettings();applyAppearance();notify(QStringLiteral("背景已导入，本机缓存可在下次登录继续使用。"));return true;
}
} // namespace gamenotify::desktop
