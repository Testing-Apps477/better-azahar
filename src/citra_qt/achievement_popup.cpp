// Copyright 2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <cmath>
#include <utility>
#include <QPainter>
#include <QUrl>
#include "citra_qt/achievement_popup.h"
#include "citra_qt/achievement_sound.h"
#include "citra_qt/achievement_theme.h"
#include "citra_qt/uisettings.h"
#include "citra_qt/util/achievement_icon.h"

using namespace AchievementTheme;

namespace {

constexpr int FadeMs = 220;
constexpr int FrameIntervalMs = 16;
/// How often to look whether the screens are visible yet.
constexpr int WaitIntervalMs = 200;
constexpr int NoteDurationMs = 4500;
/// If more than this many are waiting, the rest is summed up in a single popup.
constexpr int MaxQueued = 4;

constexpr qreal MaxWidth = 420;
constexpr qreal Margin = 16;
constexpr qreal Padding = 12;
constexpr qreal IconSize = 56;
constexpr int LabelSize = 12;
constexpr int TitleSize = 16;
constexpr int DescriptionSize = 13;

} // namespace

AchievementPopup::AchievementPopup(QWidget* parent,
                                   AchievementCelebration::ButtonState button_state)
    : AchievementOverlay(parent, false),
      celebration{new AchievementCelebration(parent, std::move(button_state))} {
    unlock_sound =
        new AchievementSound(QUrl(QStringLiteral("qrc:/achievements/unlocked.wav")), this);

    frame_timer.setInterval(FrameIntervalMs);
    connect(&frame_timer, &QTimer::timeout, this, &AchievementPopup::OnFrame);
    wait_timer.setSingleShot(true);
    wait_timer.setInterval(WaitIntervalMs);
    connect(&wait_timer, &QTimer::timeout, this, &AchievementPopup::ShowNext);
}

void AchievementPopup::ShowUnlock(QWidget* target, const QString& title, const QString& description,
                                  int points, const QPixmap& icon) {
    Enqueue(target, {
                        .label = tr("Achievement unlocked"),
                        .title = title,
                        .description = description,
                        .points = points,
                        .icon = icon.isNull() ? CreateTrophyPixmap(IconSize, 2, true) : icon,
                        .is_unlock = true,
                        .is_enabled = UISettings::values.achievement_unlock_popup.GetValue(),
                    });
}

void AchievementPopup::ShowNote(QWidget* target, const Note& note) {
    if (!note.is_important && !UISettings::values.achievement_game_messages.GetValue()) {
        return;
    }
    Enqueue(target, {
                        .label = tr("Achievements"),
                        .title = note.title,
                        .description = note.text,
                        .icon = note.icon,
                    });
}

void AchievementPopup::ShowSetCompleted(QWidget* target, const AchievementCelebration::Info& info) {
    next_target = target;
    completed_set = info;
    if (!current && !wait_timer.isActive()) {
        ShowNext();
    }
}

void AchievementPopup::PreviewUnlock(QWidget* target, const QPixmap& icon) {
    Clear();
    Enqueue(target, {
                        .label = tr("Achievement unlocked"),
                        .title = tr("Test achievement"),
                        .description = tr("This is how an unlocked achievement looks in a game."),
                        .points = 10,
                        .icon = icon.isNull() ? CreateTrophyPixmap(IconSize, 2, true) : icon,
                        .is_unlock = true,
                    });
}

void AchievementPopup::PreviewSetCompleted(QWidget* target,
                                           const AchievementCelebration::Info& info) {
    Clear();
    celebration->Start(target, info, true);
}

bool AchievementPopup::DismissPreview() {
    if (!celebration->IsPreview()) {
        return false;
    }
    celebration->Stop();
    return true;
}

void AchievementPopup::Clear() {
    completed_set.reset();
    celebration->Stop();
    unlock_sound->Stop();
    HidePopup();
}

AchievementSound& AchievementPopup::UnlockSound() {
    return *unlock_sound;
}

AchievementSound& AchievementPopup::SetCompletedSound() {
    return celebration->Sound();
}

