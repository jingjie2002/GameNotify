#pragma once

#include <QByteArray>
#include <QString>
#include <optional>

namespace gamenotify::protocol {

constexpr int kMaxPayloadBytes = 1024 * 1024;
constexpr int kMaxBufferedBytes = 2 * 1024 * 1024;

QByteArray encodeFrame(const QByteArray& payload);

class FrameDecoder {
public:
    bool append(const QByteArray& data, QString* error);
    std::optional<QByteArray> take(QString* error);
    int bufferedBytes() const { return buffer_.size(); }

private:
    QByteArray buffer_;
};

}  // namespace gamenotify::protocol
