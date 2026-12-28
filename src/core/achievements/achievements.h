// Copyright 2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <atomic>
#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <span>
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
    /// The achievement was reset, and what it asks for is still done in the current save.
    bool waiting_after_reset = false;
};

enum class PatchStatus {
    /// No save data is loaded, or the first check did not run yet.
    Waiting,
    Off,
    On,
    /// The game is a different version, or something else changed the same instruction.
    Incompatible,
};

struct PatchInfo {
    std::string id;
    std::string name;
    bool enabled = false;
    PatchStatus status = PatchStatus::Waiting;
};

struct Overview {
    u64 title_id = 0;
    std::string game;
    std::vector<AchievementInfo> achievements;
    std::vector<PatchInfo> patches;
    /// Set if there is a file for the game, but it could not be used.
    std::string error;
    /// When the whole set was completed, in seconds since the Unix epoch.
    std::optional<s64> completion_time;
};

/// Passed to the frontend when the last achievement of a set is unlocked.
struct SetCompletion {
    std::string game;
    u32 achievement_count = 0;
    u32 points = 0;
};

class AchievementEngine {
public:
    /// Returns the text of the achievement file that ships with the frontend, if there is one.
    using BuiltinProvider = std::function<std::optional<std::string>(u64 title_id)>;
    using UnlockCallback = std::function<void(const AchievementInfo&)>;
    using CompletionCallback = std::function<void(const SetCompletion&)>;

    /// Writes an instruction of the game.
    using CodeWriter = std::function<void(VAddr address, u32 value)>;

    explicit AchievementEngine(Core::System& system);
    ~AchievementEngine();

    /// Must be set before a game is loaded.
    void SetBuiltinProvider(BuiltinProvider provider);

    /// The callback runs on the emulation thread. Must be set before a game is loaded.
    void SetUnlockCallback(UnlockCallback callback);

    /// Called after the callback for the last unlock, under the same conditions.
    void SetCompletionCallback(CompletionCallback callback);

    /// Loads the achievements and the saved progress for a title. A file in the user directory is
    /// used instead of the one that ships with the frontend.
    void Load(u64 title_id);

    /// Starts checking the memory of a process. Called on boot and after loading a save state.
    void Connect(u32 process_id);

    /// Runs a single check of all locked achievements, and applies or reverts the patches.
    void Check(const MemoryReader& read, const CodeWriter& write_code);

    /// Locks achievements again. They can only be unlocked after their condition was false in a
    /// loaded save, as they would otherwise unlock right away.
    void ResetAchievements(std::span<const std::string> ids);

    /// Remembers whether a patch is enabled. It is applied or reverted in the next check.
    void SetPatchEnabled(const std::string& id, bool enabled);

    /// Returns the buttons of the emulated console that were pressed in the last check. Lets the
    /// frontend react to controllers without touching the emulated system from another thread.
    u32 GetPressedButtons() const {
        return pressed_buttons;
    }

    /// Returns a copy of the current state. Can be called from any thread.
    Overview GetOverview() const;

private:
    struct State {
        u32 held_checks = 0;
        /// Consecutive checks in which the condition was false, only used after a reset.
        u32 unmet_checks = 0;
        std::optional<s64> progress;
    };

    void RunCallback(s64 cycles_late);
    std::optional<u32> FindAddressShift(const MemoryReader& read) const;
    void UpdatePatches(const MemoryReader& read, const CodeWriter& write_code);
    void ResetTransientState();
    AchievementInfo MakeInfo(std::size_t index) const;
    bool IsSetUnlocked() const;
    SetCompletion MakeCompletion() const;
    void LoadProgress();
    void SaveProgress() const;

    Core::System& system;
    Core::TimingEventType* event = nullptr;
    u32 process_id = 0;
    std::atomic<u32> pressed_buttons = 0;
    BuiltinProvider builtin_provider;
    UnlockCallback unlock_callback;
    CompletionCallback completion_callback;

    mutable std::mutex mutex;
    std::optional<AchievementSet> set;
    std::string load_error;
    u64 title_id = 0;
    std::string progress_path;
    /// One entry for each achievement in the set.
    std::vector<State> states;
    /// One entry for each patch in the set.
    std::vector<PatchStatus> patch_statuses;
    /// Patches are enabled unless they are turned off.
    std::set<std::string> disabled_patches;
    /// Achievement IDs and unlock times. Keeps IDs that are not in the current set.
    std::map<std::string, s64> unlocked;
    /// Achievements that were reset, until their condition is false.
    std::set<std::string> waiting_after_reset;
    /// When the set was completed. Cleared if achievements are added to the set later.
    std::optional<s64> completion_time;
    /// Consecutive checks in which a save was loaded.
    u32 save_loaded_checks = 0;
    /// The address shift for which the guard was true in the last check.
    std::optional<u32> addr_shift;
};

} // namespace Achievements