void AchievementPopup::Enqueue(QWidget* target, Message message) {
    next_target = target;
    queue.enqueue(std::move(message));
    if (!current && !wait_timer.isActive()) {
        ShowNext();
    }
}

void AchievementPopup::HidePopup() {
    frame_timer.stop();
    wait_timer.stop();
    queue.clear();
    current.reset();
    HideOverlay();
}

void AchievementPopup::ShowNext() {
    current.reset();
    if (!next_target) {
        HidePopup();
        return;
    }
    // Achievements can be active before the loading screen is gone
    if (!next_target->isVisible()) {
        HideOverlay();
        frame_timer.stop();
        wait_timer.start();
        return;
    }
    if (queue.isEmpty()) {
        HidePopup();
        if (completed_set) {
            const auto info = *std::exchange(completed_set, std::nullopt);
            if (UISettings::values.achievement_set_popup.GetValue()) {
                celebration->Start(next_target, info, false);
            } else {
                celebration->PlaySound();
            }
        }
        return;
    }

    Message message;
    if (queue.size() > MaxQueued) {
        message = queue.head();
        message.label = tr("Achievements unlocked");
        message.title = tr("%1 more achievements").arg(queue.size());
        message.description = tr("The full list is under Emulation > Achievements.");
        message.points = 0;
        queue.clear();
    } else {
        message = queue.dequeue();
    }

    const auto& values = UISettings::values;
    if (message.is_unlock && values.achievement_unlock_sound.GetValue()) {
        unlock_sound->Play(QString::fromStdString(values.achievement_unlock_sound_path.GetValue()),
                           values.achievement_unlock_sound_volume.GetValue());
    }
    if (!message.is_enabled) {
        // The next one goes on without a popup in between
        QMetaObject::invokeMethod(this, &AchievementPopup::ShowNext, Qt::QueuedConnection);
        current = std::move(message);
        return;
    }

    current = std::move(message);
    elapsed.start();
    frame_timer.setInterval(FrameIntervalMs);
    frame_timer.start();
    ShowOver(next_target);
    raise();
    update();
}

int AchievementPopup::GetDuration() const {
    return (current->is_unlock
                ? std::clamp(UISettings::values.achievement_unlock_popup_duration.GetValue(), 1,
                             60) *
                      1000
                : NoteDurationMs) +
           2 * FadeMs;
}

void AchievementPopup::OnFrame() {
    const qint64 now = elapsed.elapsed();
    if (!current || now >= GetDuration()) {
        ShowNext();
        return;
    }
    // Nothing moves in between
    if (now > 2 * FadeMs && now < GetDuration() - 2 * FadeMs) {
        frame_timer.setInterval(FadeMs / 2);
    } else {
        frame_timer.setInterval(FrameIntervalMs);
    }
    // The settings can be changed while it is visible
    Reposition();
    update();
}

qreal AchievementPopup::GetScale(const QSize& size) const {
    const qreal setting =
        std::clamp(UISettings::values.achievement_unlock_popup_size.GetValue(), 25, 400) / 100.0;
    const qreal scale = std::max(std::min(size.width(), size.height()) / 720.0, 0.8) * setting;
    return std::min(scale, size.width() / (MaxWidth + 2 * Margin));
}

AchievementPopup::Layout AchievementPopup::MakeLayout(qreal max_width) const {
    const QFont label_font = TitleFont(LabelSize);
    const QFont title_font = TitleFont(TitleSize);
    const QFont description_font = TextFont(DescriptionSize);

    Layout layout;
    if (current->points > 0) {
        layout.points = tr("%1 pts").arg(current->points);
        layout.points_width = TextWidth(label_font, layout.points) + 16;
    }
    layout.text_x = current->icon.isNull() ? 18 : Padding + IconSize + Padding;
    const qreal end = 18 + (layout.points.isEmpty() ? 0 : layout.points_width + 14);

    // Unlocks always have the full width, so that they do not change their size all the time
    const qreal longest =
        std::max({TextWidth(label_font, current->label), TextWidth(title_font, current->title),
                  TextWidth(description_font, current->description)});
    const qreal width = current->is_unlock
                            ? max_width
                            : std::min(max_width, std::ceil(layout.text_x + longest + 1 + end));
    const qreal text_width = width - layout.text_x - end;
    layout.title = Wrap(title_font, current->title, text_width, 2);
    layout.description = Wrap(description_font, current->description, text_width, 3);
    layout.text_height = LineHeight(label_font) + LineHeight(title_font) * layout.title.size() +
                         LineHeight(description_font) * layout.description.size();
    const qreal content =
        current->icon.isNull() ? layout.text_height : std::max(layout.text_height, IconSize);
    layout.size = QSizeF(width, content + 2 * Padding);
    return layout;
}

