// Copyright 2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <optional>
#include <QPointer>
#include <QQueue>
#include <QString>
#include <QTimer>
#include <QWidget>
#include "citra_qt/achievement_celebration.h"

class QLabel;

/// Shows unlocked achievements one after another on top of the emulated screens.
class AchievementPopup : public QWidget {
    Q_OBJECT

public:
    AchievementPopup(QWidget* parent, AchievementCelebration::ButtonState button_state);

    /// Shows the popup at the top of the target, or queues it if another one is visible.
    void ShowUnlock(QWidget* target, const QString& title, const QString& description, int points);

    /// Starts the celebration after the unlocks that are still queued.
    void ShowSetCompleted(QWidget* target, const AchievementCelebration::Info& info);

    /// Hides everything and forgets the queued ones.
    void Clear();

protected:
    void paintEvent(QPaintEvent* event) override;
    bool eventFilter(QObject* object, QEvent* event) override;

private:
    struct Message {
        QString heading;
        QString title;
        QString description;
    };

    void ShowNext();
    void HidePopup();
    void Reposition();
    void FollowWindow(QWidget* window);

    QPointer<QWidget> target;
    QPointer<QWidget> followed_window;
    QQueue<Message> queue;
    std::optional<AchievementCelebration::Info> completed_set;
    AchievementCelebration* celebration;
    QTimer timer;
    QLabel* heading_label;
    QLabel* title_label;
    QLabel* description_label;
};
