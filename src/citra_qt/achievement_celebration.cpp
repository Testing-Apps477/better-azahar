// Copyright 2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <utility>
#include <QApplication>
#include <QDate>
#include <QEvent>
#include <QLocale>
#include <QPainter>
#include <QRadialGradient>
#include <QRandomGenerator>
#include <QUrl>
#include "citra_qt/achievement_celebration.h"
#include "citra_qt/achievement_sound.h"
#include "citra_qt/achievement_theme.h"
#include "citra_qt/uisettings.h"
#include "citra_qt/util/achievement_icon.h"

using namespace AchievementTheme;

namespace {

constexpr int FadeMs = 220;
constexpr int GrowMs = 320;
constexpr int FrameIntervalMs = 33;
/// Buttons are often still pressed when the last achievement unlocks.
constexpr int IgnoreInputMs = 2000;
constexpr int IgnoreInputInPreviewMs = 300;

constexpr int RayCount = 20;
constexpr int SparkleCount = 48;

/// The card is laid out at this size, and scaled to fit the window.
constexpr QSizeF CardSize{400, 404};
constexpr qreal CardMargin = 16;

} // namespace

AchievementCelebration::AchievementCelebration(QWidget* parent, ButtonState button_state_)
    : AchievementOverlay(parent, false), button_state{std::move(button_state_)} {
    fanfare =
        new AchievementSound(QUrl(QStringLiteral("qrc:/achievements/set_completed.wav")), this);

    frame_timer.setInterval(FrameIntervalMs);
    connect(&frame_timer, &QTimer::timeout, this, &AchievementCelebration::OnFrame);
}

void AchievementCelebration::Start(QWidget* target, const Info& info_, bool is_preview_) {
    info = info_;
    is_preview = is_preview_;
    if (info.icon.isNull()) {
        info.icon = CreateTrophyPixmap(108, 2, true);
    }
    date = QLocale().toString(QDate::currentDate(), QLocale::ShortFormat);

    const QColor accent =
        QColor::fromRgb(UISettings::values.achievement_set_popup_color.GetValue());
    const std::array colors{accent, accent, AccentDeep, Mint, Outline};
    auto* random = QRandomGenerator::global();
    sparkles.clear();
    for (int i = 0; i < SparkleCount; ++i) {
        const qreal angle = random->generateDouble() * 2 * std::numbers::pi;
        const qreal reach = 0.45 + 0.55 * random->generateDouble();
        sparkles.push_back({
            .velocity = QPointF(std::cos(angle) * 1.15, std::sin(angle) * 0.75) * reach,
            .color = colors[i % colors.size()],
            .radius = i % 3 == 0 ? 2.0 : 3.0,
            .delay = 0.6 * random->generateDouble(),
            .is_star = i % 7 == 0,
        });
    }

    previous_buttons = button_state();
    elapsed.start();
    ShowOver(target);
    raise();
    OnFrame();
    frame_timer.start();
    qApp->installEventFilter(this);
    PlaySound();
}

void AchievementCelebration::PlaySound() {
    const auto& values = UISettings::values;
    if (values.achievement_set_sound.GetValue()) {
        fanfare->Play(QString::fromStdString(values.achievement_set_sound_path.GetValue()),
                      values.achievement_set_sound_volume.GetValue());
    }
}

void AchievementCelebration::Stop() {
    qApp->removeEventFilter(this);
    frame_timer.stop();
    fanfare->Stop();
    HideOverlay();
}

qint64 AchievementCelebration::GetDuration() const {
    return std::clamp(UISettings::values.achievement_set_popup_duration.GetValue(), 1, 60) * 1000 +
           2 * FadeMs;
}

void AchievementCelebration::OnFrame() {
    const quint32 buttons = button_state();
    const bool pressed = (buttons & ~previous_buttons) != 0;
    previous_buttons = buttons;
    if (!Target() || elapsed.elapsed() >= GetDuration() || (pressed && CanBeDismissed())) {
        Stop();
        return;
    }
    update();
}

