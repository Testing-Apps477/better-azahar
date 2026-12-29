// Copyright 2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <vector>
#include <catch2/catch_test_macros.hpp>
#include <fmt/format.h>
#include "common/file_util.h"
#include "core/achievements/achievements.h"
#include "core/core.h"

using namespace Achievements;

namespace {

constexpr VAddr Base = 0x08000000;
constexpr u64 TitleId = 0x0004000000000000;

/// A small mapped range, everything else is unmapped.
struct FakeMemory {
    std::vector<u8> bytes = std::vector<u8>(0x100);

    bool Read(VAddr address, std::span<u8> output) const {
        if (address < Base || address - Base + output.size() > bytes.size()) {
            return false;
        }
        std::copy_n(bytes.begin() + (address - Base), output.size(), output.begin());
        return true;
    }

    MemoryReader Reader() const {
        return [this](VAddr address, std::span<u8> output) { return Read(address, output); };
    }

    u32 Read32(u32 offset) const {
        return bytes[offset] | bytes[offset + 1] << 8 | bytes[offset + 2] << 16 |
               static_cast<u32>(bytes[offset + 3]) << 24;
    }

    void Write32(u32 offset, u32 value) {
        for (u32 i = 0; i < 4; ++i) {
            bytes[offset + i] = static_cast<u8>(value >> (8 * i));
        }
    }
};

std::string MakeSet(const std::string& achievements, const std::string& extra = "") {
    return fmt::format(R"({{"format_version": 1, "game": "Test", "title_ids": ["{:016X}"], {}
                           "achievements": [{}]}})",
                       TitleId, extra, achievements);
}

std::string MakeAchievement(const std::string& condition, const std::string& extra = "",
                            const std::string& id = "test") {
    return fmt::format(R"({{"id": "{}", "title": "T", "description": "D", "points": 5, {}
                           "condition": {}}})",
                       id, extra, condition);
}

std::optional<bool> Test(const FakeMemory& memory, const std::string& condition) {
    const auto set = AchievementSet::Parse(MakeSet(MakeAchievement(condition)));
    const auto reader = memory.Reader();
    return set.achievements[0].condition->Test({.read = reader});
}

/// Checks the result of a value by comparing it to the expected number.
bool ValueIs(const FakeMemory& memory, const std::string& value, s64 expected) {
    return Test(memory, fmt::format(R"({{"left": {}, "op": "==", "right": {}}})", value, expected))
        .value_or(false);
}

/// Points the achievements directory to an empty temporary one.
class TemporaryDirectory {
public:
    TemporaryDirectory()
        : path{std::filesystem::temp_directory_path() / "azahar_achievement_test"} {
        std::filesystem::remove_all(path);
        std::filesystem::create_directories(path);
        FileUtil::UpdateUserPath(FileUtil::UserPath::AchievementsDir, path.string());
    }

    ~TemporaryDirectory() {
        FileUtil::UpdateUserPath(FileUtil::UserPath::AchievementsDir, original_path);
        std::error_code error;
        std::filesystem::remove_all(path, error);
    }

private:
    std::string original_path = FileUtil::GetUserPath(FileUtil::UserPath::AchievementsDir);
    std::filesystem::path path;
};

struct EngineFixture {
    explicit EngineFixture(std::string json) {
        Start(std::move(json));
    }

    void Start(std::string json) {
        engine.emplace(system);
        engine->SetBuiltinProvider([json](u64) { return json; });
        engine->SetUnlockCallback(
            [this](const AchievementInfo& info) { unlocks.push_back(info.id); });
        engine->SetCompletionCallback(
            [this](const SetCompletion& completion) { completions.push_back(completion.points); });
        engine->SetTrackingCallback([this] { ++tracking_count; });
        engine->SetProgressCallback(
            [this](const AchievementInfo& info) { progressed.emplace_back(info.id); });
        engine->Load(TitleId);
    }

    void Check(int count = 1) {
        for (int i = 0; i < count; ++i) {
            engine->Check(memory.Reader(), [this](VAddr address, u32 value) {
                memory.Write32(address - Base, value);
            });
        }
    }

    TemporaryDirectory directory;
    Core::System system;
    FakeMemory memory;
    std::optional<AchievementEngine> engine;
    std::vector<std::string> unlocks;
    std::vector<u32> completions;
    std::vector<std::string> progressed;
    int tracking_count = 0;
};

