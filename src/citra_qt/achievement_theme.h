// Copyright 2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <QColor>
#include <QFont>
#include <QPainter>
#include <QPixmap>
#include <QRectF>
#include <QString>
#include <QStringList>

/// The look that everything about achievements in the game has in common.
namespace AchievementTheme {

// The colors of the orange blossom in the logo, and darker greens for what is behind the text
inline const QColor Accent{0xEF, 0xF7, 0x6E};
inline const QColor AccentDeep{0x9B, 0xD6, 0x5A};
inline const QColor PanelTop{0x35, 0x54, 0x3D};
inline const QColor PanelBottom{0x1C, 0x31, 0x25};
inline const QColor Outline{0xFE, 0xFF, 0xE8};
inline const QColor Card{0x3E, 0x60, 0x48};
inline const QColor CardLine{0x72, 0x99, 0x7B};
inline const QColor Track{0x10, 0x1F, 0x16};
inline const QColor Disabled{0x9A, 0xB3, 0x9F};
/// For text on the accent color
inline const QColor Ink{0x12, 0x1A, 0x12};
inline const QColor Text{0xFF, 0xFF, 0xF6};
inline const QColor TextSoft{0xE2, 0xF0, 0xDC};
inline const QColor Mint{0xB4, 0xF7, 0x9B};
inline const QColor Coral{0xFF, 0x7B, 0x84};

/// Space around a panel that its shadow needs.
constexpr qreal ShadowSize = 8;

QFont TitleFont(int pixel_size);
QFont TextFont(int pixel_size);

QColor WithAlpha(QColor color, qreal alpha);
qreal EaseOut(qreal t);

qreal TextWidth(const QFont& font, const QString& text);
qreal LineHeight(const QFont& font);
QString Shorten(const QFont& font, const QString& text, qreal width);
/// Splits the text into lines, the last of which ends in dots if there was more.
QStringList Wrap(const QFont& font, const QString& text, qreal width, int max_lines);

/// Draws a line of text. The position is the top left of the line.
void DrawLine(QPainter& painter, const QFont& font, QPointF position, const QColor& color,
              const QString& text);
void DrawCenteredLine(QPainter& painter, const QFont& font, qreal center, qreal y,
                      const QColor& color, const QString& text);

void DrawBox(QPainter& painter, const QRectF& rect, const QColor& fill, const QColor& border,
             qreal border_width, qreal radius);
/// Draws a box with a shadow and the gradient of the panels.
void DrawPanel(QPainter& painter, const QRectF& rect, const QColor& border, qreal opacity,
               qreal border_width, qreal radius);
void DrawPicture(QPainter& painter, const QPixmap& picture, const QRectF& rect, qreal radius);
void DrawProgressBar(QPainter& painter, const QRectF& rect, qreal part, bool is_on_accent = false);
/// These are drawn, as fonts do not always have them.
void DrawStar(QPainter& painter, QPointF center, qreal radius, const QColor& color);
void DrawCheck(QPainter& painter, QPointF center, qreal size, const QColor& color);

} // namespace AchievementTheme
