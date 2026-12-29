// Copyright 2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <QPointer>
#include <QWidget>

/// A window on top of the emulated screens that never takes the focus. The screens are drawn to
/// native windows, which regular child widgets can not reliably cover. A separate window works with
/// all renderers.
class AchievementOverlay : public QWidget {
    Q_OBJECT

public:
    AchievementOverlay(QWidget* parent, bool accepts_mouse);

protected:
    /// Shows the window on top of the target, and keeps it there if the target is moved.
    void ShowOver(QWidget* target);
    void HideOverlay();

    /// Returns the part of the target that the window covers, relative to the target.
    virtual QRect GetArea(const QSize& target_size) const = 0;

    void Reposition();

    QWidget* Target() const {
        return target;
    }

    bool eventFilter(QObject* object, QEvent* event) override;

private:
    QPointer<QWidget> target;
    QPointer<QWidget> followed_window;
};
