// Copyright 2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <cmath>
#include <numbers>
#include <utility>
#include <QLocale>
#include <QPainter>
#include "citra_qt/achievement_theme.h"
#include "citra_qt/achievement_trackers.h"
#include "citra_qt/uisettings.h"

using namespace AchievementTheme;

namespace {

constexpr int IdleIntervalMs = 200;
constexpr int FrameIntervalMs = 33;
constexpr qreal FadeMs = 180;
constexpr qreal FlashMs = 1200;
constexpr qreal NameMs = 3000;
constexpr qreal ShrinkMs = 250;
constexpr qreal BlinkMs = 1200;
constexpr qreal ProgressMs = 4000;
constexpr qreal PreviewMs = 8000;

constexpr qreal IconSize = 34;
constexpr qreal Padding = 4;
constexpr qreal Gap = 4;
constexpr qreal PanelHeight = IconSize + 2 * Padding;
constexpr qreal MaxTitleWidth = 150;
constexpr qreal BarWidth = 84;
constexpr int LabelSize = 10;
constexpr int TitleSize = 12;
constexpr int ValueSize = 13;

} // namespace

AchievementTrackers::AchievementTrackers(QWidget* parent, ChallengeProvider provider_)
    : AchievementOverlay(parent, false), provider{std::move(provider_)} {
    connect(&frame_timer, &QTimer::timeout, this, &AchievementTrackers::OnFrame);
}

void AchievementTrackers::Start(QWidget* target) {
    Stop();
    screens = target;
    is_running = true;
    frame_timer.start(IdleIntervalMs);
}

void AchievementTrackers::Stop() {
    is_running = false;
    frame_timer.stop();
    trackers.clear();
    progress.reset();
    HideOverlay();
}

void AchievementTrackers::ShowProgress(QWidget* target, const QString& title, qint64 value,
                                       qint64 goal, const QPixmap& icon) {
    if (!UISettings::values.achievement_progress_trackers.GetValue()) {
        return;
    }
    screens = target;
    progress = Progress{
        .title = title,
        .value = QStringLiteral("%1/%2").arg(QLocale().toString(value), QLocale().toString(goal)),
        .part = static_cast<qreal>(value) / goal,
        .icon = icon,
        .age = {},
    };
    progress->age.start();
    OnFrame();
}

void AchievementTrackers::Preview(QWidget* target, const QPixmap& icon) {
    screens = target;
    std::erase_if(trackers, [](const Tracker& tracker) { return tracker.is_preview; });
    trackers.push_back({
        .challenge = {.id = {}, .title = tr("Test achievement"), .icon = icon},
        .is_preview = true,
        .age = {},
        .hiding = {},
    });
    trackers.back().age.start();
    progress = Progress{
        .title = tr("Another achievement"),
        .value = QStringLiteral("3/8"),
        .part = 3.0 / 8,
        .icon = icon,
        .age = {},
    };
    progress->age.start();
    OnFrame();
    raise();
}

void AchievementTrackers::UpdateTrackers() {
    std::erase_if(trackers, [](const Tracker& tracker) {
        return tracker.hiding.isValid() && tracker.hiding.elapsed() >= FadeMs;
    });

    std::vector<Challenge> challenges;
    if (is_running && UISettings::values.achievement_challenge_trackers.GetValue()) {
        challenges = provider();
    }
    for (auto& tracker : trackers) {
        const bool is_active = tracker.is_preview
                                   ? tracker.age.elapsed() < PreviewMs
                                   : std::ranges::find(challenges, tracker.challenge.id,
                                                       &Challenge::id) != challenges.end();
        if (!is_active && !tracker.hiding.isValid()) {
            tracker.hiding.start();
        } else if (is_active && tracker.hiding.isValid()) {
            // It started again before it was gone
            tracker.hiding.invalidate();
            tracker.age.start();
        }
    }
    for (auto& challenge : challenges) {
        const bool is_known = std::ranges::any_of(trackers, [&](const Tracker& tracker) {
            return !tracker.is_preview && tracker.challenge.id == challenge.id;
        });
        if (!is_known) {
            trackers.push_back({.challenge = std::move(challenge), .age = {}, .hiding = {}});
            trackers.back().age.start();
        }
    }
    if (progress && progress->age.elapsed() >= ProgressMs) {
        progress.reset();
    }
}