constexpr auto FirstByteSet = R"({"left": {"read": "u8", "addr": "0x08000000"},
                                  "op": "==", "right": 1})";

} // namespace

TEST_CASE("Achievement values", "[core][achievements]") {
    FakeMemory memory;
    memory.Write32(0, 0x81020304);

    SECTION("reads are little-endian and masked") {
        CHECK(ValueIs(memory, R"({"read": "u8", "addr": "0x08000000"})", 0x04));
        CHECK(ValueIs(memory, R"({"read": "u16", "addr": "0x08000000"})", 0x0304));
        CHECK(ValueIs(memory, R"({"read": "u32", "addr": "0x08000000"})", 0x81020304));
        CHECK(
            ValueIs(memory, R"({"read": "u32", "addr": "0x08000000", "mask": "0xFF00"})", 0x0300));
    }

    SECTION("pointers are followed") {
        memory.Write32(0x10, Base + 0x20);
        memory.Write32(0x24, Base + 0x30);
        memory.Write32(0x38, 1234);
        CHECK(ValueIs(memory, R"({"read": "u32", "addr": "0x08000010", "pointer": ["0x4", 8]})",
                      1234));
    }

    SECTION("bits are counted") {
        CHECK(ValueIs(memory, R"({"count_bits": {"addr": "0x08000000", "length": 4}})", 6));
        CHECK(ValueIs(memory,
                      R"({"count_bits": {"addr": "0x08000000", "length": 4, "mask": "FF000080"}})",
                      2));
        // 0x04 | 0x03
        CHECK(ValueIs(
            memory, R"({"count_bits": {"addrs": ["0x08000000", "0x08000001"], "length": 1}})", 3));
    }

    SECTION("only slots with an item and a quantity are counted") {
        memory.Write32(0x40, 0x00010001);
        memory.Write32(0x44, 0x00000001);
        memory.Write32(0x48, 0x00010000);
        memory.Write32(0x4C, 0x01000100);
        CHECK(ValueIs(memory, R"({"count_slots": {"addr": "0x08000040", "slots": 4}})", 2));
    }

    SECTION("sums do not wrap around") {
        memory.Write32(0x10, 0xFFFFFFFF);
        const std::string max = R"({"read": "u32", "addr": "0x08000010"})";
        CHECK(ValueIs(memory, fmt::format(R"({{"sum": [{}, {}, -1]}})", max, max), 0x1FFFFFFFD));
        CHECK(ValueIs(memory, R"({"sum": ["0x7FFFFFFFFFFFFFFF", 1]})", 0x7FFFFFFFFFFFFFFF));
    }
}

TEST_CASE("Achievement conditions", "[core][achievements]") {
    const FakeMemory memory;
    const std::string yes = R"({"left": 1, "op": "==", "right": 1})";
    const std::string no = R"({"left": 1, "op": "!=", "right": 1})";
    const std::string unmapped =
        R"({"left": {"read": "u32", "addr": "0x080000FE"}, "op": ">=", "right": 0})";

    CHECK(Test(memory, R"({"left": 1, "op": "<", "right": 2})") == true);
    CHECK(Test(memory, R"({"left": 2, "op": "<", "right": 2})") == false);
    CHECK(Test(memory, R"({"left": 2, "op": "<=", "right": 2})") == true);
    CHECK(Test(memory, R"({"left": 2, "op": ">", "right": 2})") == false);
    CHECK(Test(memory, R"({"left": 2, "op": ">=", "right": 2})") == true);

    CHECK(Test(memory, fmt::format(R"({{"all": [{}, {}]}})", yes, no)) == false);
    CHECK(Test(memory, fmt::format(R"({{"any": [{}, {}]}})", no, yes)) == true);
    CHECK(Test(memory, fmt::format(R"({{"not": {}}})", no)) == true);

    CHECK(Test(memory, unmapped) == std::nullopt);
    CHECK(Test(memory, fmt::format(R"({{"not": {}}})", unmapped)) == std::nullopt);
    CHECK(Test(memory, fmt::format(R"({{"any": [{}, {}]}})", unmapped, yes)) == true);
    CHECK(Test(memory, fmt::format(R"({{"any": [{}, {}]}})", unmapped, no)) == std::nullopt);
    CHECK(Test(memory, fmt::format(R"({{"all": [{}, {}]}})", no, unmapped)) == false);
}