QRect AchievementPopup::GetArea(const QSize& size) const {
    if (!current) {
        return {};
    }
    const qreal scale = GetScale(size);
    const QSizeF popup = MakeLayout(MaxWidth).size * scale;
    const qreal margin = Margin * scale;

    using UISettings::AchievementPopupPosition;
    const auto position = static_cast<AchievementPopupPosition>(
        UISettings::values.achievement_unlock_popup_position.GetValue());
    const bool is_bottom = position == AchievementPopupPosition::BottomLeft ||
                           position == AchievementPopupPosition::BottomCenter ||
                           position == AchievementPopupPosition::BottomRight;
    const bool is_left = position == AchievementPopupPosition::TopLeft ||
                         position == AchievementPopupPosition::BottomLeft;
    const bool is_right = position == AchievementPopupPosition::TopRight ||
                          position == AchievementPopupPosition::BottomRight;
    const qreal x = is_left    ? margin
                    : is_right ? size.width() - popup.width() - margin
                               : (size.width() - popup.width()) / 2;
    const qreal y = is_bottom ? size.height() - popup.height() - margin : margin;
    const qreal shadow = ShadowSize * scale;
    return QRectF(QPointF(x, y), popup).adjusted(-shadow, -shadow, shadow, shadow).toAlignedRect();
}

void AchievementPopup::paintEvent(QPaintEvent*) {
    if (!current || !Target()) {
        return;
    }
    const auto& values = UISettings::values;
    const QColor accent = QColor::fromRgb(values.achievement_unlock_popup_color.GetValue());
    const qreal opacity = std::clamp(values.achievement_popup_opacity.GetValue(), 0, 100) / 100.0;
    const qreal now = elapsed.elapsed();

    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setOpacity(EaseOut(now / FadeMs) * EaseOut((GetDuration() - now) / FadeMs));
    const qreal scale = GetScale(Target()->size());
    painter.scale(scale, scale);
    painter.translate(ShadowSize, ShadowSize);

    const Layout layout = MakeLayout(MaxWidth);
    const QRectF panel(QPointF(0, 0), layout.size);
    DrawPanel(painter, panel, accent, opacity, 2, 14);
    if (!current->icon.isNull()) {
        DrawPicture(painter, current->icon,
                    QRectF(Padding, (panel.height() - IconSize) / 2, IconSize, IconSize), 9);
    }

    const QFont label_font = TitleFont(LabelSize);
    qreal y = (panel.height() - layout.text_height) / 2;
    DrawLine(painter, label_font, {layout.text_x, y}, accent, current->label);
    y += LineHeight(label_font);
    const auto draw_lines = [&](const QFont& font, const QColor& color, const QStringList& lines) {
        for (const auto& line : lines) {
            DrawLine(painter, font, {layout.text_x, y}, color, line);
            y += LineHeight(font);
        }
    };
    draw_lines(TitleFont(TitleSize), Text, layout.title);
    draw_lines(TextFont(DescriptionSize), TextSoft, layout.description);

    if (!layout.points.isEmpty()) {
        const qreal height = LineHeight(label_font) + 6;
        const QRectF points(panel.right() - 18 - layout.points_width, (panel.height() - height) / 2,
                            layout.points_width, height);
        DrawBox(painter, points, accent, {}, 0, height / 2);
        DrawLine(painter, label_font, points.topLeft() + QPointF(8, 3), Ink, layout.points);
    }
}