void AchievementTrackers::OnFrame() {
    UpdateTrackers();
    if ((trackers.empty() && !progress) || !screens || !screens->isVisible()) {
        HideOverlay();
        if (is_running || progress || !trackers.empty()) {
            frame_timer.start(IdleIntervalMs);
        } else {
            frame_timer.stop();
        }
        return;
    }
    if (frame_timer.interval() != FrameIntervalMs || !frame_timer.isActive()) {
        frame_timer.start(FrameIntervalMs);
    }
    ShowOver(screens);
    update();
}

qreal AchievementTrackers::GetScale(const QSize& size) const {
    // The icon takes up a tenth of the height of the window
    const qreal setting =
        std::clamp(UISettings::values.achievement_tracker_size.GetValue(), 25, 400) / 100.0;
    const qreal height = std::min<qreal>(size.height(), size.width() * 0.75);
    const qreal scale = std::max(height * 0.1 / IconSize, 0.9) * setting;
    return std::min(scale, size.width() / (GetProgressSize().width() + 24));
}

qreal AchievementTrackers::GetWidth(const Tracker& tracker) const {
    const qreal name_width =
        std::max(
            TextWidth(TextFont(LabelSize), tr("Challenge active")),
            std::min(TextWidth(TitleFont(TitleSize), tracker.challenge.title), MaxTitleWidth)) +
        15;
    const qreal shrink = EaseOut((tracker.age.elapsed() - NameMs) / ShrinkMs);
    return PanelHeight + name_width * (1 - shrink);
}

QSizeF AchievementTrackers::GetProgressSize() const {
    if (!progress) {
        return {MaxTitleWidth + IconSize + 30, 0};
    }
    const QFont value_font = TitleFont(ValueSize);
    const qreal text_width =
        std::max({TextWidth(TextFont(LabelSize), tr("Progress")),
                  std::min(TextWidth(TitleFont(TitleSize), progress->title), MaxTitleWidth),
                  TextWidth(value_font, progress->value) + 6 + BarWidth});
    const qreal text_height =
        LineHeight(TextFont(LabelSize)) + LineHeight(TitleFont(TitleSize)) + LineHeight(value_font);
    return {8 + IconSize + 9 + text_width + 12, std::max(text_height, IconSize) + 12};
}

void AchievementTrackers::ForEachPanel(
    const QSize& size, const std::function<void(const Tracker*, const QRectF&)>& function) const {
    const qreal scale = GetScale(size);
    const qreal margin = size.height() * 0.014 / scale;
    const qreal screen_width = size.width() / scale;
    qreal right = -margin;
    qreal bottom = -margin;
    qreal top = -margin;
    for (const auto& tracker : trackers) {
        const qreal width = GetWidth(tracker);
        // Another row starts once they reach the middle
        if (right - width < -screen_width * 0.6 && right < -margin) {
            right = -margin;
            bottom -= PanelHeight + Gap;
        }
        const QRectF rect(right - width, bottom - PanelHeight, width, PanelHeight);
        function(&tracker, rect);
        top = rect.top() - Gap;
        right = rect.left() - Gap;
    }
    if (progress) {
        const QSizeF panel = GetProgressSize();
        function(nullptr, QRectF(QPointF(-margin - panel.width(), top - panel.height()), panel));
    }
}

QRect AchievementTrackers::GetArea(const QSize& size) const {
    QRectF area;
    ForEachPanel(size, [&](const Tracker*, const QRectF& rect) { area |= rect; });
    const qreal scale = GetScale(size);
    // Up to the corner, so that painting can start from there
    const QPointF top_left = (area.topLeft() - QPointF(ShadowSize, ShadowSize)) * scale;
    const QPoint start(size.width() + static_cast<int>(std::floor(top_left.x())),
                       size.height() + static_cast<int>(std::floor(top_left.y())));
    return QRect(start, QPoint(size.width() - 1, size.height() - 1));
}

