// Copyright 2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <optional>
#include <QPixmap>
#include <QPointer>
#include <QQueue>
#include <QString>
#include <QTimer>
#include <QWidget>
#include "citra_qt/achievement_celebration.h"

class AchievementSound;
class QLabel;

/// Shows unlocked achievements one after another on top of the emulated screens.
class AchievementPopup : public QWidget {
    Q_OBJECT

public:
    AchievementPopup(QWidget* parent, AchievementCelebration::ButtonState button_state);

    /// Shows the popup at the top of the target, or queues it if another one is visible.
    void ShowUnlock(QWidget* target, const QString& title, const QString& description, int points,
                    const QPixmap& icon);

    /// Starts the celebration after the unlocks that are still queued.
    void ShowSetCompleted(QWidget* target, const AchievementCelebration::Info& info);

    /// Hides everything and forgets the queued ones.
    void Clear();

    AchievementSound& UnlockSound();
    AchievementSound& SetCompletedSound();

protected:
    void paintEvent(QPaintEvent* event) override;
    bool eventFilter(QObject* object, QEvent* event) override;

private:
    struct Message {
        QString heading;
        QString title;
        QString description;
        QPixmap icon;
    };

    void ShowNext();
    void HidePopup();
    void ApplyScale(qreal scale);
    void Reposition();
    void FollowWindow(QWidget* window);

    QPointer<QWidget> target;
    QPointer<QWidget> followed_window;
    QQueue<Message> queue;
    std::optional<AchievementCelebration::Info> completed_set;
    AchievementCelebration* celebration;
    QTimer timer;
    AchievementSound* unlock_sound;
    qreal scale = 1.0;
    QLabel* icon_label;
    QLabel* heading_label;
    QLabel* title_label;
    QLabel* description_label;
};
