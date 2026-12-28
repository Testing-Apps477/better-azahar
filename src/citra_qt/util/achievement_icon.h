// Copyright 2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <QPixmap>

/// Draws a trophy, in gold if it is unlocked and in gray otherwise.
QPixmap CreateTrophyPixmap(int size, qreal device_pixel_ratio, bool unlocked);
