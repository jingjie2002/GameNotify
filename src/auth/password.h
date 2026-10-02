#pragma once

#include <QByteArray>
#include <QString>

namespace gamenotify::auth {
inline constexpr int kMinimumPasswordCharacters = 6;

constexpr int kPasswordIterations = 600000;
QByteArray randomBytes(int count);
QString hashPassword(const QString& password);
bool verifyPassword(const QString& password, const QString& encoded);
bool constantTimeEqual(const QByteArray& left, const QByteArray& right);
void validateNewPassword(const QString& password);

}  // namespace gamenotify::auth
