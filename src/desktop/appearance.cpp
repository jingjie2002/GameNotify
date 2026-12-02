#include "desktop/appearance.h"

#include <QDir>
#include <QFileInfo>
#include <QImageReader>
#include <QPainter>
#include <QPainterPath>
#include <QSaveFile>
#include <QStandardPaths>
#include <QRegularExpression>
#include <QResizeEvent>
#include <windows.h>
#include <algorithm>

namespace gamenotify::desktop {
namespace {
QString key(const QString& id) {
    return QRegularExpression("^[1-9][0-9]*$").match(id).hasMatch() ? "accounts/" + id + "/" : "guest/";
}
int bounded(QSettings& settings, const QString& key, int fallback, int low, int high) {
    return std::clamp(settings.value(key, fallback).toInt(), low, high);
}
}

AppearanceStore::AppearanceStore(QString directory) {
    if (directory.isEmpty()) directory = qEnvironmentVariable("GAMENOTIFY_PREFS_DIR");
    if (directory.isEmpty()) directory = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    directory_ = QDir(directory).absolutePath();
    QDir().mkpath(directory_);
    settings_ = std::make_unique<QSettings>(QDir(directory_).filePath("appearance.ini"), QSettings::IniFormat);
    settings_->setIniCodec("UTF-8");
}
Appearance AppearanceStore::load(const QString& accountId) const {
    Appearance a;
    const QString p = key(accountId);
    a.theme = settings_->value(p + "theme", a.theme).toString();
    if (a.theme != "light" && a.theme != "dark" && a.theme != "system") a.theme = "light";
    a.background = settings_->value(p + "background", a.background).toString();
    if (!QStringList{"none", "mist", "dusk", "aurora", "custom"}.contains(a.background)) a.background = "none";
    a.material = settings_->value(p + "material", a.material).toString();
    if (!QStringList{"plain", "glass", "soft"}.contains(a.material)) a.material = "plain";
    a.fit = settings_->value(p + "fit", a.fit).toString() == "contain" ? "contain" : "cover";
    a.opacity = bounded(*settings_, p + "opacity", a.opacity, 65, 100);
    a.blur = bounded(*settings_, p + "blur", a.blur, 0, 32);
    a.mask = bounded(*settings_, p + "mask", a.mask, 0, 55);
    a.compact = settings_->value(p + "compact", false).toBool();
    a.animations = settings_->value(p + "animations", true).toBool();
    return a;
}
void AppearanceStore::save(const QString& accountId, const Appearance& a) {
    const QString p = key(accountId);
    settings_->setValue(p + "theme", a.theme);
    settings_->setValue(p + "background", a.background);
    settings_->setValue(p + "material", a.material);
    settings_->setValue(p + "fit", a.fit);
    settings_->setValue(p + "opacity", a.opacity);
    settings_->setValue(p + "blur", a.blur);
    settings_->setValue(p + "mask", a.mask);
    settings_->setValue(p + "compact", a.compact);
    settings_->setValue(p + "animations", a.animations);
    settings_->sync();
}
QString AppearanceStore::imagePath(const QString& accountId) const {
    if (!QRegularExpression("^[1-9][0-9]*$").match(accountId).hasMatch()) return {};
    return QDir(directory_).filePath("images/account-" + accountId + ".png");
}
bool AppearanceStore::importImage(const QString& accountId, const QString& path, QString* error) {
    const QFileInfo file(path);
    const QString destination = imagePath(accountId);
    if (destination.isEmpty() || !file.isFile() || file.size() <= 0 || file.size() > 10 * 1024 * 1024) {
        *error = QStringLiteral("请选择不超过 10 MB 的 PNG、JPEG 或 WebP 图片。"); return false;
    }
    QImageReader reader(path);
    reader.setAutoTransform(true);
    const QByteArray format = reader.format().toLower();
    const QSize size = reader.size();
    if ((format != "png" && format != "jpeg" && format != "webp") || !size.isValid() ||
        size.width() > 8192 || size.height() > 8192 || qint64(size.width()) * size.height() > 32000000) {
        *error = QStringLiteral("图片无法读取或尺寸过大，请使用较小的 PNG、JPEG 或 WebP 图片。"); return false;
    }
    if (size.width() > 1920 || size.height() > 1920) reader.setScaledSize(size.scaled(1920, 1920, Qt::KeepAspectRatio));
    QImage image = reader.read();
    if (image.isNull()) { *error = QStringLiteral("图片内容无法读取，已保留原背景。"); return false; }
    if (image.width()>1920 || image.height()>1920) image=image.scaled(1920,1920,Qt::KeepAspectRatio,Qt::SmoothTransformation);
    QDir().mkpath(QFileInfo(destination).absolutePath());
    QSaveFile saved(destination);
    if (!saved.open(QIODevice::WriteOnly) || !image.save(&saved, "PNG") || !saved.commit()) {
        *error = QStringLiteral("无法保存背景图片，请检查本机存储权限。"); return false;
    }
    return true;
}
bool systemDark() {
    QSettings registry("HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", QSettings::NativeFormat);
    return registry.value("AppsUseLightTheme", 1).toInt() == 0;
}
bool systemAnimations() {
    BOOL enabled = TRUE;
    if (!SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &enabled, 0)) return true;
    return enabled;
}