TEST_CASE("Invalid achievement files are rejected", "[core][achievements]") {
    const std::string valid = MakeAchievement(FirstByteSet);
    CHECK_NOTHROW(AchievementSet::Parse(MakeSet(valid)));

    const std::vector<std::string> invalid{
        "",
        "[]",
        "{}",
        MakeSet(""),
        MakeSet(valid + "," + valid),
        MakeSet(valid, R"("unknown": 1,)"),
        MakeSet(valid, R"("variants": [{"name": "1.1", "addr_shift": 16}],)"),
        MakeSet(MakeAchievement(FirstByteSet, R"("hold": 0,)")),
        MakeSet(MakeAchievement(R"({"all": []})")),
        MakeSet(MakeAchievement(R"({"left": 1, "op": "=", "right": 1})")),
        MakeSet(MakeAchievement(R"({"left": 1.5, "op": "==", "right": 1})")),
        MakeSet(MakeAchievement(R"({"left": "0xZZ", "op": "==", "right": 1})")),
        MakeSet(MakeAchievement(R"({"left": {"read": "u64", "addr": 0}, "op": "==", "right": 1})")),
        MakeSet(MakeAchievement(
            R"({"left": {"count_bits": {"addr": 0, "length": 2, "mask": "FF"}},
                "op": "==", "right": 1})")),
    };
    for (const auto& json : invalid) {
        INFO(json);
        CHECK_THROWS_AS(AchievementSet::Parse(json), std::runtime_error);
    }
}

TEST_CASE("Achievements unlock once and are remembered", "[core][achievements]") {
    const auto json = MakeSet(MakeAchievement(FirstByteSet));
    EngineFixture fixture{json};

    // The default hold is three checks in a row
    fixture.memory.bytes[0] = 1;
    fixture.Check(2);
    fixture.memory.bytes[0] = 0;
    fixture.Check();
    fixture.memory.bytes[0] = 1;
    fixture.Check(2);
    CHECK(fixture.unlocks.empty());
    CHECK_FALSE(fixture.engine->GetOverview().achievements[0].unlock_time);

    fixture.Check(5);
    CHECK(fixture.unlocks == std::vector<std::string>{"test"});
    CHECK(fixture.engine->GetOverview().achievements[0].unlock_time);

    fixture.Start(json);
    CHECK(fixture.engine->GetOverview().achievements[0].unlock_time);
    fixture.Check(5);
    CHECK(fixture.unlocks.size() == 1);
}

TEST_CASE("Completing an achievement set is reported once", "[core][achievements]") {
    const auto second_condition =
        R"({"left": {"read": "u8", "addr": "0x08000001"}, "op": "==", "right": 1})";
    const auto first = MakeAchievement(FirstByteSet, "", "first");
    const auto second = MakeAchievement(second_condition, "", "second");
    const auto both = MakeSet(first + "," + second);
    EngineFixture fixture{both};

    fixture.memory.bytes[0] = 1;
    fixture.Check(5);
    CHECK(fixture.unlocks.size() == 1);
    CHECK(fixture.completions.empty());

    SECTION("by unlocking the last achievement") {
        fixture.memory.bytes[1] = 1;
        fixture.Check(5);
        CHECK(fixture.completions == std::vector<u32>{10});
        CHECK(fixture.engine->GetOverview().completion_time);

        fixture.Start(both);
        fixture.Check(5);
        CHECK(fixture.completions.size() == 1);
        CHECK(fixture.engine->GetOverview().completion_time);
    }

    SECTION("by removing the locked achievements, until new ones are added") {
        fixture.Start(MakeSet(first));
        fixture.Check(5);
        CHECK(fixture.completions == std::vector<u32>{5});

        fixture.Start(both);
        CHECK_FALSE(fixture.engine->GetOverview().completion_time);
        fixture.memory.bytes[1] = 1;
        fixture.Check(5);
        CHECK(fixture.completions == std::vector<u32>{5, 10});
    }
}

