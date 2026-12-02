#pragma once

#include <QDir>
#include <QJsonObject>
#include <QMap>
#include <QVector>

namespace gamenotify::desktop {

struct CreationAttempt {
    QString requestId;
    QJsonObject data;
    QMap<QString, QString> players;
    bool immediate = false;
    bool durable = false;
};

class CreationJournal {
public:
    struct Records {
        QVector<CreationAttempt> attempts;
        bool unreadable = false;
    };

    explicit CreationJournal(const QString& preferences);
    Records load(const QByteArray& key) const;
    bool save(const QByteArray& key, const CreationAttempt& attempt) const;
    bool remove(const QByteArray& key, const QString& requestId) const;

private:
    QDir directory(const QByteArray& key) const;
    QDir root_;
};

}  // namespace gamenotify::desktop