std::optional<QPalette> systemContrastPalette() {
    HIGHCONTRASTW settings{};
    settings.cbSize = sizeof(settings);
    if (!SystemParametersInfoW(SPI_GETHIGHCONTRAST, settings.cbSize, &settings, 0) ||
        !(settings.dwFlags & HCF_HIGHCONTRASTON)) return std::nullopt;

    const auto systemColor = [](int role) {
        const auto value = GetSysColor(role);
        return QColor(GetRValue(value), GetGValue(value), GetBValue(value));
    };
    const auto background = systemColor(COLOR_WINDOW);
    const auto foreground = systemColor(COLOR_WINDOWTEXT);
    QPalette palette(background, background);
    palette.setColor(QPalette::Base, background);
    palette.setColor(QPalette::WindowText, foreground);
    palette.setColor(QPalette::Text, foreground);
    palette.setColor(QPalette::ButtonText, foreground);
    palette.setColor(QPalette::PlaceholderText, foreground);
    palette.setColor(QPalette::Highlight, systemColor(COLOR_HIGHLIGHT));
    palette.setColor(QPalette::HighlightedText, systemColor(COLOR_HIGHLIGHTTEXT));
    palette.setColor(QPalette::Link, systemColor(COLOR_HOTLIGHT));
    return palette;
}

QImage blurImage(const QImage& input, int radius) {
    QImage image = input.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    if (radius < 1 || image.isNull()) return image;
    const int width = image.width(), height = image.height();
    QImage temporary(image.size(), image.format());
    auto pass = [&](const QImage& source, QImage& target, bool horizontal) {
        const int length = horizontal ? width : height, lines = horizontal ? height : width;
        const int divisor = radius * 2 + 1;
        for (int line = 0; line < lines; ++line) {
            auto pixel = [&](int offset) {
                offset = std::clamp(offset, 0, length - 1);
                return reinterpret_cast<const QRgb*>(source.constScanLine(horizontal ? line : offset))[horizontal ? offset : line];
            };
            int a = 0, r = 0, g = 0, b = 0;
            for (int offset = -radius; offset <= radius; ++offset) { const auto p = pixel(offset); a += qAlpha(p); r += qRed(p); g += qGreen(p); b += qBlue(p); }
            for (int offset = 0; offset < length; ++offset) {
                reinterpret_cast<QRgb*>(target.scanLine(horizontal ? line : offset))[horizontal ? offset : line] = qRgba(r / divisor, g / divisor, b / divisor, a / divisor);
                const auto old = pixel(offset - radius), next = pixel(offset + radius + 1);
                a += qAlpha(next) - qAlpha(old); r += qRed(next) - qRed(old); g += qGreen(next) - qGreen(old); b += qBlue(next) - qBlue(old);
            }
        }
    };
    for (int i = 0; i < 2; ++i) { pass(image, temporary, true); pass(temporary, image, false); }
    return image;
}

