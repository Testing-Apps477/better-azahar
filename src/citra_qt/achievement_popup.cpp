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
#include "citra_qt/util/achievement_icon.h"

namespace {

constexpr int DisplayTimeMs = 5000;
constexpr int TextWidth = 300;
constexpr int IconSize = 48;
constexpr int TopMargin = 16;
/// If more than this many are waiting, the rest is summed up in a single popup.
constexpr int MaxQueued = 4;

QLabel* CreateLabel(QWidget* parent, const QString& style) {
    auto* label = new QLabel(parent);
    label->setTextFormat(Qt::PlainText);
    label->setWordWrap(true);
    label->setFixedWidth(TextWidth);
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

    heading_label = CreateLabel(
        this, QStringLiteral("color: #f2b632; font-weight: bold; background: transparent;"));
    title_label = CreateLabel(this, QStringLiteral("color: white; font-weight: bold; "
                                                   "font-size: 12pt; background: transparent;"));
    description_label =
        CreateLabel(this, QStringLiteral("color: #c8c8d0; background: transparent;"));

    auto* icon_label = new QLabel(this);
    icon_label->setPixmap(CreateTrophyPixmap(IconSize, devicePixelRatioF(), true));
    icon_label->setStyleSheet(QStringLiteral("background: transparent;"));

    auto* text_layout = new QVBoxLayout;
    text_layout->setSpacing(2);
    text_layout->addWidget(heading_label);
    text_layout->addWidget(title_label);
    text_layout->addWidget(description_label);

    auto* layout = new QHBoxLayout(this);
    layout->setContentsMargins(16, 12, 16, 12);
    layout->setSpacing(14);
    layout->addWidget(icon_label, 0, Qt::AlignVCenter);
    layout->addLayout(text_layout);

    timer.setSingleShot(true);
    connect(&timer, &QTimer::timeout, this, &AchievementPopup::ShowNext);
}

void AchievementPopup::ShowUnlock(QWidget* target_, const QString& title,
                                  const QString& description, int points) {
    target = target_;
    queue.enqueue({tr("Achievement unlocked · %1 points").arg(points), title, description});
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
    HidePopup();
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
        queue.clear();
    } else {
        message = queue.dequeue();
    }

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
    painter.setBrush(QColor(28, 28, 36, 240));
    painter.drawRoundedRect(QRectF(rect()).adjusted(1, 1, -1, -1), 10, 10);
}