TEST_CASE("Achievement patches", "[core][achievements]") {
    const auto json = MakeSet(
        MakeAchievement(FirstByteSet),
        R"("guard": {"left": {"read": "u8", "addr": "0x08000010"}, "op": "==", "right": 170},
           "variants": [{"name": "1.1", "addr_shift": "0x20"}],
           "patches": [{"id": "luck", "name": "More luck", "addr": "0x08000040",
                        "original": "0xE1500005", "value": "0xE15001A5"}],)");
    EngineFixture fixture{json};
    const auto status = [&] { return fixture.engine->GetOverview().patches[0].status; };
    fixture.memory.Write32(0x40, 0xE1500005);

    SECTION("wait for the guard, and can be turned off and on") {
        fixture.Check();
        CHECK(status() == PatchStatus::Waiting);
        CHECK(fixture.memory.Read32(0x40) == 0xE1500005);

        fixture.memory.bytes[0x10] = 170;
        fixture.Check();
        CHECK(status() == PatchStatus::On);
        CHECK(fixture.memory.Read32(0x40) == 0xE15001A5);

        fixture.engine->SetPatchEnabled("luck", false);
        fixture.Check();
        CHECK(status() == PatchStatus::Off);
        CHECK(fixture.memory.Read32(0x40) == 0xE1500005);

        fixture.Start(json);
        fixture.Check();
        CHECK(status() == PatchStatus::Off);
        fixture.engine->SetPatchEnabled("luck", true);
        fixture.Check();
        CHECK(fixture.memory.Read32(0x40) == 0xE15001A5);
    }

    SECTION("do not touch other instructions") {
        fixture.memory.bytes[0x10] = 170;
        fixture.memory.Write32(0x40, 0x12345678);
        fixture.Check();
        CHECK(status() == PatchStatus::Incompatible);
        CHECK(fixture.memory.Read32(0x40) == 0x12345678);
    }

    SECTION("do not apply to other versions of the game") {
        fixture.memory.bytes[0x30] = 170;
        fixture.Check();
        CHECK(status() == PatchStatus::Incompatible);
        CHECK(fixture.memory.Read32(0x40) == 0xE1500005);
    }
}

TEST_CASE("Achievements can be earned again after a reset", "[core][achievements]") {
    const auto json = MakeSet(MakeAchievement(FirstByteSet),
                              R"("save_loaded": {"left": {"read": "u8", "addr": "0x08000010"},
                                   "op": "!=", "right": 0},)");
    EngineFixture fixture{json};
    const auto info = [&] { return fixture.engine->GetOverview().achievements[0]; };
    const std::vector<std::string> ids{"test"};

    fixture.memory.bytes[0] = 1;
    fixture.memory.bytes[0x10] = 1;
    fixture.Check(5);
    REQUIRE(fixture.unlocks.size() == 1);
    REQUIRE(fixture.completions.size() == 1);

    fixture.engine->ResetAchievements(ids);
    CHECK_FALSE(info().unlock_time);
    CHECK(info().waiting_after_reset);
    CHECK_FALSE(fixture.engine->GetOverview().completion_time);

    // Not in the same save, also not after a restart
    fixture.Check(5);
    fixture.Start(json);
    fixture.Check(5);
    CHECK(fixture.unlocks.size() == 1);

    // Nor by going through the title screen, where the data is empty
    fixture.memory.bytes[0] = 0;
    fixture.memory.bytes[0x10] = 0;
    fixture.Check(5);
    fixture.memory.bytes[0] = 1;
    fixture.memory.bytes[0x10] = 1;
    fixture.Check(5);
    CHECK(fixture.unlocks.size() == 1);
    CHECK(info().waiting_after_reset);

    // Nor while a save is still being loaded
    fixture.memory.bytes[0x10] = 0;
    fixture.Check();
    fixture.memory.bytes[0] = 0;
    fixture.memory.bytes[0x10] = 1;
    fixture.Check(30);
    fixture.memory.bytes[0] = 1;
    fixture.Check(100);
    CHECK(fixture.unlocks.size() == 1);

    // A new save
    fixture.memory.bytes[0] = 0;
    fixture.Check(5);
    CHECK_FALSE(info().waiting_after_reset);
    fixture.memory.bytes[0] = 1;
    fixture.Check(5);
    CHECK(fixture.unlocks.size() == 2);
    CHECK(fixture.completions.size() == 2);
    CHECK(info().unlock_time);
}

