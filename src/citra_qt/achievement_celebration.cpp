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
#include <QPainterPath>
#include <QRadialGradient>
#include <QRandomGenerator>
#include <QUrl>
#include "citra_qt/achievement_celebration.h"
#include "citra_qt/achievement_sound.h"
#include "citra_qt/uisettings.h"
#include "citra_qt/util/achievement_icon.h"

namespace {

constexpr int DurationMs = 8000;
constexpr int FadeMs = 350;
constexpr int FrameIntervalMs = 33;
/// Buttons are often still pressed when the last achievement unlocks.
constexpr int IgnoreInputMs = 1500;

constexpr int RayCount = 16;
constexpr int SparkleCount = 70;

/// The card is laid out at this size, and scaled to fit the window.
constexpr QSizeF CardSize{540, 408};

const QColor Yellow{247, 197, 46};
const QColor PaleYellow{255, 233, 163};
const QColor Pink{244, 91, 141};
const QColor Mint{155, 232, 173};
const QColor Lavender{181, 168, 217};
const QColor Panel{36, 26, 69};
const QColor Box{59, 45, 107};
const QColor BoxRim{90, 73, 150};

/// The part of the window that the card fills.
qreal CardScale() {
    using UISettings::AchievementPopupSize;
    switch (
        static_cast<AchievementPopupSize>(UISettings::values.achievement_popup_size.GetValue())) {
    case AchievementPopupSize::Small:
        return 0.65;
    case AchievementPopupSize::Large:
        return 0.95;
    case AchievementPopupSize::ExtraLarge:
        return 1.0;
    case AchievementPopupSize::Normal:
        break;
    }
    return 0.9;
}

QFont CardFont(const QFont& base, int pixel_size, bool bold, qreal letter_spacing = 0) {
    QFont font = base;
    font.setPixelSize(pixel_size);
    font.setBold(bold);
    font.setLetterSpacing(QFont::AbsoluteSpacing, letter_spacing);
    return font;
}

} // namespace

// This is a separate window for the same reason as AchievementPopup
AchievementCelebration::AchievementCelebration(QWidget* parent, ButtonState button_state_)
    : QWidget(parent, Qt::ToolTip | Qt::FramelessWindowHint | Qt::WindowDoesNotAcceptFocus |
                          Qt::WindowTransparentForInput),
      button_state{std::move(button_state_)} {
    setAttribute(Qt::WA_TranslucentBackground);
    setAttribute(Qt::WA_ShowWithoutActivating);

    fanfare =
        new AchievementSound(QUrl(QStringLiteral("qrc:/achievements/set_completed.wav")), this);

    frame_timer.setInterval(FrameIntervalMs);
    connect(&frame_timer, &QTimer::timeout, this, &AchievementCelebration::OnFrame);
}

void AchievementCelebration::Start(QWidget* target_, const Info& info_) {
    target = target_;
    info = info_;
    if (info.icon.isNull()) {
        info.icon = CreateTrophyPixmap(96, devicePixelRatioF(), true);
    }
    date = QLocale().toString(QDate::currentDate(), QLocale::LongFormat);

    auto* random = QRandomGenerator::global();
    const std::array colors{Yellow, Yellow, QColor(Qt::white), Pink, Mint};
    sparkles.clear();
    for (int i = 0; i < SparkleCount; ++i) {
        const qreal angle = random->generateDouble() * 2 * std::numbers::pi;
        const qreal speed = 0.4 + 0.8 * random->generateDouble();
        sparkles.push_back({
            .velocity = QPointF(std::cos(angle), std::sin(angle)) * speed,
            .color = colors[random->bounded(static_cast<int>(colors.size()))],
            .size = 7 + 6 * random->generateDouble(),
            .delay = 2.5 * random->generateDouble() * random->generateDouble(),
            .is_cross = random->bounded(4) == 0,
        });
    }

    previous_buttons = button_state();
    elapsed.start();
    OnFrame();
    show();
    raise();
    frame_timer.start();
    qApp->installEventFilter(this);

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
    hide();
}

void AchievementCelebration::OnFrame() {
    const quint32 buttons = button_state();
    const bool pressed = (buttons & ~previous_buttons) != 0;
    previous_buttons = buttons;
    if (!target || elapsed.elapsed() >= DurationMs || (pressed && CanBeDismissed())) {
        Stop();
        return;
    }

    const QRect area(target->mapToGlobal(QPoint(0, 0)), target->size());
    if (geometry() != area) {
        setGeometry(area);
    }
    update();
}

bool AchievementCelebration::CanBeDismissed() const {
    return elapsed.elapsed() >= IgnoreInputMs;
}

bool AchievementCelebration::eventFilter(QObject* object, QEvent* event) {
    if ((event->type() == QEvent::KeyPress || event->type() == QEvent::MouseButtonPress) &&
        CanBeDismissed()) {
        Stop();
    }
    return QWidget::eventFilter(object, event);
}

void AchievementCelebration::paintEvent(QPaintEvent*) {
    const qint64 now = elapsed.elapsed();
    const qreal seconds = now / 1000.0;

    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setRenderHint(QPainter::SmoothPixmapTransform, false);
    painter.setOpacity(
        std::clamp(std::min(now, DurationMs - now) / static_cast<qreal>(FadeMs), 0.0, 1.0));
    painter.fillRect(rect(), QColor(16, 10, 32, 190));

    const qreal scale =
        std::min(width() / CardSize.width(), height() / CardSize.height()) * CardScale();
    painter.translate(rect().center());
    painter.scale(scale, scale);

    PaintRays(painter, seconds);
    PaintSparkles(painter, seconds);
    painter.setOpacity(painter.opacity() * UISettings::values.achievement_popup_opacity.GetValue() /
                       100.0);
    PaintCard(painter);
}

