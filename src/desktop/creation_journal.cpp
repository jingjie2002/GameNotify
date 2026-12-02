#include "desktop/creation_journal.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLockFile>
#include <QSaveFile>
#include <QUuid>

#include <windows.h>
#include <dpapi.h>

namespace gamenotify::desktop {
namespace {

constexpr int kMaximumRecords = 12;
constexpr qint64 kMaximumFileBytes = 128 * 1024;
const QString kExtension = ".pending";

bool validId(const QString& id) {
    const QUuid parsed(id);
    return !parsed.isNull() && parsed.toString(QUuid::WithoutBraces) == id;
}

QByteArray protect(const QByteArray& data, const QByteArray& key, bool encrypt) {
    DATA_BLOB input{static_cast<DWORD>(data.size()), reinterpret_cast<BYTE*>(const_cast<char*>(data.constData()))};
    DATA_BLOB entropy{static_cast<DWORD>(key.size()), reinterpret_cast<BYTE*>(const_cast<char*>(key.constData()))};
    DATA_BLOB output{};
    const bool ok = encrypt
        ? CryptProtectData(&input, nullptr, &entropy, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &output)
        : CryptUnprotectData(&input, nullptr, &entropy, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &output);
    QByteArray bytes;
    if (ok && output.cbData <= kMaximumFileBytes) {
        bytes = QByteArray(reinterpret_cast<const char*>(output.pbData), static_cast<int>(output.cbData));
    }
    if (output.pbData) {
        if (!encrypt) SecureZeroMemory(output.pbData, output.cbData);
        LocalFree(output.pbData);
    }
    return bytes;
}

bool readAttempt(const QFileInfo& entry, const QByteArray& key, CreationAttempt& attempt) {
    const QString id = entry.completeBaseName();
    if (!validId(id) || entry.isSymLink() || entry.size() <= 0 || entry.size() > kMaximumFileBytes) return false;
    QFile file(entry.absoluteFilePath());
    if (!file.open(QIODevice::ReadOnly)) return false;
    const auto encrypted = file.read(kMaximumFileBytes + 1);
    if (encrypted.size() > kMaximumFileBytes || file.error() != QFile::NoError) return false;
    auto plain = protect(encrypted, key, false);
    const auto record = QJsonDocument::fromJson(plain).object();
    plain.fill('\0');
    const auto data = record.value("data").toObject();
    const auto ids = data.value("player_ids").toArray();
    const auto names = record.value("players").toObject();
    if (record.value("version").toInt() != 1 || record.value("request_id") != id ||
        !record.value("immediate").isBool() || !data.value("title").isString() || !data.value("body").isString() ||
        !QDateTime::fromString(data.value("execute_at").toString(), Qt::ISODateWithMs).isValid() ||
        ids.isEmpty() || ids.size() > 100 || names.size() != ids.size()) return false;
    QMap<QString, QString> players;
    for (const auto& target : ids) {
        const auto playerId = target.toString();
        if (playerId.isEmpty() || !names.value(playerId).isString()) return false;
        players.insert(playerId, names.value(playerId).toString());
    }
    if (players.size() != ids.size()) return false;
    attempt = {id, data, players, record.value("immediate").toBool(), true};
    return true;
}

}  // namespace

CreationJournal::CreationJournal(const QString& preferences)
    : root_(QDir(preferences).filePath("pending-notices")) {}

QDir CreationJournal::directory(const QByteArray& key) const {
    // The path is a one-way lookup. The key is needed as DPAPI entropy and stays off disk.
    const auto id = QCryptographicHash::hash(key, QCryptographicHash::Sha256).toHex();
    return QDir(root_.filePath(QString::fromLatin1(id)));
}

CreationJournal::Records CreationJournal::load(const QByteArray& key) const {
    Records result;
    if (key.size() != 32) return result;
    const auto folder = directory(key);
    if (!folder.exists()) {
        result.unreadable = (QFileInfo::exists(root_.absolutePath()) && !root_.exists()) ||
                            QFileInfo::exists(folder.absolutePath());
        return result;
    }
    if (!folder.isReadable()) {
        result.unreadable = true;
        return result;
    }
    const auto files = folder.entryInfoList({"*" + kExtension}, QDir::Files, QDir::Time);
    result.unreadable = files.size() > kMaximumRecords;
    for (int i = 0; i < qMin(files.size(), kMaximumRecords); ++i) {
        CreationAttempt attempt;
        if (readAttempt(files.at(i), key, attempt)) result.attempts.append(std::move(attempt));
        else result.unreadable = true;
    }
    return result;
}

bool CreationJournal::save(const QByteArray& key, const CreationAttempt& attempt) const {
    if (key.size() != 32 || !validId(attempt.requestId)) return false;
    const auto folder = directory(key);
    if (!QDir().mkpath(folder.absolutePath())) return false;
    QJsonObject players;
    for (auto it = attempt.players.cbegin(); it != attempt.players.cend(); ++it) players.insert(it.key(), it.value());
    auto plain = QJsonDocument(QJsonObject{
        {"version", 1}, {"request_id", attempt.requestId}, {"data", attempt.data},
        {"players", players}, {"immediate", attempt.immediate}}).toJson(QJsonDocument::Compact);
    const auto encrypted = protect(plain, key, true);
    plain.fill('\0');
    if (encrypted.isEmpty()) return false;

    QLockFile writeLock(folder.filePath("write.lock"));
    writeLock.setStaleLockTime(0);
    if (!writeLock.tryLock(0)) return false;
    const auto path = folder.filePath(attempt.requestId + kExtension);
    if (!QFileInfo::exists(path) && folder.entryList({"*" + kExtension}, QDir::Files).size() >= kMaximumRecords) return false;
    QSaveFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(encrypted) == encrypted.size() && file.commit();
}

bool CreationJournal::remove(const QByteArray& key, const QString& requestId) const {
    if (key.size() != 32 || !validId(requestId)) return false;
    const auto path = directory(key).filePath(requestId + kExtension);
    return !QFileInfo::exists(path) || QFile::remove(path);
}

}  // namespace gamenotify::desktop
