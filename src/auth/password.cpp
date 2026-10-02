#include "auth/password.h"

#include <QRegularExpression>
#include <windows.h>
#include <bcrypt.h>

#include <stdexcept>

namespace gamenotify::auth {
namespace {

QByteArray derive(const QString& password, QByteArray salt, int iterations) {
    BCRYPT_ALG_HANDLE algorithm = nullptr;
    if (BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, nullptr,
                                   BCRYPT_ALG_HANDLE_HMAC_FLAG) < 0) {
        throw std::runtime_error("password provider unavailable");
    }
    QByteArray bytes = password.toUtf8();
    QByteArray result(32, '\0');
    const NTSTATUS status = BCryptDeriveKeyPBKDF2(algorithm,
        reinterpret_cast<PUCHAR>(bytes.data()), static_cast<ULONG>(bytes.size()),
        reinterpret_cast<PUCHAR>(salt.data()), static_cast<ULONG>(salt.size()),
        static_cast<ULONGLONG>(iterations), reinterpret_cast<PUCHAR>(result.data()),
        static_cast<ULONG>(result.size()), 0);
    SecureZeroMemory(bytes.data(), static_cast<SIZE_T>(bytes.size()));
    BCryptCloseAlgorithmProvider(algorithm, 0);
    if (status < 0) throw std::runtime_error("password derivation failed");
    return result;
}

}  // namespace

QByteArray randomBytes(int count) {
    if (count < 1 || count > 1024) throw std::invalid_argument("invalid random size");
    QByteArray bytes(count, '\0');
    if (BCryptGenRandom(nullptr, reinterpret_cast<PUCHAR>(bytes.data()),
                        static_cast<ULONG>(bytes.size()), BCRYPT_USE_SYSTEM_PREFERRED_RNG) < 0) {
        throw std::runtime_error("secure random generator unavailable");
    }
    return bytes;
}

bool constantTimeEqual(const QByteArray& left, const QByteArray& right) {
    if (left.size() != right.size()) return false;
    volatile unsigned int difference = 0;
    for (int i = 0; i < left.size(); ++i) {
        difference |= static_cast<unsigned char>(left.at(i)) ^
                      static_cast<unsigned char>(right.at(i));
    }
    return difference == 0;
}

void validateNewPassword(const QString& password) {
    const int count = password.toUcs4().size();
    if (count < kMinimumPasswordCharacters || count > 256 || password.toUtf8().size() > 1024) {
        throw std::invalid_argument("password must contain 6..256 characters, at most 1024 UTF-8 bytes");
    }
}

QString hashPassword(const QString& password) {
    validateNewPassword(password);
    const QByteArray salt = randomBytes(16);
    return QStringLiteral("pbkdf2-sha256$%1$%2$%3").arg(kPasswordIterations)
        .arg(QString::fromLatin1(salt.toHex()), QString::fromLatin1(derive(password, salt, kPasswordIterations).toHex()));
}

bool verifyPassword(const QString& password, const QString& encoded) {
    static const QRegularExpression pattern(
        QStringLiteral("^pbkdf2-sha256\\$([0-9]{6,7})\\$([0-9a-f]{32})\\$([0-9a-f]{64})$"));
    const auto match = pattern.match(encoded);
    if (!match.hasMatch() || password.toUtf8().size() > 1024) return false;
    const int iterations = match.captured(1).toInt();
    if (iterations < kPasswordIterations || iterations > 1000000) return false;
    const QByteArray actual = derive(password, QByteArray::fromHex(match.captured(2).toLatin1()), iterations);
    return constantTimeEqual(actual, QByteArray::fromHex(match.captured(3).toLatin1()));
}

}  // namespace gamenotify::auth
