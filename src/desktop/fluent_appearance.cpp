#include "desktop/fluent_window.h"
#include <ElaApplication.h>
#include <ElaComboBox.h>
#include <ElaPushButton.h>
#include <ElaScrollArea.h>
#include <ElaTableView.h>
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
#include <QPropertyAnimation>
#include <QSlider>

namespace gamenotify::desktop {
void FluentWindow::applyAppearance(bool save) {
    const bool newDark=appearance_.theme=="dark"||(appearance_.theme=="system"&&systemDark());
    const bool restyle=!appearanceApplied_||newDark!=dark_;dark_=newDark;
    if(restyle){
    eTheme->setThemeMode(dark_?ElaThemeType::Dark:ElaThemeType::Light);
    // Local background blur is reproducible on this Qt build. System backdrops
    // are not exposed until their visible result has been verified on Windows.
    eApp->setWindowDisplayMode(ElaApplicationType::Normal);
    const QString text=dark_?"#e6edf8":"#253653",muted=dark_?"#a9b9d0":"#70829d",field=dark_?"#202b3d":"#ffffff",border=dark_?"#3b4c65":"#dbe4f1",selected=dark_?"#304768":"#e8f0ff";
    QPalette palette=QApplication::palette();palette.setColor(QPalette::Window,dark_?QColor("#1b2638"):QColor("#f3f6fc"));palette.setColor(QPalette::WindowText,QColor(text));palette.setColor(QPalette::Text,QColor(text));palette.setColor(QPalette::Base,QColor(field));palette.setColor(QPalette::ButtonText,QColor(text));palette.setColor(QPalette::Highlight,QColor("#2f76ff"));palette.setColor(QPalette::HighlightedText,Qt::white);QApplication::setPalette(palette);
    setStyleSheet(QStringLiteral(
        "QWidget{color:%1;}"
        "QLabel[kind='muted']{color:%2;} QLabel[kind='accent']{color:#3983ff;} QLabel[severity='error']{color:%7;}"
        "QLabel#footerStatus{background:%3;border-radius:6px;padding:5px 8px;}"
        "QDialog{background:%3;} QScrollArea,QScrollArea>QWidget>QWidget{background:transparent;}"
        "QPlainTextEdit,QDateTimeEdit,QListWidget,QTableView{background:%3;border:1px solid %4;border-radius:8px;selection-background-color:%5;selection-color:%1;}"
        "QPlainTextEdit{padding:10px;} QDateTimeEdit{padding:7px;}"
        "QPlainTextEdit#messageBody,QPlainTextEdit#detailBody{background:transparent;}"
        "QTableView{gridline-color:%4;} QTableView::item{padding:8px;border-bottom:1px solid %4;} QTableView::item:selected{background:%5;}"
        "QHeaderView::section{background:%6;color:%2;border:0;border-bottom:1px solid %4;padding:10px;font-weight:600;}"
        "QListWidget::item{padding:10px;border-bottom:1px solid %4;} QListWidget::item:selected{background:%5;border-radius:6px;}"
        "QScrollBar:vertical{width:7px;background:transparent;margin:2px;} QScrollBar::handle:vertical{background:%4;border-radius:3px;min-height:24px;} QScrollBar::add-line:vertical,QScrollBar::sub-line:vertical{height:0;} QScrollBar::add-page:vertical,QScrollBar::sub-page:vertical{background:transparent;}"
        "QSlider::groove:horizontal{height:5px;background:%4;border-radius:2px;} QSlider::sub-page:horizontal{background:#3983ff;border-radius:2px;} QSlider::handle:horizontal{background:#3983ff;width:15px;margin:-5px 0;border-radius:7px;}"
        "QToolTip{background:%3;color:%1;border:1px solid %4;padding:6px;} QMessageBox{background:%3;}"
    ).arg(text,muted,field,border,selected,dark_?"#27364b":"#f5f8fd",dark_?"#ffaaa4":"#c34a43"));
    appearanceApplied_=true;
    }
    surface_->setAppearance(appearance_,dark_,store_.imagePath(profile_.value("id").toString()));
    setProperty("darkTheme",dark_);setProperty("appearanceMaterial",appearance_.material);
    for(auto it=navigation_.begin();it!=navigation_.end();++it){const bool active=it.key()==route_;it.value()->setLightDefaultColor(active?QColor("#e8f0ff"):QColor(Qt::transparent));it.value()->setDarkDefaultColor(active?QColor("#2d4263"):QColor(Qt::transparent));it.value()->setLightTextColor(active?QColor("#2f76ff"):QColor("#60748d"));it.value()->setDarkTextColor(active?QColor("#76afff"):QColor("#c0cce0"));}
    tasks_->verticalHeader()->setDefaultSectionSize(appearance_.compact?48:64);
    for(int row=0;row<messages_->count();++row)messages_->item(row)->setSizeHint(QSize(0,appearance_.compact?78:100));
    for(auto* area:findChildren<ElaScrollArea*>())area->setIsAnimation(Qt::Vertical,animate());
    if(!animate()){pages_->stopTransition();if(drawerAnimation_){drawerAnimation_->stop();drawerAnimation_->deleteLater();if(currentTask_.isEmpty())detailOverlay_->hide();else drawer_->move(surface_->width()-drawer_->width(),0);}}
    opacityValue_->setText(QString::number(appearance_.opacity)+"%");blurValue_->setText(QString::number(appearance_.blur));maskValue_->setText(QString::number(appearance_.mask)+"%");
    opacitySlider_->setEnabled(appearance_.material!="plain");blurSlider_->setEnabled(appearance_.material!="plain");
    if(appearance_.background=="custom")setBanner(backgroundState_,surface_->backgroundAvailable()?QStringLiteral("使用本机缓存的自定义背景。"):QStringLiteral("自定义背景缓存不可用或无法读取，正在使用默认底色；可以重新导入。"),!surface_->backgroundAvailable());
    else setBanner(backgroundState_,QStringLiteral("外观按当前账号保存在本机，登录密码和令牌不会保存。"));
    if(save){store_.save(profile_.value("id").toString(),appearance_);if(store_.settings().status()!=QSettings::NoError)setBanner(backgroundState_,QStringLiteral("当前外观已应用，但本机偏好保存失败。"),true);}
}
void FluentWindow::syncSettings() {
    settingsSync_=true;
    auto choose=[](ElaComboBox* box,const QString& value){const int index=box->findData(value);box->setCurrentIndex(index<0?0:index);};
    choose(themeChoice_,appearance_.theme);choose(backgroundChoice_,appearance_.background);choose(materialChoice_,appearance_.material);choose(fitChoice_,appearance_.fit);
    opacitySlider_->setValue(appearance_.opacity);blurSlider_->setValue(appearance_.blur);maskSlider_->setValue(appearance_.mask);animationChoice_->setIsToggled(appearance_.animations);compactChoice_->setIsToggled(appearance_.compact);
    settingsSync_=false;
}
void FluentWindow::resetAppearance() {
    QMessageBox box(QMessageBox::Question,QStringLiteral("恢复默认外观"),QStringLiteral("恢复当前账号的默认外观？其他账号的偏好会保留。"),QMessageBox::Yes|QMessageBox::No,this);box.setObjectName("appearanceResetConfirm");box.setButtonText(QMessageBox::Yes,QStringLiteral("恢复"));box.setButtonText(QMessageBox::No,QStringLiteral("保留"));box.setDefaultButton(QMessageBox::No);
    const QString owner=profile_.value("id").toString();if(box.exec()!=QMessageBox::Yes||owner!=profile_.value("id").toString())return;
    appearance_=Appearance{};syncSettings();applyAppearance();notify(QStringLiteral("已恢复默认外观。"));
}
void FluentWindow::chooseBackground() {
    if(!client_.isAuthenticated())return;
    const QString owner=profile_.value("id").toString();const QString path=QFileDialog::getOpenFileName(this,QStringLiteral("选择桌面背景"),{},QStringLiteral("背景图片 (*.png *.jpg *.jpeg *.webp)"));
    if(!path.isEmpty()&&owner==profile_.value("id").toString())importBackground(path);
}
bool FluentWindow::importBackground(const QString& path) {
    if(!client_.isAuthenticated())return false;
    QString error;if(!store_.importImage(profile_.value("id").toString(),path,&error)){setBanner(backgroundState_,error,true);notify(error,true);return false;}
    appearance_.background="custom";syncSettings();applyAppearance();notify(QStringLiteral("背景已导入，本机缓存可在下次登录继续使用。"));return true;
}
} // namespace gamenotify::desktop
