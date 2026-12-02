#pragma once

#include <QColor>
#include <QImage>
#include <QPalette>
#include <QSettings>
#include <QWidget>
#include <QTimer>
#include <QDateTime>
#include <memory>
#include <optional>

namespace gamenotify::desktop {

struct Appearance {
    QString theme = "light";
    QString background = "none";
    QString material = "plain";
    QString fit = "cover";
    int opacity = 90;
    int blur = 14;
    int mask = 18;
    bool compact = false;
    bool animations = true;
};

class AppearanceStore {
public:
    explicit AppearanceStore(QString directory = {});
    Appearance load(const QString& accountId) const;
    void save(const QString& accountId, const Appearance& value);
    bool importImage(const QString& accountId, const QString& path, QString* error);
    QString imagePath(const QString& accountId) const;
    QString directory() const { return directory_; }
    QSettings& settings() { return *settings_; }
private:
    QString directory_;
    std::unique_ptr<QSettings> settings_;
};

bool systemDark();
bool systemAnimations();
std::optional<QPalette> systemContrastPalette();
QImage blurImage(const QImage& input, int radius);

class BackgroundSurface : public QWidget {
public:
    explicit BackgroundSurface(QWidget* parent = nullptr);
    void setAppearance(const Appearance& appearance, bool dark, const QString& imagePath = {}, bool highContrast = false);
    const Appearance& appearance() const { return appearance_; }
    bool dark() const { return dark_; }
    bool backgroundAvailable() const { return !original_.isNull(); }
    void paintPanel(QPainter& painter, QWidget* panel, const QRect& rect, int radius = 12) const;
    int rebuildCount() const { return rebuildCount_; }
protected:
    void paintEvent(QPaintEvent*) override;
    void resizeEvent(QResizeEvent*) override;
private:
    void rebuild();
    Appearance appearance_;
    bool dark_ = false;
    bool highContrast_ = false;
    QImage original_, background_, blurred_;
    QString path_;
    QDateTime loadedModified_;
    QTimer rebuildTimer_;
    int rebuildCount_ = 0;
};

class Panel : public QWidget {
public:
    explicit Panel(BackgroundSurface* surface, QWidget* parent = nullptr);
protected:
    void paintEvent(QPaintEvent*) override;
private:
    BackgroundSurface* surface_;
};

} // namespace gamenotify::desktop
