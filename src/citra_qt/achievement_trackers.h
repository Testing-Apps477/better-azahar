// Copyright 2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <functional>
#include <optional>
#include <vector>
#include <QElapsedTimer>
#include <QPixmap>
#include <QString>
#include <QTimer>
#include "citra_qt/achievement_overlay.h"

/// Shows at the bottom right of the emulated screens which achievements are being attempted, and
/// for a moment how far one is that counts something.
class AchievementTrackers : public AchievementOverlay {
    Q_OBJECT

public:
    struct Challenge {
        QString id;
        QString title;
        QPixmap icon;
    };

    /// Returns the achievements that are being attempted right now.
    using ChallengeProvider = std::function<std::vector<Challenge>()>;

    AchievementTrackers(QWidget* parent, ChallengeProvider provider);

    /// Looks for active challenges until Stop is called.
    void Start(QWidget* target);
    void Stop();

    void ShowProgress(QWidget* target, const QString& title, qint64 value, qint64 goal,
                      const QPixmap& icon);

    /// Shows an example of both for a few seconds.
    void Preview(QWidget* target, const QPixmap& icon);

protected:
    void paintEvent(QPaintEvent* event) override;
    QRect GetArea(const QSize& target_size) const override;

private:
    struct Tracker {
        Challenge challenge;
        bool is_preview = false;
        QElapsedTimer age;
        /// Runs once it is no longer active.
        QElapsedTimer hiding;
    };

    struct Progress {
        QString title;
        QString value;
        qreal part = 0;
        QPixmap icon;
        QElapsedTimer age;
    };

    void OnFrame();
    void UpdateTrackers();
    qreal GetScale(const QSize& target_size) const;
    qreal GetWidth(const Tracker& tracker) const;
    QSizeF GetProgressSize() const;
    /// Calls the function with the rectangles, relative to the bottom right in units of the scale.
    /// The progress has no tracker.
    void ForEachPanel(const QSize& target_size,
                      const std::function<void(const Tracker*, const QRectF&)>& function) const;

    ChallengeProvider provider;
    QPointer<QWidget> screens;
    bool is_running = false;
    std::vector<Tracker> trackers;
    std::optional<Progress> progress;
    QTimer frame_timer;
};
