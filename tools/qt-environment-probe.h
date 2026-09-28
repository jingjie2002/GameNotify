#pragma once

// Included only by the downloaded Ela example for the optional local check.
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPixmap>
#include <QPointer>
#include <QTimer>
#include <utility>
#include "ElaTheme.h"

namespace gamenotify::environment {
class QtProbe : public QObject {
public:
    explicit QtProbe(QString output, QObject* parent)
        : QObject(parent), output_(std::move(output)) {
        QTimer::singleShot(1800, this, [this] { begin(); });
    }

private:
    struct Step { const char* page; const char* image; bool dark; bool resize; };
    const Step steps_[8] = {
        {"T_Home", "home-light.png", false, false},
        {"T_BaseComponents", "controls-light.png", false, false},
        {"T_Card", "cards-light.png", false, false},
        {"T_TableView", "table-light.png", false, false},
        {"T_Popup", "popup-light.png", false, false},
        {"T_Setting", "settings-light.png", false, false},
        {"T_BaseComponents", "controls-dark.png", true, false},
        {"T_Home", "home-resized.png", false, true}
    };

    void finish(const QString& error = {}) {
        report_.insert("passed", error.isEmpty());
        report_.insert("error", error);
        report_.insert("checks", checks_);
        QDir().mkpath(output_);
        QFile file(QDir(output_).filePath("runtime.json"));
        if (!file.open(QIODevice::WriteOnly) ||
            file.write(QJsonDocument(report_).toJson(QJsonDocument::Indented)) < 0) {
            QCoreApplication::exit(3);
            return;
        }
        file.close();
        if (error.isEmpty() && window_) {
            window_->setIsDefaultClosed(true);
            window_->close();
        }
        QCoreApplication::exit(error.isEmpty() ? 0 : 2);
    }

    void begin() {
        report_.insert("qt_runtime", qVersion());
        report_.insert("platform", QGuiApplication::platformName());
        report_.insert("pointer_bits", int(sizeof(void*) * 8));
        report_.insert("library_paths", QJsonArray::fromStringList(QCoreApplication::libraryPaths()));
        for (auto* candidate : QApplication::topLevelWidgets()) {
            if (auto* found = qobject_cast<MainWindow*>(candidate)) window_ = found;
        }
        if (!window_ || !window_->isVisible() || QGuiApplication::platformName() != "windows") {
            finish("Visible Windows platform example window was not found.");
            return;
        }
        report_.insert("device_pixel_ratio", window_->devicePixelRatioF());
        QDir().mkpath(output_);
        next();
    }

    void next() {
        if (index_ == 8) { finish(); return; }
        const auto& step = steps_[index_];
        page_.clear();
        for (auto* candidate : window_->findChildren<QWidget*>()) {
            if (QString::fromLatin1(candidate->metaObject()->className()) == step.page) {
                page_ = candidate;
                break;
            }
        }
        if (!page_ || page_->property("ElaPageKey").toString().isEmpty()) {
            finish(QStringLiteral("Example page was not registered: ") + step.page);
            return;
        }
        eTheme->setThemeMode(step.dark ? ElaThemeType::Dark : ElaThemeType::Light);
        if (step.resize) window_->resize(1000, 700);
        window_->navigation(page_->property("ElaPageKey").toString());
        QTimer::singleShot(1100, this, [this] { capture(); });
    }

    void capture() {
        const auto& step = steps_[index_];
        const QString imagePath = QDir(output_).filePath(step.image);
        const QPixmap screenshot = window_->grab();
        const bool passed = page_ && page_->isVisibleTo(window_) &&
            window_->getCurrentNavigationPageKey() == page_->property("ElaPageKey").toString() &&
            eTheme->getThemeMode() == (step.dark ? ElaThemeType::Dark : ElaThemeType::Light) &&
            !screenshot.isNull() && screenshot.save(imagePath);
        checks_.append(QJsonObject{{"page", step.page}, {"image", step.image},
                                  {"dark", step.dark}, {"passed", passed},
                                  {"width", window_->width()}, {"height", window_->height()}});
        if (!passed) { finish(QStringLiteral("Navigation/render check failed: ") + step.page); return; }
        ++index_;
        next();
    }

    QString output_;
    QPointer<MainWindow> window_;
    QPointer<QWidget> page_;
    QJsonObject report_;
    QJsonArray checks_;
    int index_ = 0;
};

static void registerQtProbe() {
    const auto args = QCoreApplication::arguments();
    const int index = args.indexOf(QStringLiteral("--environment-check"));
    if (index < 0) return;
    if (index + 1 >= args.size()) { QCoreApplication::exit(2); return; }
    new QtProbe(args.at(index + 1), QCoreApplication::instance());
}
Q_COREAPP_STARTUP_FUNCTION(registerQtProbe)
}  // namespace gamenotify::environment
