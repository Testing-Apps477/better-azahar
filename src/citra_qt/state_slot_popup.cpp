// Copyright 2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <QPainter>
#include "citra_qt/achievement_theme.h"
#include "citra_qt/state_slot_popup.h"

using namespace AchievementTheme;

namespace {

constexpr int ShowDurationMs = 2500;
constexpr qreal PopupWidth = 210;
constexpr qreal PopupMargin = 14;
constexpr qreal Padding = 12;
constexpr int TitleSize = 15;
constexpr int TimeSize = 13;

/// The screens can be above each other, which would make the picture very tall.
constexpr qreal MaxPictureHeight = 1.2;

QSizeF GetPictureSize(qreal width, const StateSlotInfo& info) {
    if (info.picture.isNull()) {
        return {width, width * 0.6};
    }
    return QSizeF(info.picture.size())
        .scaled(QSizeF(width, width * MaxPictureHeight), Qt::KeepAspectRatio);
}

} // namespace

qreal GetStateSlotHeight(qreal width, const StateSlotInfo& info) {
    return 2 * Padding + LineHeight(TitleFont(TitleSize)) + 7 +
           GetPictureSize(width - 2 * Padding, info).height() + 7 + LineHeight(TextFont(TimeSize));
}

void DrawStateSlot(QPainter& painter, const QRectF& panel, const QString& title,
                   const StateSlotInfo& info) {
    DrawPanel(painter, panel, Outline, 0.97, 1.5, 12);
    const QRectF inner = panel.adjusted(Padding, Padding, -Padding, -Padding);
    const QFont title_font = TitleFont(TitleSize);
    const QFont time_font = TextFont(TimeSize);
    const qreal center = inner.center().x();
    DrawLine(painter, title_font, inner.topLeft(), Text, Shorten(title_font, title, inner.width()));

    const QSizeF size = GetPictureSize(inner.width(), info);
    const QRectF picture(
        QPointF(center - size.width() / 2, inner.top() + LineHeight(title_font) + 7), size);
    if (info.picture.isNull()) {
        DrawBox(painter, picture, Track, {}, 0, 6);
        DrawCenteredLine(
            painter, time_font, center, picture.center().y() - LineHeight(time_font) / 2, Disabled,
            info.is_used ? StateSlotPopup::tr("No picture") : StateSlotPopup::tr("Empty"));
    } else {
        DrawPicture(painter, info.picture, picture, 6);
    }
    if (info.is_used) {
        DrawLine(painter, time_font, {inner.left(), picture.bottom() + 7}, TextSoft,
                 Shorten(time_font, info.time, inner.width()));
    }
}

StateSlotPopup::StateSlotPopup(QWidget* parent) : AchievementOverlay(parent, false) {
    hide_timer.setSingleShot(true);
    hide_timer.setInterval(ShowDurationMs);
    connect(&hide_timer, &QTimer::timeout, this, &StateSlotPopup::Clear);
}

void StateSlotPopup::ShowSlot(QWidget* target, const QString& title_, const StateSlotInfo& info_) {
    title = title_;
    info = info_;
    ShowOver(target);
    update();
    hide_timer.start();
}

void StateSlotPopup::Clear() {
    hide_timer.stop();
    HideOverlay();
}

static qreal GetPopupScale(const QSize& target_size) {
    return std::clamp(std::min(target_size.height() / 720.0 * 1.3, target_size.width() / 420.0),
                      0.7, 4.0);
}

QRect StateSlotPopup::GetArea(const QSize& target_size) const {
    const QSizeF size(PopupWidth, GetStateSlotHeight(PopupWidth, info));
    const QRectF area(QPointF(PopupMargin - ShadowSize, PopupMargin - ShadowSize),
                      size.grownBy({ShadowSize, ShadowSize, ShadowSize, ShadowSize}));
    const qreal scale = GetPopupScale(target_size);
    return QRectF(area.topLeft() * scale, area.size() * scale).toAlignedRect();
}

void StateSlotPopup::paintEvent(QPaintEvent*) {
    if (!Target()) {
        return;
    }
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    const qreal scale = GetPopupScale(Target()->size());
    painter.scale(scale, scale);
    DrawStateSlot(painter,
                  QRectF(ShadowSize, ShadowSize, PopupWidth, GetStateSlotHeight(PopupWidth, info)),
                  title, info);
}