bool AchievementCelebration::CanBeDismissed() const {
    return elapsed.elapsed() >= (is_preview ? IgnoreInputInPreviewMs : IgnoreInputMs);
}

bool AchievementCelebration::eventFilter(QObject* object, QEvent* event) {
    if ((event->type() == QEvent::KeyPress || event->type() == QEvent::MouseButtonPress) &&
        CanBeDismissed()) {
        Stop();
        return true;
    }
    return AchievementOverlay::eventFilter(object, event);
}

QRect AchievementCelebration::GetArea(const QSize& size) const {
    return QRect(QPoint(0, 0), size);
}

void AchievementCelebration::paintEvent(QPaintEvent*) {
    const auto& values = UISettings::values;
    const QColor accent = QColor::fromRgb(values.achievement_set_popup_color.GetValue());
    const qint64 now = elapsed.elapsed();
    const qreal seconds = now / 1000.0;

    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setOpacity(EaseOut(static_cast<qreal>(now) / FadeMs) *
                       EaseOut(static_cast<qreal>(GetDuration() - now) / FadeMs));
    painter.fillRect(rect(), WithAlpha(Ink, 0.6));

    const qreal setting = std::clamp(values.achievement_set_popup_size.GetValue(), 25, 400) / 100.0;
    const qreal largest = std::min(width() / (CardSize.width() + CardMargin),
                                   height() / (CardSize.height() + CardMargin));
    const qreal scale =
        std::min(std::max(std::min(width(), height()) / 720.0, 0.8) * setting, largest);

    painter.translate(QRectF(rect()).center());
    PaintRays(painter, info.subset.isEmpty() ? accent : Outline, seconds);
    PaintSparkles(painter, scale, seconds);

    // It grows a little too large at first
    const qreal t = std::min(static_cast<qreal>(now) / GrowMs, 1.0) - 1;
    const qreal overshoot = t * t * (2.6 * t + 1.6) + 1;
    painter.scale(scale * (0.85 + 0.15 * overshoot), scale * (0.85 + 0.15 * overshoot));
    PaintCard(painter, accent);
}

void AchievementCelebration::PaintRays(QPainter& painter, const QColor& color,
                                       qreal seconds) const {
    const qreal radius = std::max(width(), height()) * 0.75;
    QRadialGradient gradient(QPointF(0, 0), radius);
    gradient.setColorAt(0, WithAlpha(color, 0.25));
    gradient.setColorAt(0.45, WithAlpha(color, 0.11));
    gradient.setColorAt(1, WithAlpha(color, 0));

    painter.save();
    painter.rotate(seconds * 9);
    painter.setPen(Qt::NoPen);
    painter.setBrush(gradient);
    const qreal half_width = radius * std::tan(std::numbers::pi / RayCount * 0.4);
    for (int i = 0; i < RayCount; ++i) {
        painter.drawPolygon(QPolygonF{{0, 0}, {radius, -half_width}, {radius, half_width}});
        painter.rotate(360.0 / RayCount);
    }
    painter.restore();
}

void AchievementCelebration::PaintSparkles(QPainter& painter, qreal scale, qreal seconds) const {
    // Each one flies out, then drifts down and fades. They come back in waves.
    constexpr qreal WaveTime = 3;
    constexpr qreal FlyTime = 0.8;
    const qreal spread = std::max(width(), height()) * 0.55;
    for (const auto& sparkle : sparkles) {
        const qreal started = seconds - sparkle.delay;
        if (started < 0) {
            continue;
        }
        const qreal age = std::fmod(started, WaveTime);
        const qreal rest = 1 - std::min(age / FlyTime, 1.0);
        const QPointF position = sparkle.velocity * spread * (1 - rest * rest) +
                                 QPointF(0, std::max(age - FlyTime, 0.0) * 18 * scale);
        const QColor color = WithAlpha(sparkle.color, std::min(WaveTime - age, 1.0));
        const qreal radius = sparkle.radius * scale;
        if (sparkle.is_star) {
            DrawStar(painter, position, radius * 2.5, color);
        } else {
            painter.setPen(Qt::NoPen);
            painter.setBrush(color);
            painter.drawEllipse(position, radius, radius);
        }
    }
}

