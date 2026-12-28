// Copyright 2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <QPainter>
#include <QPainterPath>
#include "citra_qt/util/achievement_icon.h"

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
