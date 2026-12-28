// Copyright 2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <QPixmap>
#include <QString>

/// Draws a trophy, in gold if it is unlocked and in gray otherwise.
QPixmap CreateTrophyPixmap(int size, qreal device_pixel_ratio, bool unlocked);

/// Returns the picture of an achievement, or a null pixmap if it has none. A picture in the user
/// directory is used instead of the built-in one. The ID "_hidden" is for hidden achievements.
QPixmap LoadAchievementPixmap(quint64 title_id, const QString& id);

/// Returns a darker gray version, for achievements that are locked.
QPixmap ToLockedPixmap(const QPixmap& pixmap);
