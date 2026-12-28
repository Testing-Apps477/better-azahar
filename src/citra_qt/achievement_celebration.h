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
#include <QPointer>
#include <QString>
#include <QTimer>
#include <QWidget>

class AchievementSound;

/// Covers the emulated screens with a celebration when every achievement of a game is unlocked.
/// It closes by itself, or when a key, mouse button or button of the emulated console is pressed.
class AchievementCelebration : public QWidget {
    Q_OBJECT

public:
    struct Info {
        QString game;
        QPixmap icon;
        int achievement_count = 0;
        int points = 0;
        quint64 play_time_seconds = 0;
    };

    /// Returns the pressed buttons of the emulated console.
    using ButtonState = std::function<quint32()>;

    AchievementCelebration(QWidget* parent, ButtonState button_state);

    void Start(QWidget* target, const Info& info);
    void Stop();

    AchievementSound& Sound() {
        return *fanfare;
    }

protected:
    void paintEvent(QPaintEvent* event) override;
    bool eventFilter(QObject* object, QEvent* event) override;

private:
    struct Sparkle {
        /// In units of the size of the card, relative to its center.
        QPointF velocity;
        QColor color;
        qreal size;
        qreal delay;
        bool is_cross;
    };

    void OnFrame();
    bool CanBeDismissed() const;
    void PaintRays(QPainter& painter, qreal seconds) const;
    void PaintSparkles(QPainter& painter, qreal seconds) const;
    void PaintCard(QPainter& painter) const;

    ButtonState button_state;
    quint32 previous_buttons = 0;
    QPointer<QWidget> target;
    Info info;
    QString date;
    std::vector<Sparkle> sparkles;
    QElapsedTimer elapsed;
    QTimer frame_timer;
    AchievementSound* fanfare;
};