TEST_CASE("Achievement tracking is reported once per game", "[core][achievements]") {
    const auto json = MakeSet(MakeAchievement(FirstByteSet),
                              R"("guard": {"left": {"read": "u8", "addr": "0x08000010"},
                                            "op": "==", "right": 170},)");
    EngineFixture fixture{json};
    fixture.Check(5);
    CHECK(fixture.tracking_count == 0);
    CHECK_FALSE(fixture.engine->GetOverview().is_tracking);

    fixture.memory.bytes[0x10] = 170;
    fixture.Check(5);
    CHECK(fixture.tracking_count == 1);
    CHECK(fixture.engine->GetOverview().is_tracking);

    // Not again after going back to the title screen
    fixture.memory.bytes[0x10] = 0;
    fixture.Check();
    CHECK_FALSE(fixture.engine->GetOverview().is_tracking);
    fixture.memory.bytes[0x10] = 170;
    fixture.Check();
    CHECK(fixture.tracking_count == 1);

    fixture.Start(json);
    fixture.Check();
    CHECK(fixture.tracking_count == 2);
}

TEST_CASE("Achievement progress is reported in steps", "[core][achievements]") {
    const auto make = [](const std::string& id, int target) {
        const std::string value = R"({"read": "u8", "addr": "0x08000000"})";
        return MakeAchievement(
            fmt::format(R"({{"left": {}, "op": ">=", "right": {}}})", value, target),
            fmt::format(R"("progress": {{"value": {}, "target": {}}},)", value, target), id);
    };
    EngineFixture fixture{MakeSet(make("ten", 10) + "," + make("hundred", 100))};
    auto& value = fixture.memory.bytes[0];
    using Ids = std::vector<std::string>;

    // What is already in the save is not new
    value = 3;
    fixture.Check(60);
    CHECK(fixture.progressed.empty());

    // Only the closest one, although both took a step
    value = 5;
    fixture.Check(5);
    CHECK(fixture.progressed == Ids{"ten"});

    // Going down and back up is not progress
    value = 2;
    fixture.Check(5);
    value = 5;
    fixture.Check(5);
    CHECK(fixture.progressed.size() == 1);

    // Reaching the target is an unlock, the other one takes its own step
    value = 10;
    fixture.Check(5);
    CHECK(fixture.progressed == Ids{"ten", "hundred"});
    CHECK(fixture.unlocks == Ids{"ten"});

    // Large targets are not reported for every single step
    value = 11;
    fixture.Check(5);
    CHECK(fixture.progressed.size() == 2);
    value = 15;
    fixture.Check(5);
    CHECK(fixture.progressed.size() == 3);
}

TEST_CASE("Achievement challenges are active until they end", "[core][achievements]") {
    EngineFixture fixture{MakeSet(MakeAchievement(
        FirstByteSet,
        R"("challenge": {"left": {"read": "u8", "addr": "0x08000001"}, "op": "==", "right": 1},)"))};
    const auto count = [&] { return fixture.engine->GetActiveChallenges().size(); };
    fixture.Check();
    CHECK(count() == 0);
    fixture.memory.bytes[1] = 1;
    fixture.Check();
    CHECK(count() == 1);
    fixture.memory.bytes[1] = 0;
    fixture.Check();
    CHECK(count() == 0);

    fixture.memory.bytes[1] = 1;
    fixture.memory.bytes[0] = 1;
    fixture.Check(5);
    CHECK(fixture.unlocks.size() == 1);
    CHECK(count() == 0);
}

TEST_CASE("Achievement subsets are completed on their own", "[core][achievements]") {
    const auto second_byte = R"({"left": {"read": "u8", "addr": "0x08000001"},
                                 "op": "==", "right": 1})";
    const std::string subsets = R"("subsets": [{"id": "bonus", "title": "Bonus"}],)";
    const auto json = MakeSet(MakeAchievement(FirstByteSet, "", "main") + "," +
                                  MakeAchievement(second_byte, R"("subset": "bonus",)", "extra"),
                              subsets);
    EngineFixture fixture{json};
    fixture.memory.bytes[1] = 1;
    fixture.Check(5);
    CHECK(fixture.completions.size() == 1);
    CHECK_FALSE(fixture.engine->GetOverview().completion_time);
    CHECK(fixture.engine->GetOverview().subsets[0].completion_time);

    fixture.memory.bytes[0] = 1;
    fixture.Check(5);
    CHECK(fixture.completions.size() == 2);

    // Both are remembered
    fixture.Start(json);
    fixture.Check(5);
    CHECK(fixture.completions.size() == 2);
    CHECK(fixture.engine->GetOverview().completion_time);

    const std::vector<std::string> ids{"extra"};
    fixture.engine->ResetAchievements(ids);
    CHECK(fixture.engine->GetOverview().completion_time);
    CHECK_FALSE(fixture.engine->GetOverview().subsets[0].completion_time);

    CHECK_THROWS(AchievementSet::Parse(
        MakeSet(MakeAchievement(FirstByteSet, R"("subset": "unknown",)"), subsets)));
}

