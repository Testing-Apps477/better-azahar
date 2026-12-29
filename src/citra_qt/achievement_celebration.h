// Copyright 2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <functional>
#include <vector>
#include <QColor>
#include <QElapsedTimer>
#include <QPixmap>
#include <QPointF>
#include <QString>
#include <QTimer>
#include "citra_qt/achievement_overlay.h"

class AchievementSound;

/// Covers the emulated screens with a celebration when every achievement of a set is unlocked.
/// It closes by itself, or when a key, mouse button or button of the emulated console is pressed.
class AchievementCelebration : public AchievementOverlay {
    Q_OBJECT

public:
    struct Info {
        QString game;
        /// Empty for the main set.
        QString subset;
        QString player;
        QPixmap icon;
        int achievement_count = 0;
        int points = 0;
        quint64 play_time_seconds = 0;
    };

    /// Returns the pressed buttons of the emulated console.
    using ButtonState = std::function<quint32()>;

    AchievementCelebration(QWidget* parent, ButtonState button_state);

    void Start(QWidget* target, const Info& info, bool is_preview);
    void Stop();
    void PlaySound();

    bool IsPreview() const {
        return is_preview && isVisible();
    }

    AchievementSound& Sound() {
        return *fanfare;
    }

protected:
    void paintEvent(QPaintEvent* event) override;
    bool eventFilter(QObject* object, QEvent* event) override;
    QRect GetArea(const QSize& target_size) const override;

private:
    struct Sparkle {
        /// In units of the size of the window, relative to its center.
        QPointF velocity;
        QColor color;
        qreal radius;
        qreal delay;
        bool is_star;
    };

    void OnFrame();
    bool CanBeDismissed() const;
    qint64 GetDuration() const;
    void PaintRays(QPainter& painter, const QColor& color, qreal seconds) const;
    void PaintSparkles(QPainter& painter, qreal scale, qreal seconds) const;
    void PaintCard(QPainter& painter, const QColor& accent) const;

    ButtonState button_state;
    quint32 previous_buttons = 0;
    Info info;
    bool is_preview = false;
    QString date;
    std::vector<Sparkle> sparkles;
    QElapsedTimer elapsed;
    QTimer frame_timer;
    AchievementSound* fanfare;
};