void AchievementCelebration::PaintCard(QPainter& painter, const QColor& accent) const {
    const bool is_subset = !info.subset.isEmpty();
    const QColor rim = is_subset ? Outline : accent;
    const QRectF card(QPointF(-CardSize.width() / 2, -CardSize.height() / 2), CardSize);
    const qreal opacity =
        std::clamp(UISettings::values.achievement_set_popup_opacity.GetValue(), 0, 100) / 100.0;
    DrawPanel(painter, card, rim, opacity, 2.5, 20);

    const qreal left = card.left() + 24;
    const qreal width = card.width() - 48;
    qreal y = card.top() + 20;

    const QFont label_font = TitleFont(12);
    const QString label = tr("All %1 earned").arg(info.achievement_count);
    const qreal star_offset = TextWidth(label_font, label) / 2 + 12;
    DrawCenteredLine(painter, label_font, 0, y, accent, label);
    for (const qreal x : {-star_offset, star_offset}) {
        DrawStar(painter, {x, y + LineHeight(label_font) / 2}, 6, accent);
    }
    y += LineHeight(label_font) + 2;

    const QFont headline_font = TitleFont(26);
    DrawCenteredLine(painter, headline_font, 0, y, Text,
                     is_subset ? tr("Subset completed") : tr("Set completed"));
    y += LineHeight(headline_font) + 12;

    const QRectF frame(-61, y, 122, 122);
    DrawBox(painter, frame, Track, rim, 2.5, 18);
    DrawPicture(painter, info.icon, frame.adjusted(7, 7, -7, -7), 12);
    y = frame.bottom() + 10;

    const QFont game_font = TitleFont(18);
    DrawCenteredLine(painter, game_font, 0, y, Text, Shorten(game_font, info.game, width));
    y += LineHeight(game_font);
    const QFont set_font = TextFont(13);
    DrawCenteredLine(painter, set_font, 0, y, is_subset ? accent : TextSoft,
                     is_subset ? Shorten(set_font, info.subset, width)
                               : tr("Every achievement in the set"));
    y += LineHeight(set_font) + 14;

    const quint64 minutes = info.play_time_seconds / 60;
    const std::array<std::pair<QString, QString>, 3> stats{{
        {QStringLiteral("%1/%1").arg(info.achievement_count), tr("achievements")},
        {QString::number(info.points), tr("points")},
        {minutes < 60 ? tr("%1m").arg(minutes) : tr("%1h %2m").arg(minutes / 60).arg(minutes % 60),
         tr("played")},
    }};
    constexpr qreal gap = 8;
    QRectF box(left, y, (width - 2 * gap) / 3, 54);
    const QFont value_font = TitleFont(18);
    const QFont name_font = TextFont(12);
    for (const auto& [value, name] : stats) {
        DrawBox(painter, box, Card, CardLine, 1, 10);
        DrawCenteredLine(painter, value_font, box.center().x(), box.top() + 7, accent,
                         Shorten(value_font, value, box.width() - 8));
        DrawCenteredLine(painter, name_font, box.center().x(),
                         box.top() + 7 + LineHeight(value_font), TextSoft, name);
        box.translate(box.width() + gap, 0);
    }
    y = box.bottom() + 12;

    DrawProgressBar(painter, QRectF(left, y, width, 12), 1);
    y += 12 + 8;

    const QFont footer_font = TextFont(12);
    const qreal date_width = TextWidth(footer_font, date);
    DrawLine(painter, footer_font, {left, y}, TextSoft,
             Shorten(footer_font, info.player, width - date_width - 12));
    DrawLine(painter, footer_font, {left + width - date_width, y}, TextSoft, date);
}
