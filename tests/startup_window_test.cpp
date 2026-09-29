#include "desktop/fluent_window.h"
#include <ElaApplication.h>
#include <QApplication>
#include <QEvent>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLineEdit>
#include <QTemporaryDir>
#include <QTimer>
#include <iostream>

class WindowShows : public QObject {
public:
    QJsonArray events;
    bool constructing = true;
    bool eventFilter(QObject* object, QEvent* event) override {
        if (event->type() == QEvent::Show) {
            auto* widget = qobject_cast<QWidget*>(object);
            if (widget && widget->isWindow()) {
                events.append(QJsonObject{{"class", widget->metaObject()->className()},
                    {"name", widget->objectName()}, {"constructing", constructing},
                    {"line_edit", qobject_cast<QLineEdit*>(widget) != nullptr}});
            }
        }
        return QObject::eventFilter(object, event);
    }
};

int main(int argc, char** argv) {
    QApplication app(argc, argv);
    app.setOrganizationName("GameNotify");
    app.setApplicationName("GameNotify-startup-test");
    QTemporaryDir preferences;
    if (!preferences.isValid()) return 2;
    qputenv("GAMENOTIFY_PREFS_DIR", preferences.path().toUtf8());
    eApp->init();
    WindowShows shows;
    app.installEventFilter(&shows);
    gamenotify::desktop::FluentWindow window;
    const int premature = shows.events.count();
    shows.constructing = false;
    window.show();
    QTimer::singleShot(300, &app, &QApplication::quit);
    app.exec();
    int inputWindows = 0;
    for (const auto& event : shows.events) if (event.toObject().value("line_edit").toBool()) ++inputWindows;
    const bool passed = premature == 0 && inputWindows == 0 && shows.events.count() == 1;
    const auto result = QJsonDocument(QJsonObject{{"passed", passed}, {"premature_windows", premature},
        {"top_level_input_windows", inputWindows}, {"show_events", shows.events}}).toJson();
    std::cout << result.constData();
    return passed ? 0 : 1;
}