void AchievementCelebration::PaintRays(QPainter& painter, qreal seconds) const {
    const qreal radius = CardSize.width();
    QRadialGradient gradient(QPointF(0, 0), radius);
    gradient.setColorAt(0.3, QColor(247, 197, 46, 90));
    gradient.setColorAt(1, QColor(247, 197, 46, 0));

    painter.save();
    painter.rotate(seconds * 8);
    painter.setPen(Qt::NoPen);
    painter.setBrush(gradient);
    const qreal half_width = radius * std::tan(std::numbers::pi / RayCount / 2);
    for (int i = 0; i < RayCount; ++i) {
        painter.drawPolygon(QPolygonF{{0, 0}, {radius, -half_width}, {radius, half_width}});
        painter.rotate(360.0 / RayCount);
    }
    painter.restore();
}

void AchievementCelebration::PaintSparkles(QPainter& painter, qreal seconds) const {
    painter.save();
    for (const auto& sparkle : sparkles) {
        const qreal age = seconds - sparkle.delay;
        if (age < 0) {
            continue;
        }
        // A burst that slows down and then drifts down
        const qreal distance = 1 - std::exp(-2.5 * age);
        const QPointF position(sparkle.velocity.x() * distance * CardSize.width(),
                               sparkle.velocity.y() * distance * CardSize.height() + 18 * age);
        const qreal twinkle = 0.7 + 0.3 * std::sin(age * 5 + sparkle.size);
        QColor color = sparkle.color;
        color.setAlphaF(twinkle);

        const qreal size = sparkle.size;
        if (sparkle.is_cross) {
            const qreal arm = size / 4;
            painter.fillRect(QRectF(position.x() - size, position.y() - arm / 2, size * 2, arm),
                             color);
            painter.fillRect(QRectF(position.x() - arm / 2, position.y() - size, arm, size * 2),
                             color);
        } else {
            painter.fillRect(QRectF(position - QPointF(size / 2, size / 2), QSizeF(size, size)),
                             color);
        }
    }
    painter.restore();
}

void AchievementCelebration::PaintCard(QPainter& painter) const {
    const QRectF card(QPointF(-CardSize.width() / 2, -CardSize.height() / 2), CardSize);
    painter.save();

    // The rims are drawn from the outside to the inside
    painter.fillRect(card, Pink);
    painter.fillRect(card.adjusted(3, 3, -3, -3), Panel);
    painter.fillRect(card.adjusted(7, 7, -7, -7), Yellow);
    painter.fillRect(card.adjusted(11, 11, -11, -11), Panel);

    qreal y = card.top() + 28;
    const auto draw_line = [&](const QString& text, const QFont& font, const QColor& color) {
        const QFontMetricsF metrics(font);
        const QRectF line(card.left() + 30, y, card.width() - 60, metrics.height());
        painter.setFont(font);
        painter.setPen(color);
        painter.drawText(line, Qt::AlignCenter,
                         metrics.elidedText(text, Qt::ElideRight, line.width()));
        y += metrics.height();
    };

    draw_line(tr("★ ALL %1 EARNED ★").arg(info.achievement_count), CardFont(font(), 13, true, 2),
              Pink);
    draw_line(tr("SET COMPLETE"), CardFont(font(), 28, true, 5), Yellow);

    y += 10;
    const QRectF icon(-48, y + 6, 96, 96);
    painter.fillRect(icon.adjusted(-8, -8, 8, 8), PaleYellow);
    painter.fillRect(icon.adjusted(-6, -6, 6, 6), Panel);
    painter.fillRect(icon.adjusted(-4, -4, 4, 4), Yellow);
    painter.fillRect(icon, Box);
    painter.drawPixmap(icon, info.icon, info.icon.rect());
    y = icon.bottom() + 14;

    draw_line(info.game, CardFont(font(), 20, true), Qt::white);
    draw_line(tr("Every achievement in the set"), CardFont(font(), 13, false), Lavender);

    y += 12;
    const quint64 minutes = info.play_time_seconds / 60;
    const std::array<std::pair<QString, QString>, 3> stats{{
        {QStringLiteral("%1/%1").arg(info.achievement_count), tr("achievements")},
        {QString::number(info.points), tr("points")},
        {tr("%1h %2m").arg(minutes / 60).arg(minutes % 60), tr("played")},
    }};
    constexpr qreal gap = 10;
    const qreal box_width = (card.width() - 60 - 2 * gap) / 3;
    QRectF box(card.left() + 30, y, box_width, 58);
    for (const auto& [value, label] : stats) {
        painter.fillRect(box, BoxRim);
        painter.fillRect(box.adjusted(2, 2, -2, -2), Box);
        painter.setFont(CardFont(font(), 19, true, 1));
        painter.setPen(Yellow);
        painter.drawText(box.adjusted(0, 7, 0, 0), Qt::AlignHCenter | Qt::AlignTop, value);
        painter.setFont(CardFont(font(), 12, false));
        painter.setPen(Lavender);
        painter.drawText(box.adjusted(0, 0, 0, -8), Qt::AlignHCenter | Qt::AlignBottom, label);
        box.translate(box_width + gap, 0);
    }
    y = box.bottom() + 14;

    const QRectF bar(card.left() + 30, y, card.width() - 60, 12);
    painter.fillRect(bar, Lavender);
    painter.fillRect(bar.adjusted(2, 2, -2, -2), Mint);
    y = bar.bottom() + 8;

    draw_line(date, CardFont(font(), 13, false), Lavender);
    painter.restore();
}
