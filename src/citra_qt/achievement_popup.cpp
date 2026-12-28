// Copyright 2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <utility>
#include <QEvent>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QVBoxLayout>
#include "citra_qt/achievement_popup.h"
#include "citra_qt/achievement_sound.h"
#include "citra_qt/uisettings.h"
#include "citra_qt/util/achievement_icon.h"

namespace {

constexpr int DisplayTimeMs = 5000;
constexpr int TextWidth = 300;
constexpr int IconSize = 52;
constexpr int TopMargin = 16;
/// If more than this many are waiting, the rest is summed up in a single popup.
constexpr int MaxQueued = 4;

qreal PopupScale() {
    using UISettings::AchievementPopupSize;
    switch (
        static_cast<AchievementPopupSize>(UISettings::values.achievement_popup_size.GetValue())) {
    case AchievementPopupSize::Small:
        return 0.8;
    case AchievementPopupSize::Large:
        return 1.3;
    case AchievementPopupSize::ExtraLarge:
        return 1.6;
    case AchievementPopupSize::Normal:
        break;
    }
    return 1.0;
}

QLabel* CreateLabel(QWidget* parent, const QString& style) {
    auto* label = new QLabel(parent);
    label->setTextFormat(Qt::PlainText);
    label->setWordWrap(true);
    label->setStyleSheet(style);
    return label;
}

} // namespace

// The emulated screens are drawn to native windows, which regular child widgets can not reliably
// cover. A separate window works with all renderers. It never takes the focus or input.
AchievementPopup::AchievementPopup(QWidget* parent,
                                   AchievementCelebration::ButtonState button_state)
    : QWidget(parent, Qt::ToolTip | Qt::FramelessWindowHint | Qt::WindowDoesNotAcceptFocus |
                          Qt::WindowTransparentForInput),
      celebration{new AchievementCelebration(parent, std::move(button_state))} {
    setAttribute(Qt::WA_TranslucentBackground);
    setAttribute(Qt::WA_ShowWithoutActivating);

    heading_label = CreateLabel(this, QStringLiteral("color: #f2b632; background: transparent;"));
    title_label = CreateLabel(this, QStringLiteral("color: white; background: transparent;"));
    description_label =
        CreateLabel(this, QStringLiteral("color: #c8c8d0; background: transparent;"));

    icon_label = new QLabel(this);
    icon_label->setScaledContents(true);
    icon_label->setStyleSheet(QStringLiteral("background: transparent;"));

    auto* text_layout = new QVBoxLayout;
    text_layout->addWidget(heading_label);
    text_layout->addWidget(title_label);
    text_layout->addWidget(description_label);

    auto* layout = new QHBoxLayout(this);
    layout->addWidget(icon_label, 0, Qt::AlignVCenter);
    layout->addLayout(text_layout);

    unlock_sound =
        new AchievementSound(QUrl(QStringLiteral("qrc:/achievements/unlocked.wav")), this);

    timer.setSingleShot(true);
    connect(&timer, &QTimer::timeout, this, &AchievementPopup::ShowNext);
}

void AchievementPopup::ShowUnlock(QWidget* target_, const QString& title,
                                  const QString& description, int points, const QPixmap& icon) {
    target = target_;
    queue.enqueue({tr("Achievement unlocked · %1 points").arg(points), title, description, icon});
    if (!timer.isActive()) {
        ShowNext();
    }
}

void AchievementPopup::ShowSetCompleted(QWidget* target_,
                                        const AchievementCelebration::Info& info) {
    target = target_;
    completed_set = info;
    if (!timer.isActive()) {
        ShowNext();
    }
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

void AchievementPopup::HidePopup() {
    timer.stop();
    queue.clear();
    FollowWindow(nullptr);
    hide();
}

void AchievementPopup::ShowNext() {
    if (queue.isEmpty() || !target) {
        HidePopup();
        if (completed_set && target) {
            celebration->Start(target, *std::exchange(completed_set, std::nullopt));
        }
        return;
    }

    Message message;
    if (queue.size() > MaxQueued) {
        message.heading = tr("Achievements unlocked");
        message.title = tr("%1 more achievements").arg(queue.size());
        message.description = tr("See Emulation > Achievements for the full list.");
        message.icon = queue.head().icon;
        queue.clear();
    } else {
        message = queue.dequeue();
    }

    ApplyScale(PopupScale());
    icon_label->setPixmap(message.icon.isNull()
                              ? CreateTrophyPixmap(icon_label->width(), devicePixelRatioF(), true)
                              : message.icon);
    heading_label->setText(message.heading);
    title_label->setText(message.title);
    description_label->setText(message.description);
    description_label->setVisible(!message.description.isEmpty());
    layout()->activate();
    adjustSize();

    FollowWindow(target->window());
    Reposition();
    show();
    raise();
    timer.start(DisplayTimeMs);

    const auto& values = UISettings::values;
    if (values.achievement_unlock_sound.GetValue()) {
        unlock_sound->Play(QString::fromStdString(values.achievement_unlock_sound_path.GetValue()),
                           values.achievement_unlock_sound_volume.GetValue());
    }
}

void AchievementPopup::ApplyScale(qreal scale_) {
    scale = scale_;
    const auto scaled = [this](int size) { return qRound(size * scale); };

    const auto set_font = [&](QLabel* label, int pixel_size, bool bold) {
        QFont font = label->font();
        font.setPixelSize(scaled(pixel_size));
        font.setBold(bold);
        label->setFont(font);
        label->setFixedWidth(scaled(TextWidth));
    };
    set_font(heading_label, 13, true);
    set_font(title_label, 17, true);
    set_font(description_label, 13, false);

    icon_label->setFixedSize(scaled(IconSize), scaled(IconSize));
    layout()->setContentsMargins(scaled(16), scaled(12), scaled(16), scaled(12));
    layout()->setSpacing(scaled(14));
}

void AchievementPopup::Reposition() {
    if (!target) {
        return;
    }
    const QPoint top = target->mapToGlobal(QPoint(target->width() / 2, 0));
    move(top.x() - width() / 2, top.y() + std::min(TopMargin, target->height() / 10));
}

void AchievementPopup::FollowWindow(QWidget* window) {
    if (followed_window == window) {
        return;
    }
    if (followed_window) {
        followed_window->removeEventFilter(this);
    }
    followed_window = window;
    if (followed_window) {
        followed_window->installEventFilter(this);
    }
}

bool AchievementPopup::eventFilter(QObject* object, QEvent* event) {
    if (object == followed_window &&
        (event->type() == QEvent::Move || event->type() == QEvent::Resize)) {
        // The layout of the window is only up to date once it has handled the event itself
        QMetaObject::invokeMethod(this, &AchievementPopup::Reposition, Qt::QueuedConnection);
    }
    return QWidget::eventFilter(object, event);
}

void AchievementPopup::paintEvent(QPaintEvent*) {
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(QPen(QColor(242, 182, 50), 1.5));
    painter.setBrush(
        QColor(28, 28, 36, UISettings::values.achievement_popup_opacity.GetValue() * 250 / 100));
    painter.drawRoundedRect(QRectF(rect()).adjusted(1, 1, -1, -1), 10 * scale, 10 * scale);
}
