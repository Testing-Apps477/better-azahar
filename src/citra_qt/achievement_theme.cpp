// Copyright 2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <cmath>
#include <numbers>
#include <QFontDatabase>
#include <QFontMetricsF>
#include <QLinearGradient>
#include <QPainterPath>
#include <QPolygonF>
#include <QTextLayout>
#include <QTextOption>
#include "citra_qt/achievement_theme.h"

namespace AchievementTheme {

namespace {

QFont LoadFont(const QString& file, QFont::Weight weight) {
    QFont font;
    const int id =
        QFontDatabase::addApplicationFont(QStringLiteral(":/achievements/fonts/") + file);
    if (const auto families = QFontDatabase::applicationFontFamilies(id); !families.isEmpty()) {
        font.setFamily(families.front());
    }
    font.setWeight(weight);
    // The sizes are scaled afterwards, for which the metrics have to be exact
    font.setHintingPreference(QFont::PreferNoHinting);
    return font;
}

} // namespace

QFont TitleFont(int pixel_size) {
    static const QFont base = LoadFont(QStringLiteral("Inter-Bold.ttf"), QFont::Bold);
    QFont font = base;
    font.setPixelSize(pixel_size);
    return font;
}

QFont TextFont(int pixel_size) {
    static const QFont base = LoadFont(QStringLiteral("Inter-Medium.ttf"), QFont::Medium);
    QFont font = base;
    font.setPixelSize(pixel_size);
    return font;
}

QColor WithAlpha(QColor color, qreal alpha) {
    color.setAlphaF(static_cast<float>(std::clamp(alpha, 0.0, 1.0)));
    return color;
}

qreal EaseOut(qreal t) {
    return 1 - std::pow(1 - std::clamp(t, 0.0, 1.0), 3);
}

qreal TextWidth(const QFont& font, const QString& text) {
    return QFontMetricsF(font).horizontalAdvance(text);
}

qreal LineHeight(const QFont& font) {
    return std::round(font.pixelSize() * 1.32);
}

QString Shorten(const QFont& font, const QString& text, qreal width) {
    return QFontMetricsF(font).elidedText(text, Qt::ElideRight, width);
}

QStringList Wrap(const QFont& font, const QString& text, qreal width, int max_lines) {
    QStringList lines;
    QTextLayout layout(text, font);
    QTextOption option;
    option.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    layout.setTextOption(option);
    layout.beginLayout();
    for (auto line = layout.createLine(); line.isValid(); line = layout.createLine()) {
        line.setLineWidth(width);
        if (lines.size() + 1 == max_lines) {
            lines.push_back(Shorten(font, text.mid(line.textStart()), width));
            break;
        }
        lines.push_back(text.mid(line.textStart(), line.textLength()).trimmed());
    }
    layout.endLayout();
    return lines;
}

void DrawLine(QPainter& painter, const QFont& font, QPointF position, const QColor& color,
              const QString& text) {
    const QFontMetricsF metrics(font);
    painter.setFont(font);
    painter.setPen(color);
    painter.drawText(position + QPointF(0, (LineHeight(font) + metrics.capHeight()) / 2), text);
}

void DrawCenteredLine(QPainter& painter, const QFont& font, qreal center, qreal y,
                      const QColor& color, const QString& text) {
    DrawLine(painter, font, {center - TextWidth(font, text) / 2, y}, color, text);
}

void DrawBox(QPainter& painter, const QRectF& rect, const QColor& fill, const QColor& border,
             qreal border_width, qreal radius) {
    const qreal half = border_width / 2;
    painter.setPen(border_width > 0 ? QPen(border, border_width) : QPen(Qt::NoPen));
    painter.setBrush(fill);
    painter.drawRoundedRect(rect.adjusted(half, half, -half, -half), radius - half, radius - half);
}

void DrawPanel(QPainter& painter, const QRectF& rect, const QColor& border, qreal opacity,
               qreal border_width, qreal radius) {
    painter.setBrush(Qt::NoBrush);
    for (int i = 0; i < ShadowSize; ++i) {
        const qreal distance = i + 0.5;
        const qreal strength = 1 - i / ShadowSize;
        painter.setPen(QPen(WithAlpha(Qt::black, 0.22 * strength * strength * opacity), 1));
        painter.drawRoundedRect(rect.adjusted(-distance, -distance, distance, distance),
                                radius + distance, radius + distance);
    }
    QLinearGradient gradient(rect.topLeft(), rect.bottomLeft());
    gradient.setColorAt(0, WithAlpha(PanelTop, opacity));
    gradient.setColorAt(1, WithAlpha(PanelBottom, opacity));
    const qreal half = border_width / 2;
    painter.setPen(QPen(border, border_width));
    painter.setBrush(gradient);
    painter.drawRoundedRect(rect.adjusted(half, half, -half, -half), radius - half, radius - half);
}

void DrawPicture(QPainter& painter, const QPixmap& picture, const QRectF& rect, qreal radius) {
    DrawBox(painter, rect, Track, {}, 0, radius);
    if (picture.isNull()) {
        return;
    }
    painter.save();
    QPainterPath clip;
    clip.addRoundedRect(rect, radius, radius);
    painter.setClipPath(clip, Qt::IntersectClip);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    painter.drawPixmap(rect, picture, picture.rect());
    painter.restore();
}

void DrawProgressBar(QPainter& painter, const QRectF& rect, qreal part, bool is_on_accent) {
    const qreal radius = rect.height() / 2;
    painter.setPen(Qt::NoPen);
    painter.setBrush(WithAlpha(Track, is_on_accent ? 0.35 : 1));
    painter.drawRoundedRect(rect, radius, radius);
    if (part <= 0) {
        return;
    }
    // The ends are round, so it can not be shorter than it is high
    const QRectF filled(
        rect.topLeft(),
        QSizeF(std::max(rect.width() * std::min(part, 1.0), rect.height()), rect.height()));
    if (is_on_accent) {
        painter.setBrush(Ink);
    } else if (part >= 1) {
        painter.setBrush(Mint);
    } else {
        QLinearGradient gradient(rect.topLeft(), rect.topRight());
        gradient.setColorAt(0, AccentDeep);
        gradient.setColorAt(1, Accent);
        painter.setBrush(gradient);
    }
    painter.drawRoundedRect(filled, radius, radius);
}

void DrawStar(QPainter& painter, QPointF center, qreal radius, const QColor& color) {
    QPolygonF star;
    for (int i = 0; i < 10; ++i) {
        const qreal angle = std::numbers::pi * (0.2 * i - 0.5);
        const qreal distance = i % 2 == 0 ? radius : radius * 0.45;
        star << center + QPointF(std::cos(angle), std::sin(angle)) * distance;
    }
    painter.setPen(Qt::NoPen);
    painter.setBrush(color);
    painter.drawPolygon(star);
}

void DrawCheck(QPainter& painter, QPointF center, qreal size, const QColor& color) {
    painter.setPen(QPen(color, size * 0.22, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    painter.setBrush(Qt::NoBrush);
    painter.drawPolyline(QPolygonF{center + QPointF(-0.5, 0) * size,
                                   center + QPointF(-0.15, 0.35) * size,
                                   center + QPointF(0.5, -0.35) * size});
}

} // namespace AchievementTheme
