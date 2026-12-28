// Copyright 2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <QImage>
#include <QPainter>
#include <QPainterPath>
#include "citra_qt/util/achievement_icon.h"
#include "common/file_util.h"

QPixmap CreateTrophyPixmap(int size, qreal device_pixel_ratio, bool unlocked) {
    QPixmap pixmap(QSize(size, size) * device_pixel_ratio);
    pixmap.setDevicePixelRatio(device_pixel_ratio);
    pixmap.fill(Qt::transparent);

    const QColor color = unlocked ? QColor(242, 182, 50) : QColor(128, 128, 128, 140);

    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing);
    // Drawn on a 48x48 grid
    painter.scale(size / 48.0, size / 48.0);

    painter.setPen(QPen(color, 3));
    painter.setBrush(Qt::NoBrush);
    painter.drawArc(QRectF(5, 9, 14, 14), 90 * 16, 180 * 16);
    painter.drawArc(QRectF(29, 9, 14, 14), -90 * 16, 180 * 16);

    QPainterPath shape;
    shape.moveTo(13, 5);
    shape.lineTo(35, 5);
    shape.lineTo(35, 16);
    shape.cubicTo(35, 24, 30, 29, 26, 30);
    shape.lineTo(26, 37);
    shape.lineTo(33, 37);
    shape.lineTo(33, 43);
    shape.lineTo(15, 43);
    shape.lineTo(15, 37);
    shape.lineTo(22, 37);
    shape.lineTo(22, 30);
    shape.cubicTo(18, 29, 13, 24, 13, 16);
    shape.closeSubpath();
    painter.fillPath(shape, color);
    return pixmap;
}

QPixmap LoadAchievementPixmap(quint64 title_id, const QString& id) {
    // IDs come from a file, so they must not be able to point to another directory
    if (id.contains(QLatin1Char('/')) || id.contains(QLatin1Char('\\'))) {
        return {};
    }
    const QString directory =
        QStringLiteral("%1").arg(title_id, 16, 16, QLatin1Char('0')).toUpper();
    const QString name = QStringLiteral("icons/%1/%2.png").arg(directory, id);
    const QString user_directory =
        QString::fromStdString(FileUtil::GetUserPath(FileUtil::UserPath::AchievementsDir));

    QPixmap pixmap(user_directory + name);
    if (pixmap.isNull()) {
        pixmap.load(QStringLiteral(":/achievements/") + name);
    }
    return pixmap;
}

QPixmap ToLockedPixmap(const QPixmap& pixmap) {
    QImage image = pixmap.toImage().convertToFormat(QImage::Format_ARGB32);
    for (int y = 0; y < image.height(); ++y) {
        auto* line = reinterpret_cast<QRgb*>(image.scanLine(y));
        for (int x = 0; x < image.width(); ++x) {
            const int gray = 38 + qGray(line[x]) * 52 / 100;
            line[x] = qRgba(gray, gray, gray, qAlpha(line[x]));
        }
    }
    QPixmap result = QPixmap::fromImage(image);
    result.setDevicePixelRatio(pixmap.devicePixelRatio());
    return result;
}
