// Copyright 2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <vector>
#include "common/common_types.h"
#include "core/achievements/achievement_set.h"

namespace Core {
class System;
struct TimingEventType;
} // namespace Core

namespace Achievements {

/// What the frontend needs to know to show an achievement.
struct AchievementInfo {
    std::string id;
    std::string title;
    std::string description;
    u32 points = 0;
    bool hidden = false;
    /// When the achievement was unlocked, in seconds since the Unix epoch.
    std::optional<s64> unlock_time;
    /// Only known while the save data of the game is loaded.
    std::optional<s64> progress;
    s64 progress_target = 0;
};

struct Overview {
    std::string game;
    std::vector<AchievementInfo> achievements;
    /// Set if there is a file for the game, but it could not be used.
    std::string error;
};

class AchievementEngine {
public:
    /// Returns the text of the achievement file that ships with the frontend, if there is one.
    using BuiltinProvider = std::function<std::optional<std::string>(u64 title_id)>;
    using UnlockCallback = std::function<void(const AchievementInfo&)>;

    explicit AchievementEngine(Core::System& system);
    ~AchievementEngine();

    /// Must be set before a game is loaded.
    void SetBuiltinProvider(BuiltinProvider provider);

    /// The callback runs on the emulation thread. Must be set before a game is loaded.
    void SetUnlockCallback(UnlockCallback callback);

    /// Loads the achievements and the saved progress for a title. A file in the user directory is
    /// used instead of the one that ships with the frontend.
    void Load(u64 title_id);

    /// Starts checking the memory of a process. Called on boot and after loading a save state.
    void Connect(u32 process_id);

    /// Runs a single check of all locked achievements.
    void Check(const MemoryReader& read);

    /// Returns a copy of the current state. Can be called from any thread.
    Overview GetOverview() const;

private:
    struct State {
        u32 held_checks = 0;
        std::optional<s64> progress;
    };

    void RunCallback(s64 cycles_late);
    std::optional<u32> FindAddressShift(const MemoryReader& read) const;
    void ResetTransientState();
    AchievementInfo MakeInfo(std::size_t index) const;
    void LoadProgress();
    void SaveProgress() const;

    Core::System& system;
    Core::TimingEventType* event = nullptr;
    u32 process_id = 0;
    BuiltinProvider builtin_provider;
    UnlockCallback unlock_callback;

    mutable std::mutex mutex;
    std::optional<AchievementSet> set;
    std::string load_error;
    std::string progress_path;
    /// One entry for each achievement in the set.
    std::vector<State> states;
    /// Achievement IDs and unlock times. Keeps IDs that are not in the current set.
    std::map<std::string, s64> unlocked;
    /// The address shift for which the guard was true in the last check.
    std::optional<u32> addr_shift;
};

} // namespace Achievements