TEST_CASE("Damaged achievement progress is kept as a backup", "[core][achievements]") {
    const auto json = MakeSet(MakeAchievement(FirstByteSet));
    EngineFixture fixture{json};
    const auto path = FileUtil::GetUserPath(FileUtil::UserPath::AchievementsDir) +
                      fmt::format("progress/{:016X}.json", TitleId);
    REQUIRE(FileUtil::CreateFullPath(path));
    FileUtil::WriteStringToFile(false, path, "{\"version\": 1, \"unl");

    fixture.Start(json);
    CHECK(fixture.engine->GetOverview().achievements.size() == 1);
    CHECK(FileUtil::Exists(path + ".bak"));
}

TEST_CASE("Achievement guard and variants", "[core][achievements]") {
    const std::string guard = R"("guard": {"left": {"read": "u8", "addr": "0x08000010"},
                                           "op": "==", "right": 170},
                                 "variants": [{"name": "1.1", "addr_shift": "0x20"}],)";
    EngineFixture fixture{MakeSet(MakeAchievement(FirstByteSet), guard)};

    fixture.memory.bytes[0] = 1;
    fixture.Check(5);
    CHECK(fixture.unlocks.empty());

    // The condition is also shifted, so the byte at the original address does not count
    fixture.memory.bytes[0x30] = 170;
    fixture.Check(5);
    CHECK(fixture.unlocks.empty());

    fixture.memory.bytes[0x20] = 1;
    fixture.Check(5);
    CHECK(fixture.unlocks.size() == 1);
}

TEST_CASE("Achievement previous values and progress", "[core][achievements]") {
    const std::string value = R"({"read": "u8", "addr": "0x08000000"})";
    const auto condition =
        fmt::format(R"({{"left": {}, "op": ">", "right": {{"prev": {}}}}})", value, value);
    const auto extra =
        fmt::format(R"("hold": 1, "progress": {{"value": {}, "target": 9}},)", value);
    EngineFixture fixture{MakeSet(MakeAchievement(condition, extra))};

    // There is no previous value in the first check
    fixture.memory.bytes[0] = 7;
    fixture.Check(3);
    CHECK(fixture.unlocks.empty());
    CHECK(fixture.engine->GetOverview().achievements[0].progress == 7);
    CHECK(fixture.engine->GetOverview().achievements[0].progress_target == 9);

    fixture.memory.bytes[0] = 8;
    fixture.Check();
    CHECK(fixture.unlocks.size() == 1);
}

TEST_CASE("Achievement files for the wrong game are not used", "[core][achievements]") {
    EngineFixture fixture{MakeSet(MakeAchievement(FirstByteSet))};
    fixture.engine->Load(TitleId + 1);
    CHECK(fixture.engine->GetOverview().achievements.empty());
    CHECK_FALSE(fixture.engine->GetOverview().error.empty());
}

TEST_CASE("Built-in achievement files are valid", "[core][achievements]") {
    int count = 0;
    for (const auto& entry : std::filesystem::directory_iterator{ACHIEVEMENTS_SOURCE_DIR}) {
        if (entry.path().extension() != ".json") {
            continue;
        }
        INFO(entry.path().string());
        std::string text;
        FileUtil::ReadFileToString(false, entry.path().string(), text);
        AchievementSet set;
        REQUIRE_NOTHROW(set = AchievementSet::Parse(text));
        const auto name = entry.path().stem().string();
        CHECK(std::ranges::any_of(set.title_ids,
                                  [&](u64 id) { return fmt::format("{:016X}", id) == name; }));
        ++count;
    }
    CHECK(count > 0);
}