void AchievementTrackers::paintEvent(QPaintEvent*) {
    if (!Target()) {
        return;
    }
    const auto& values = UISettings::values;
    const QColor accent = QColor::fromRgb(values.achievement_unlock_popup_color.GetValue());
    const qreal opacity = std::clamp(values.achievement_popup_opacity.GetValue(), 0, 100) / 100.0;
    const QFont label_font = TextFont(LabelSize);
    const QFont title_font = TitleFont(TitleSize);
    const QFont value_font = TitleFont(ValueSize);

    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.translate(width(), height());
    const qreal scale = GetScale(Target()->size());
    painter.scale(scale, scale);

    ForEachPanel(Target()->size(), [&](const Tracker* tracker, const QRectF& rect) {
        painter.save();
        if (!tracker) {
            const qreal age = progress->age.elapsed();
            painter.setOpacity(std::clamp(std::min(age, ProgressMs - age) / FadeMs, 0.0, 1.0));
            DrawPanel(painter, rect, accent, opacity, 1.5, 9);
            DrawPicture(
                painter, progress->icon,
                QRectF(rect.left() + 8, rect.center().y() - IconSize / 2, IconSize, IconSize), 5.5);
            const qreal x = rect.left() + 8 + IconSize + 9;
            const qreal text_height =
                LineHeight(label_font) + LineHeight(title_font) + LineHeight(value_font);
            qreal y = rect.center().y() - text_height / 2;
            DrawLine(painter, label_font, {x, y}, accent, tr("Progress"));
            y += LineHeight(label_font);
            DrawLine(painter, title_font, {x, y}, Text,
                     Shorten(title_font, progress->title, MaxTitleWidth + 1));
            y += LineHeight(title_font);
            DrawLine(painter, value_font, {x, y}, Text, progress->value);
            DrawProgressBar(painter,
                            QRectF(x + TextWidth(value_font, progress->value) + 6,
                                   y + LineHeight(value_font) / 2 - 3, BarWidth, 6),
                            progress->part);
            painter.restore();
            return;
        }

        const qreal age = tracker->age.elapsed();
        const qreal hiding = tracker->hiding.isValid() ? tracker->hiding.elapsed() : 0;
        painter.setOpacity(std::clamp(age / FadeMs, 0.0, 1.0) *
                           std::clamp(1 - hiding / FadeMs, 0.0, 1.0));
        DrawPanel(painter, rect, accent, opacity, 1.5, 9);
        // Flash a few times to draw attention
        if (age < FlashMs) {
            const qreal wave = std::sin(age / FlashMs * 3 * std::numbers::pi);
            DrawBox(painter, rect, WithAlpha(accent, wave * wave * 0.75), {}, 0, 9);
        }
        const QRectF icon(rect.left() + Padding, rect.top() + Padding, IconSize, IconSize);
        DrawPicture(painter, tracker->challenge.icon, icon, 5.5);

        // A blinking dot shows that it is still going on
        const qreal blink = 0.15 + 0.85 * std::abs(1 - 2 * std::fmod(age, BlinkMs) / BlinkMs);
        const QPointF dot = icon.topRight() + QPointF(-5, 5);
        painter.setPen(Qt::NoPen);
        painter.setBrush(WithAlpha(Ink, 0.4 + 0.6 * blink));
        painter.drawEllipse(dot, 5, 5);
        painter.setBrush(WithAlpha(Coral, blink));
        painter.drawEllipse(dot, 3.5, 3.5);

        const QRectF name(icon.right() + 8, rect.top(), rect.right() - icon.right() - 12,
                          rect.height());
        if (name.width() > 0) {
            painter.setClipRect(name);
            const qreal y =
                rect.center().y() - (LineHeight(label_font) + LineHeight(title_font)) / 2;
            DrawLine(painter, label_font, {name.left(), y}, accent, tr("Challenge active"));
            DrawLine(painter, title_font, {name.left(), y + LineHeight(label_font)}, Text,
                     Shorten(title_font, tracker->challenge.title, MaxTitleWidth + 1));
        }
        painter.restore();
    });
}
