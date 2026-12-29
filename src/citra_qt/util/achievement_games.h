// Copyright 2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <vector>
#include <QString>

namespace Achievements {
class AchievementEngine;
}

/// A game that has achievements, whether or not it is installed.
struct AchievementGame {
    quint64 title_id = 0;
    QString name;
    int unlocked = 0;
    int total = 0;
};

/// Returns the games with a built-in achievement file or one in the user directory, sorted by name.
/// They are loaded one after the other to read their progress, so no game may be running, and the
/// one to show has to be loaded afterwards.
std::vector<AchievementGame> FindAchievementGames(Achievements::AchievementEngine& engine);
