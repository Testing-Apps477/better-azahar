// Copyright 2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <QEvent>
#include <QWindow>
#include "citra_qt/achievement_overlay.h"

// A tool window stays above the window that it belongs to, but not above other programs
AchievementOverlay::AchievementOverlay(QWidget* parent, bool accepts_mouse)
    : QWidget(parent, Qt::Tool | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint |
                          Qt::WindowDoesNotAcceptFocus |
                          (accepts_mouse ? Qt::WindowFlags{} : Qt::WindowTransparentForInput)) {
    setAttribute(Qt::WA_TranslucentBackground);
    setAttribute(Qt::WA_ShowWithoutActivating);
    setAttribute(Qt::WA_MacAlwaysShowToolWindow);
    setFocusPolicy(Qt::NoFocus);
}

void AchievementOverlay::ShowOver(QWidget* target_) {
    if (target != target_ || followed_window != target_->window()) {
        HideOverlay();
        target = target_;
        followed_window = target->window();
        target->installEventFilter(this);
        if (followed_window != target) {
            followed_window->installEventFilter(this);
        }
    }
    Reposition();
    if (!isVisible()) {
        // The screens can be in a window of their own, which would otherwise cover this one
        winId();
        if (auto* owner = followed_window->windowHandle()) {
            windowHandle()->setTransientParent(owner);
        }
        show();
        raise();
    }
}

void AchievementOverlay::HideOverlay() {
    if (target) {
        target->removeEventFilter(this);
    }
    if (followed_window) {
        followed_window->removeEventFilter(this);
    }
    target = nullptr;
    followed_window = nullptr;
    hide();
}

void AchievementOverlay::Reposition() {
    if (!target) {
        return;
    }
    const QRect area = GetArea(target->size());
    const QRect global(target->mapToGlobal(area.topLeft()), area.size());
    if (geometry() != global) {
        setGeometry(global);
    }
}

bool AchievementOverlay::eventFilter(QObject* object, QEvent* event) {
    if ((object == target || object == followed_window) &&
        (event->type() == QEvent::Move || event->type() == QEvent::Resize)) {
        // The layout of the window is only up to date once it has handled the event itself
        QMetaObject::invokeMethod(this, &AchievementOverlay::Reposition, Qt::QueuedConnection);
    }
    return QWidget::eventFilter(object, event);
}