BackgroundSurface::BackgroundSurface(QWidget* parent) : QWidget(parent) {
    setObjectName("backgroundSurface");
    rebuildTimer_.setSingleShot(true);
    rebuildTimer_.setInterval(100);
    connect(&rebuildTimer_, &QTimer::timeout, this, [this] { rebuild(); });
}
void BackgroundSurface::setAppearance(const Appearance& appearance, bool dark, const QString& imagePath, bool highContrast) {
    const bool contrastChanged = highContrast_ != highContrast;
    highContrast_ = highContrast;
    if (highContrast_) {
        rebuildTimer_.stop();
        update();
        for (auto* panel : findChildren<QWidget*>()) panel->update();
        return;
    }
    const QString path = appearance.background == "none" ? QString() : appearance.background == "custom" ? imagePath : ":/backgrounds/" + appearance.background + ".svg";
    const QDateTime modified=appearance.background=="custom"?QFileInfo(path).lastModified():QDateTime();
    const bool sourceChanged=path!=path_||modified!=loadedModified_;
    const bool pixelsChanged=contrastChanged||sourceChanged||dark_!=dark||appearance_.fit!=appearance.fit||appearance_.mask!=appearance.mask||appearance_.blur!=appearance.blur||appearance_.material!=appearance.material;
    appearance_=appearance;dark_=dark;
    if(sourceChanged){path_=path;loadedModified_=modified;original_=path.isEmpty()?QImage():QImage(path);}
    if(sourceChanged||background_.isNull()){rebuildTimer_.stop();rebuild();}
    else if(pixelsChanged)rebuildTimer_.start(35);
    update();for(auto* panel:findChildren<QWidget*>())panel->update();
}
void BackgroundSurface::rebuild() {
    if (size().isEmpty()) return;
    const QSize target = width()>1600 || height()>1600 ? size().scaled(1600,1600,Qt::KeepAspectRatio) : size();
    background_ = QImage(target, QImage::Format_ARGB32_Premultiplied);
    background_.fill(dark_ ? QColor("#171e21") : QColor("#ffffff"));
    if (!original_.isNull()) {
        const QSize scaled = original_.size().scaled(target, appearance_.fit == "contain" ? Qt::KeepAspectRatio : Qt::KeepAspectRatioByExpanding);
        const QPoint origin((target.width() - scaled.width()) / 2, (target.height() - scaled.height()) / 2);
        QPainter p(&background_); p.setRenderHint(QPainter::SmoothPixmapTransform);
        p.drawImage(QRect(origin, scaled), original_);
        p.fillRect(background_.rect(), QColor(dark_ ? 8 : 245, dark_ ? 13 : 248, dark_ ? 25 : 255, appearance_.mask * 255 / 100));
    }
    const QSize blurSize = target.width()>900 || target.height()>900 ? target.scaled(900,900,Qt::KeepAspectRatio) : target;
    const QImage small = background_.scaled(blurSize, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    const int radius = appearance_.material == "plain" ? 0 : qRound((appearance_.blur+(appearance_.material=="soft"?6:0)) * double(blurSize.width()) / width());
    blurred_ = blurImage(small, radius);
    ++rebuildCount_;
    update();
    for (auto* panel : findChildren<QWidget*>()) panel->update();
}
void BackgroundSurface::paintEvent(QPaintEvent*) {
    QPainter painter(this); painter.setRenderHint(QPainter::SmoothPixmapTransform);
    if (highContrast_) painter.fillRect(rect(), palette().color(QPalette::Window));
    else if (background_.isNull()) painter.fillRect(rect(), dark_ ? QColor("#171e21") : QColor("#ffffff"));
    else painter.drawImage(rect(), background_);
}
void BackgroundSurface::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    if (!highContrast_) rebuildTimer_.start();
}
void BackgroundSurface::paintPanel(QPainter& painter, QWidget* panel, const QRect& rect, int radius) const {
    const auto name = panel->objectName();
    const bool rail = name == "workspaceRail";
    const bool secondary = name == "taskInspection" || name == "createPreview" ||
                           name == "inboxReading" || name == "loginIdentity" ||
                           name == "diagnosticsHealth" || name == "accountSummary";
    if (highContrast_) {
        painter.fillRect(rect, palette().color(QPalette::Window));
        painter.setPen(palette().color(QPalette::WindowText));
        if (rail) painter.drawLine(rect.topRight(), rect.bottomRight());
        if (secondary && name != "diagnosticsHealth") painter.drawLine(rect.topLeft(), rect.bottomLeft());
        return;
    }
    if (appearance_.material == "plain" && appearance_.background == "none") {
        const QColor fill(rail ? (dark_ ? "#1c2828" : "#f0f4f3")
                               : secondary ? (dark_ ? "#202b2e" : "#f7faf9") : (dark_ ? "#171e21" : "#ffffff"));
        painter.fillRect(rect, fill);
        painter.setPen(QColor(dark_ ? "#354644" : "#dce5e2"));
        if (rail) painter.drawLine(rect.topRight(), rect.bottomRight());
        if (secondary && name != "diagnosticsHealth") painter.drawLine(rect.topLeft(), rect.bottomLeft());
        return;
    }
    painter.setRenderHint(QPainter::Antialiasing);
    QPainterPath clip; clip.addRoundedRect(QRectF(rect).adjusted(.5, .5, -.5, -.5), radius, radius);
    painter.setClipPath(clip);
    const bool glass = appearance_.material != "plain";
    if (glass && !blurred_.isNull()) {
        const QPoint origin = panel->mapTo(const_cast<BackgroundSurface*>(this), QPoint());
        const QRectF source(double(origin.x()) * blurred_.width() / width(), double(origin.y()) * blurred_.height() / height(),
                            double(rect.width()) * blurred_.width() / width(), double(rect.height()) * blurred_.height() / height());
        painter.drawImage(QRectF(rect), blurred_, source);
    }
    QColor fill(appearance_.material=="soft" ? (dark_?"#273639":"#f5f9f8") : (dark_ ? "#202b2e" : "#ffffff"));
    fill.setAlpha(glass ? appearance_.opacity * 255 / 100 : 255);
    painter.fillPath(clip, fill);
    painter.setClipping(false);
    painter.setPen(QPen(dark_ ? QColor(111, 136, 129, 85) : QColor(165, 187, 181, 105), 1));
    painter.drawPath(clip);
}
Panel::Panel(BackgroundSurface* surface, QWidget* parent) : QWidget(parent), surface_(surface) { setObjectName("surfacePanel"); }
void Panel::paintEvent(QPaintEvent*) { QPainter painter(this); surface_->paintPanel(painter, this, rect()); }
} // namespace gamenotify::desktop
