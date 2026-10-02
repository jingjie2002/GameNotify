#include "launcher/icon.h"
#include <QPainter>
namespace gamenotify::launcher {
QIcon applicationIcon() {
    QPixmap image(64,64); image.fill(Qt::transparent);
    QPainter painter(&image); painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(Qt::NoPen); painter.setBrush(QColor("#2f76ff")); painter.drawRoundedRect(QRectF(2,2,60,60),15,15);
    QFont font(QStringLiteral("Segoe UI")); font.setPixelSize(27); font.setBold(true); painter.setFont(font); painter.setPen(Qt::white);
    painter.drawText(image.rect(),Qt::AlignCenter,QStringLiteral("GN"));
    return QIcon(image);
}
}
