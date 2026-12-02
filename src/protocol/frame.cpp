#include "protocol/frame.h"

#include <QtEndian>
#include <cstring>
#include <stdexcept>

namespace gamenotify::protocol {

QByteArray encodeFrame(const QByteArray& payload) {
    if (payload.isEmpty() || payload.size() > kMaxPayloadBytes) {
        throw std::invalid_argument("payload length must be between 1 byte and 1 MiB");
    }
    QByteArray framed(4, Qt::Uninitialized);
    qToBigEndian<quint32>(static_cast<quint32>(payload.size()),
                          reinterpret_cast<uchar*>(framed.data()));
    framed.append(payload);
    return framed;
}

bool FrameDecoder::append(const QByteArray& data, QString* error) {
    if (data.size() > kMaxBufferedBytes - buffer_.size()) {
        if (error) *error = QStringLiteral("connection buffer limit exceeded");
        return false;
    }
    buffer_.append(data);
    return true;
}

std::optional<QByteArray> FrameDecoder::take(QString* error) {
    if (buffer_.size() < 4) return std::nullopt;
    const quint32 length = qFromBigEndian<quint32>(
        reinterpret_cast<const uchar*>(buffer_.constData()));
    if (length == 0 || length > static_cast<quint32>(kMaxPayloadBytes)) {
        if (error) *error = QStringLiteral("invalid frame length");
        return std::nullopt;
    }
    if (buffer_.size() < static_cast<int>(length) + 4) return std::nullopt;
    QByteArray payload = buffer_.mid(4, static_cast<int>(length));
    const int consumed = static_cast<int>(length) + 4;
    if (buffer_.size() == consumed) buffer_.clear();
    else buffer_.remove(0, consumed);
    return payload;
}

}  // namespace gamenotify::protocol
