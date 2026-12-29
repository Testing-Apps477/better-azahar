// Copyright 2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <optional>
#include <QElapsedTimer>
#include <QPixmap>
#include <QQueue>
#include <QString>
#include <QTimer>
#include "citra_qt/achievement_celebration.h"
#include "citra_qt/achievement_overlay.h"

class AchievementSound;

/// Shows unlocked achievements and notes one after another on top of the emulated screens.
class AchievementPopup : public AchievementOverlay {
    Q_OBJECT

public:
    struct Note {
        QString title;
        QString text;
        QPixmap icon;
        /// Also shown if these popups are turned off.
        bool is_important = false;
    };

    AchievementPopup(QWidget* parent, AchievementCelebration::ButtonState button_state);

    /// Shows the popup on the target, or queues it if another one is visible.
    void ShowUnlock(QWidget* target, const QString& title, const QString& description, int points,
                    const QPixmap& icon);

    /// Shows a message about the achievements in general.
    void ShowNote(QWidget* target, const Note& note);

    /// Starts the celebration after the popups that are still queued.
    void ShowSetCompleted(QWidget* target, const AchievementCelebration::Info& info);

    /// Shows an example over everything else, right away and even if it is turned off.
    void PreviewUnlock(QWidget* target, const QPixmap& icon);
    void PreviewSetCompleted(QWidget* target, const AchievementCelebration::Info& info);

    /// Closes the example of a completed set. Returns false if there is none.
    bool DismissPreview();

    /// Hides everything and forgets the queued ones.
    void Clear();

    AchievementSound& UnlockSound();
    AchievementSound& SetCompletedSound();

protected:
    void paintEvent(QPaintEvent* event) override;
    QRect GetArea(const QSize& target_size) const override;

private:
    struct Message {
        QString label;
        QString title;
        QString description;
        int points = 0;
        QPixmap icon;
        bool is_unlock = false;
        bool is_enabled = true;
    };

    /// Where everything is, in the unit that the popup is drawn in.
    struct Layout {
        QStringList title;
        QStringList description;
        QString points;
        QSizeF size;
        qreal text_x = 0;
        qreal text_height = 0;
        qreal points_width = 0;
    };

    void Enqueue(QWidget* target, Message message);
    void ShowNext();
    void OnFrame();
    void HidePopup();
    int GetDuration() const;
    Layout MakeLayout(qreal max_width) const;
    qreal GetScale(const QSize& target_size) const;

    /// Remains set between the popups, unlike the one of the window.
    QPointer<QWidget> next_target;
    QQueue<Message> queue;
    std::optional<Message> current;
    std::optional<AchievementCelebration::Info> completed_set;
    AchievementCelebration* celebration;
    QElapsedTimer elapsed;
    QTimer frame_timer;
    QTimer wait_timer;
    AchievementSound* unlock_sound;
};
