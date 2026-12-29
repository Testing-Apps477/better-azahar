// Copyright 2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <QPixmap>
#include <QString>
#include <QTimer>
#include "citra_qt/achievement_overlay.h"
#include "common/common_types.h"

/// What is shown about a save state slot.
struct StateSlotInfo {
    u32 slot = 1;
    bool is_used = false;
    QString time;
    /// Empty if there is none.
    QPixmap picture;
};

/// Draws a panel with the picture of a slot. The height of the panel depends on the picture.
void DrawStateSlot(QPainter& painter, const QRectF& panel, const QString& title,
                   const StateSlotInfo& info);
qreal GetStateSlotHeight(qreal width, const StateSlotInfo& info);

/// Shows the selected slot on top of the emulated screens for a moment.
class StateSlotPopup : public AchievementOverlay {
    Q_OBJECT

public:
    explicit StateSlotPopup(QWidget* parent);

    void ShowSlot(QWidget* target, const QString& title, const StateSlotInfo& info);
    void Clear();

protected:
    void paintEvent(QPaintEvent* event) override;
    QRect GetArea(const QSize& target_size) const override;

private:
    QString title;
    StateSlotInfo info;
    QTimer hide_timer;
};
