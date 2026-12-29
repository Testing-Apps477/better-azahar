// Copyright 2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <chrono>
#include <stdexcept>
#include <utility>
#include <fmt/format.h>
#include <json.hpp>
#include "common/common_paths.h"
#include "common/file_util.h"
#include "common/logging/log.h"
#include "common/swap.h"
#include "core/achievements/achievements.h"
#include "core/core.h"
#include "core/core_timing.h"
#include "core/hle/kernel/kernel.h"
#include "core/hle/kernel/process.h"
#include "core/hle/service/hid/hid.h"
#include "core/hle/service/sm/sm.h"
#include "core/memory.h"

namespace Achievements {

namespace {

constexpr s64 CheckIntervalTicks = BASE_CLOCK_RATE_ARM11 / 10;
/// Parts of a save can still be empty for a moment after it is loaded.
constexpr u32 SettledSaveChecks = 50;
constexpr u32 ProgressVersion = 1;
/// Larger targets are split into this many steps, as reporting every single one would never end.
constexpr s64 ProgressSteps = 20;

struct SavedProgress {
    std::map<std::string, s64> unlocked;
    std::map<std::string, s64> completion_times;
    std::set<std::string> disabled_patches;
    std::set<std::string> waiting_after_reset;
};

SavedProgress ParseProgress(const std::string& text) {
    const auto json = nlohmann::json::parse(text);
    if (json.at("version").get<u32>() != ProgressVersion) {
        throw std::runtime_error("unsupported version");
    }
    SavedProgress progress{.unlocked = json.at("unlocked").get<std::map<std::string, s64>>()};
    if (const auto it = json.find("completed"); it != json.end()) {
        progress.completion_times.emplace("", it->get<s64>());
    }
    if (const auto it = json.find("completed_subsets"); it != json.end()) {
        progress.completion_times.merge(it->get<std::map<std::string, s64>>());
    }
    if (const auto it = json.find("disabled_patches"); it != json.end()) {
        progress.disabled_patches = it->get<std::set<std::string>>();
    }
    if (const auto it = json.find("waiting_after_reset"); it != json.end()) {
        progress.waiting_after_reset = it->get<std::set<std::string>>();
    }
    return progress;
}

bool ReadProcessMemory(Memory::MemorySystem& memory, const Kernel::Process& process, VAddr address,
                       std::span<u8> output) {
    const u64 end = static_cast<u64>(address) + output.size();
    if (end > (1ULL << 32)) {
        return false;
    }
    for (u64 page = address & ~static_cast<u64>(Memory::CITRA_PAGE_MASK); page < end;
         page += Memory::CITRA_PAGE_SIZE) {
        if (!memory.IsValidVirtualAddress(process, static_cast<VAddr>(page))) {
            return false;
        }
    }
    memory.ReadBlock(process, address, output.data(), output.size());
    return true;
}

} // namespace

AchievementEngine::AchievementEngine(Core::System& system_) : system{system_} {}

AchievementEngine::~AchievementEngine() = default;

void AchievementEngine::SetBuiltinProvider(BuiltinProvider provider) {
    builtin_provider = std::move(provider);
}

void AchievementEngine::SetUnlockCallback(UnlockCallback callback) {
    unlock_callback = std::move(callback);
}

void AchievementEngine::SetCompletionCallback(CompletionCallback callback) {
    completion_callback = std::move(callback);
}

void AchievementEngine::SetTrackingCallback(TrackingCallback callback) {
    tracking_callback = std::move(callback);
}

void AchievementEngine::SetProgressCallback(ProgressCallback callback) {
    progress_callback = std::move(callback);
}

void AchievementEngine::Load(u64 title_id_) {
    std::scoped_lock lock{mutex};
    title_id = title_id_;
    set.reset();
    load_error.clear();
    states.clear();
    unlocked.clear();
    completion_times.clear();
    tracking_reported = false;
    disabled_patches.clear();
    waiting_after_reset.clear();
    patch_statuses.clear();
    addr_shift.reset();

    const std::string directory = FileUtil::GetUserPath(FileUtil::UserPath::AchievementsDir);
    const std::string user_path = fmt::format("{}{:016X}.json", directory, title_id);
    progress_path = fmt::format("{}progress" DIR_SEP "{:016X}.json", directory, title_id);

    std::string text;
    if (FileUtil::Exists(user_path)) {
        LOG_INFO(Core, "Loading achievements from {}", user_path);
        FileUtil::ReadFileToString(false, user_path, text);
    } else if (auto builtin = builtin_provider ? builtin_provider(title_id) : std::nullopt) {
        LOG_INFO(Core, "Loading built-in achievements for {:016X}", title_id);
        text = std::move(*builtin);
    } else {
        return;
    }

    try {
        auto parsed = AchievementSet::Parse(text);
        if (std::ranges::find(parsed.title_ids, title_id) == parsed.title_ids.end()) {
            throw std::runtime_error(fmt::format("the file is not for title {:016X}", title_id));
        }
        set = std::move(parsed);
    } catch (const std::runtime_error& error) {
        load_error = error.what();
        LOG_ERROR(Core, "Failed to load achievements: {}", load_error);
        return;
    }
    states.resize(set->achievements.size());
    patch_statuses.resize(set->patches.size());
    LoadProgress();
    std::erase_if(completion_times, [this](const auto& entry) {
        const auto ids = GetSubsetIds();
        return std::ranges::find(ids, entry.first) != ids.end() && !IsSetUnlocked(entry.first);
    });
    LOG_INFO(Core, "Loaded {} achievements for {}", set->achievements.size(), set->game);
}

void AchievementEngine::Connect(u32 process_id_) {
    std::scoped_lock lock{mutex};
    process_id = process_id_;
    ResetTransientState();

    // Registered even without achievements, as a loaded save state may contain the event
    auto& timing = system.CoreTiming();
    event = timing.RegisterEvent("AchievementEngine::run_event",
                                 [this](u64, s64 cycles_late) { RunCallback(cycles_late); });
    timing.RemoveEvent(event);
    if (set) {
        timing.ScheduleEvent(CheckIntervalTicks, event);
    }
}

void AchievementEngine::RunCallback(s64 cycles_late) {
    {
        std::scoped_lock lock{mutex};
        if (!set) {
            return;
        }
    }
    if (const auto hid =
            system.ServiceManager().GetService<Service::HID::Module::Interface>("hid:USER")) {
        pressed_buttons = hid->GetModule()->GetState().hex;
    }
    if (const auto process = system.Kernel().GetProcessById(process_id)) {
        const auto read = [&](VAddr address, std::span<u8> output) {
            return ReadProcessMemory(system.Memory(), *process, address, output);
        };
        const auto write_code = [&](VAddr address, u32 value) {
            system.Memory().Write32(*process, address, value);
            system.InvalidateCacheRange(address, sizeof(value));
        };
        Check(read, write_code);
    }
    system.CoreTiming().ScheduleEvent(CheckIntervalTicks - cycles_late, event);
}

void AchievementEngine::Check(const MemoryReader& read, const CodeWriter& write_code) {
    std::vector<AchievementInfo> new_unlocks;
    std::vector<SetCompletion> completions;
    std::optional<AchievementInfo> new_progress;
    bool started_tracking = false;
    {
        std::scoped_lock lock{mutex};
        if (!set) {
            return;
        }

        const auto shift = FindAddressShift(read);
        if (shift != addr_shift) {
            // The save data was loaded, unloaded or replaced
            ResetTransientState();
            addr_shift = shift;
            if (shift) {
                LOG_INFO(Core, "Achievements are active, address shift is {:#x}", *shift);
            } else {
                LOG_INFO(Core, "Achievements are paused");
            }
        }
        if (!shift) {
            return;
        }

        started_tracking = !std::exchange(tracking_reported, true);
        UpdatePatches(read, write_code);

        const EvalContext context{.read = read, .addr_shift = *shift};
        const s64 now = std::chrono::duration_cast<std::chrono::seconds>(
                            std::chrono::system_clock::now().time_since_epoch())
                            .count();
        const bool save_loaded =
            !set->save_loaded || set->save_loaded->Test(context).value_or(false);
        save_loaded_checks = save_loaded ? save_loaded_checks + 1 : 0;
        const bool is_settled = save_loaded_checks > SettledSaveChecks;
        bool progress_changed = false;
        double closest = 0;
        for (std::size_t i = 0; i < states.size(); ++i) {
            const auto& achievement = set->achievements[i];
            auto& state = states[i];
            if (unlocked.contains(achievement.id)) {
                continue;
            }
            if (achievement.progress) {
                state.progress = achievement.progress->value->Get(context);
            }
            const bool took_step = UpdateProgress(i, is_settled);
            const auto result = achievement.condition->Test(context);
            const bool is_challenge_active =
                achievement.challenge && achievement.challenge->Test(context).value_or(false);
            for (const auto& value : achievement.previous_values) {
                value->Update(context);
            }
            if (waiting_after_reset.contains(achievement.id)) {
                const bool is_unmet = is_settled && result == false;
                state.unmet_checks = is_unmet ? state.unmet_checks + 1 : 0;
                if (state.unmet_checks >= achievement.hold) {
                    waiting_after_reset.erase(achievement.id);
                    progress_changed = true;
                }
                state.is_challenge_active = false;
                continue;
            }
            state.is_challenge_active = is_challenge_active;
            const bool passed = result.value_or(false);
            state.held_checks = passed ? state.held_checks + 1 : 0;
            if (state.held_checks >= achievement.hold) {
                unlocked.emplace(achievement.id, now);
                state.is_challenge_active = false;
                new_unlocks.push_back(MakeInfo(i));
                LOG_INFO(Core, "Unlocked achievement {}", achievement.id);
            } else if (took_step && !passed && !achievement.hidden) {
                const double part =
                    static_cast<double>(*state.progress) / achievement.progress->target;
                if (part > closest) {
                    closest = part;
                    new_progress = MakeInfo(i);
                }
            }
        }
        // Also true without a new unlock, if the last locked achievements were removed from the set
        for (const auto& subset : GetSubsetIds()) {
            if (!completion_times.contains(subset) && IsSetUnlocked(subset)) {
                completion_times.emplace(subset, now);
                completions.push_back(MakeCompletion(subset));
                LOG_INFO(Core, "Completed the achievement set {}", subset);
            }
        }
        if (!new_unlocks.empty() || !completions.empty() || progress_changed) {
            SaveProgress();
        }
    }

    // Called without the lock, so that the frontend is free to ask for the overview
    if (started_tracking && tracking_callback) {
        tracking_callback();
    }
    if (new_progress && progress_callback) {
        progress_callback(*new_progress);
    }
    if (unlock_callback) {
        for (const auto& info : new_unlocks) {
            unlock_callback(info);
        }
    }
    if (completion_callback) {
        for (const auto& completion : completions) {
            completion_callback(completion);
        }
    }
}

bool AchievementEngine::UpdateProgress(std::size_t index, bool is_settled) {
    const auto& progress = set->achievements[index].progress;
    auto& state = states[index];
    if (!progress || !state.progress) {
        return false;
    }
    const s64 value = std::clamp<s64>(*state.progress, 0, progress->target);
    const s64 step =
        progress->target <= ProgressSteps
            ? value
            : static_cast<s64>(static_cast<double>(value) / progress->target * ProgressSteps);
    // What a save already contains when it is loaded is not new
    if (!is_settled || !state.progress_step) {
        state.progress_step = step;
        return false;
    }
    // Values that go down, such as money, are only reported again once they are higher than before
    if (step <= *state.progress_step) {
        return false;
    }
    state.progress_step = step;
    return true;
}

std::optional<u32> AchievementEngine::FindAddressShift(const MemoryReader& read) const {
    if (!set->guard) {
        return 0;
    }
    const auto passes = [&](u32 shift) {
        return set->guard->Test({.read = read, .addr_shift = shift}).value_or(false);
    };
    if (addr_shift && passes(*addr_shift)) {
        return addr_shift;
    }
    if (passes(0)) {
        return 0;
    }
    for (const auto& variant : set->variants) {
        if (passes(variant.addr_shift)) {
            return variant.addr_shift;
        }
    }
    return std::nullopt;
}

void AchievementEngine::ResetTransientState() {
    addr_shift.reset();
    save_loaded_checks = 0;
    std::ranges::fill(states, State{});
    std::ranges::fill(patch_statuses, PatchStatus::Waiting);
    if (set) {
        for (const auto& achievement : set->achievements) {
            for (const auto& value : achievement.previous_values) {
                value->Reset();
            }
        }
    }
}

AchievementInfo AchievementEngine::MakeInfo(std::size_t index) const {
    const auto& achievement = set->achievements[index];
    AchievementInfo info{
        .id = achievement.id,
        .title = achievement.title,
        .description = achievement.description,
        .points = achievement.points,
        .hidden = achievement.hidden,
        .subset = achievement.subset,
    };
    info.waiting_after_reset = waiting_after_reset.contains(achievement.id);
    if (const auto it = unlocked.find(achievement.id); it != unlocked.end()) {
        info.unlock_time = it->second;
    }
    if (achievement.progress) {
        info.progress = states[index].progress;
        info.progress_target = achievement.progress->target;
    }
    return info;
}

void AchievementEngine::UpdatePatches(const MemoryReader& read, const CodeWriter& write_code) {
    for (std::size_t i = 0; i < set->patches.size(); ++i) {
        const auto& patch = set->patches[i];
        const bool enabled = !disabled_patches.contains(patch.id);

        // Patches are made for the version of the game that the addresses are for
        u32_le current{};
        PatchStatus status = PatchStatus::Incompatible;
        if (addr_shift == 0u &&
            read(patch.address, {reinterpret_cast<u8*>(&current), sizeof(current)}) &&
            (current == patch.original || current == patch.value)) {
            status = enabled ? PatchStatus::On : PatchStatus::Off;
            const u32 wanted = enabled ? patch.value : patch.original;
            if (current != wanted) {
                write_code(patch.address, wanted);
            }
        }
        if (status != patch_statuses[i]) {
            LOG_INFO(Core, "Patch {} is {}", patch.id,
                     status == PatchStatus::On    ? "on"
                     : status == PatchStatus::Off ? "off"
                                                  : "not compatible with this game");
            patch_statuses[i] = status;
        }
    }
}

void AchievementEngine::ResetAchievements(std::span<const std::string> ids) {
    std::scoped_lock lock{mutex};
    if (!set) {
        return;
    }
    for (std::size_t i = 0; i < states.size(); ++i) {
        const auto& id = set->achievements[i].id;
        if (std::ranges::find(ids, id) != ids.end() && unlocked.erase(id) != 0) {
            waiting_after_reset.insert(id);
            states[i] = {};
            completion_times.erase(set->achievements[i].subset);
        }
    }
    SaveProgress();
}

void AchievementEngine::SetPatchEnabled(const std::string& id, bool enabled) {
    std::scoped_lock lock{mutex};
    if (enabled) {
        disabled_patches.erase(id);
    } else {
        disabled_patches.insert(id);
    }
    SaveProgress();
}

std::vector<std::string> AchievementEngine::GetSubsetIds() const {
    std::vector<std::string> ids{""};
    for (const auto& subset : set->subsets) {
        ids.push_back(subset.id);
    }
    return ids;
}

bool AchievementEngine::IsSetUnlocked(const std::string& subset) const {
    bool has_achievements = false;
    for (const auto& achievement : set->achievements) {
        if (achievement.subset != subset) {
            continue;
        }
        if (!unlocked.contains(achievement.id)) {
            return false;
        }
        has_achievements = true;
    }
    return has_achievements;
}

SetCompletion AchievementEngine::MakeCompletion(const std::string& subset) const {
    SetCompletion completion{.game = set->game};
    if (const auto it = std::ranges::find(set->subsets, subset, &Subset::id);
        it != set->subsets.end()) {
        completion.subset_title = it->title;
    }
    for (const auto& achievement : set->achievements) {
        if (achievement.subset == subset) {
            ++completion.achievement_count;
            completion.points += achievement.points;
        }
    }
    return completion;
}

std::optional<s64> AchievementEngine::GetCompletionTime(const std::string& subset) const {
    const auto it = completion_times.find(subset);
    return it == completion_times.end() ? std::nullopt : std::optional{it->second};
}

std::vector<AchievementInfo> AchievementEngine::GetActiveChallenges() const {
    std::scoped_lock lock{mutex};
    std::vector<AchievementInfo> challenges;
    for (std::size_t i = 0; i < states.size(); ++i) {
        if (states[i].is_challenge_active) {
            challenges.push_back(MakeInfo(i));
        }
    }
    return challenges;
}

Overview AchievementEngine::GetOverview() const {
    std::scoped_lock lock{mutex};
    Overview overview{.title_id = title_id, .error = load_error};
    if (set) {
        overview.is_tracking = addr_shift.has_value();
        overview.completion_time = GetCompletionTime("");
        for (const auto& subset : set->subsets) {
            overview.subsets.push_back({
                .id = subset.id,
                .title = subset.title,
                .completion_time = GetCompletionTime(subset.id),
            });
        }
        overview.game = set->game;
        for (std::size_t i = 0; i < set->achievements.size(); ++i) {
            overview.achievements.push_back(MakeInfo(i));
        }
        for (std::size_t i = 0; i < set->patches.size(); ++i) {
            const auto& patch = set->patches[i];
            overview.patches.push_back({
                .id = patch.id,
                .name = patch.name,
                .enabled = !disabled_patches.contains(patch.id),
                .status = patch_statuses[i],
            });
        }
    }
    return overview;
}

void AchievementEngine::LoadProgress() {
    if (!FileUtil::Exists(progress_path)) {
        return;
    }
    std::string text;
    FileUtil::ReadFileToString(false, progress_path, text);
    try {
        auto progress = ParseProgress(text);
        unlocked = std::move(progress.unlocked);
        completion_times = std::move(progress.completion_times);
        disabled_patches = std::move(progress.disabled_patches);
        waiting_after_reset = std::move(progress.waiting_after_reset);
    } catch (const std::exception& error) {
        // Keep the file, as the next unlock would overwrite it
        const std::string backup_path = progress_path + ".bak";
        LOG_ERROR(Core, "Achievement progress is damaged ({}), moving it to {}", error.what(),
                  backup_path);
        FileUtil::Rename(progress_path, backup_path);
    }
}

void AchievementEngine::SaveProgress() const {
    nlohmann::json json{{"version", ProgressVersion}, {"unlocked", unlocked}};
    // The main set has an entry of its own, so that earlier versions can read it
    if (const auto main_time = GetCompletionTime("")) {
        json["completed"] = *main_time;
    }
    auto subset_times = completion_times;
    subset_times.erase("");
    if (!subset_times.empty()) {
        json["completed_subsets"] = subset_times;
    }
    if (!disabled_patches.empty()) {
        json["disabled_patches"] = disabled_patches;
    }
    if (!waiting_after_reset.empty()) {
        json["waiting_after_reset"] = waiting_after_reset;
    }
    const std::string text = json.dump(4);

    // Written to a second file first, so that a crash can not damage the existing progress
    const std::string temporary_path = progress_path + ".tmp";
    if (!FileUtil::CreateFullPath(progress_path) ||
        FileUtil::WriteStringToFile(false, temporary_path, text) != text.size() ||
        !FileUtil::Rename(temporary_path, progress_path)) {
        LOG_ERROR(Core, "Failed to save achievement progress to {}", progress_path);
    }
}

} // namespace Achievements
