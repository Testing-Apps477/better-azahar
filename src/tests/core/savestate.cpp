// Copyright 2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <cstring>
#include <filesystem>
#include <string>
#include <vector>
#include <catch2/catch_test_macros.hpp>
#include <fmt/format.h>
#include "common/common_types.h"
#include "common/file_util.h"
#include "core/savestate.h"

namespace {

constexpr u64 Game = 0x0004000000055D00;
constexpr u64 OtherGame = 0x0004000000030700;
constexpr u64 Movie = 0x1234;

/// Lets the savestates be stored in a directory that is only used by the test.
class StatesDirectory {
public:
    StatesDirectory() {
        std::filesystem::remove_all(path);
        std::filesystem::create_directories(path);
        FileUtil::UpdateUserPath(FileUtil::UserPath::StatesDir, path.string());
    }

    ~StatesDirectory() {
        FileUtil::UpdateUserPath(FileUtil::UserPath::StatesDir, original_path);
        std::filesystem::remove_all(path);
    }

    void Write(const std::string& name, const std::vector<u8>& data) const {
        FileUtil::IOFile file((path / name).string(), "wb");
        REQUIRE(file.WriteBytes(data.data(), data.size()) == data.size());
    }

    /// Only the header is needed to list a savestate.
    void WriteState(const std::string& name, u64 program_id, u64 time,
                    const std::string& build_name = "abcdef0",
                    const std::string& build_version = "") const {
        std::vector<u8> data(256);
        std::memcpy(data.data(), "CST\x1B", 4);
        std::memcpy(data.data() + 4, &program_id, sizeof(program_id));
        std::memcpy(data.data() + 32, &time, sizeof(time));
        std::memcpy(data.data() + 40, build_name.data(), build_name.size());
        std::memcpy(data.data() + 64, build_version.data(), build_version.size());
        Write(name, data);
    }

    bool Has(const std::string& name) const {
        return std::filesystem::exists(path / name);
    }

private:
    std::filesystem::path path = std::filesystem::temp_directory_path() / "azahar_states_test";
    std::string original_path = FileUtil::GetUserPath(FileUtil::UserPath::StatesDir);
};

std::string StateName(u64 program_id, u32 slot) {
    return fmt::format("{:016X}.{:02d}.cst", program_id, slot);
}

std::string PictureName(u64 program_id, u32 slot) {
    return fmt::format("{:016X}.{:02d}.png", program_id, slot);
}

std::string MovieStateName(u64 program_id, u64 movie_id, u32 slot) {
    return fmt::format("{:016X}.movie{:016X}.{:02d}.cst", program_id, movie_id, slot);
}

std::vector<u32> GetSlots(const std::vector<Core::SaveStateInfo>& savestates) {
    std::vector<u32> slots;
    for (const auto& savestate : savestates) {
        slots.push_back(savestate.slot);
    }
    return slots;
}

} // namespace

TEST_CASE("Savestates are listed up to the last slot", "[core][savestate]") {
    const StatesDirectory directory;
    for (const u32 slot : {0u, 3u, 10u, 11u, 100u, 999u, 1000u}) {
        directory.WriteState(StateName(Game, slot), Game, 100);
    }
    directory.WriteState(StateName(OtherGame, 5), OtherGame, 100);
    directory.WriteState(MovieStateName(Game, Movie, 7), Game, 100);
    // Files that no slot belongs to
    directory.WriteState(fmt::format("{:016X}.1.cst", Game), Game, 100);
    directory.WriteState(fmt::format("{:016X}.copy.cst", Game), Game, 100);
    directory.Write(StateName(Game, 20), {1, 2, 3});
    directory.WriteState(StateName(Game, 21), OtherGame, 100);
    directory.Write(PictureName(Game, 22), {1, 2, 3});

    REQUIRE(GetSlots(Core::ListSaveStates(Game, 0)) == std::vector<u32>{0, 3, 10});
    REQUIRE(GetSlots(Core::ListSaveStates(Game, 0, Core::MaxSaveStateSlot)) ==
            std::vector<u32>{0, 3, 10, 11, 100, 999});
    REQUIRE(GetSlots(Core::ListSaveStates(Game, Movie, Core::MaxSaveStateSlot)) ==
            std::vector<u32>{7});
    REQUIRE(GetSlots(Core::ListSaveStates(OtherGame, 0)) == std::vector<u32>{5});
    REQUIRE(Core::GetSaveStateInfo(Game, 0, 999).slot == 999);
}

TEST_CASE("The latest savestate is found", "[core][savestate]") {
    const StatesDirectory directory;
    const auto get_latest = [] {
        return Core::GetLatestSaveStateSlot(Core::ListSaveStates(Game, 0, Core::MaxSaveStateSlot));
    };

    REQUIRE(get_latest() == 1);
    // The quicksave can not be selected
    directory.WriteState(StateName(Game, 0), Game, 900);
    REQUIRE(get_latest() == 1);
    directory.WriteState(StateName(Game, 5), Game, 300);
    directory.WriteState(StateName(Game, 9), Game, 200);
    REQUIRE(get_latest() == 5);
    directory.WriteState(StateName(Game, 412), Game, 400);
    REQUIRE(get_latest() == 412);
    directory.WriteState(StateName(Game, 2), Game, 500);
    REQUIRE(get_latest() == 2);
}

TEST_CASE("Going through the savestate slots starts over at the ends", "[core][savestate]") {
    const StatesDirectory directory;
    const auto get_previous = [](u32 slot) {
        return Core::GetPreviousSaveStateSlot(
            slot, Core::ListSaveStates(Game, 0, Core::MaxSaveStateSlot));
    };

    REQUIRE(Core::GetNextSaveStateSlot(1) == 2);
    REQUIRE(Core::GetNextSaveStateSlot(998) == 999);
    REQUIRE(Core::GetNextSaveStateSlot(999) == 1);

    REQUIRE(get_previous(999) == 998);
    REQUIRE(get_previous(2) == 1);
    REQUIRE(get_previous(1) == 999);
    directory.WriteState(StateName(Game, 1), Game, 100);
    REQUIRE(get_previous(1) == 999);
    directory.WriteState(StateName(Game, 12), Game, 100);
    REQUIRE(get_previous(1) == 12);
}

TEST_CASE("Only the savestates of one game are emptied", "[core][savestate]") {
    const StatesDirectory directory;
    REQUIRE(Core::GetSaveStateUsage(Game).size == 0);

    directory.WriteState(StateName(Game, 0), Game, 100);
    directory.WriteState(StateName(Game, 150), Game, 100);
    directory.WriteState(MovieStateName(Game, Movie, 7), Game, 100);
    directory.Write(PictureName(Game, 150), std::vector<u8>(1000));
    directory.Write(fmt::format("{:016X}.txt", Game), {1});
    directory.WriteState(StateName(OtherGame, 1), OtherGame, 100);
    directory.Write(PictureName(OtherGame, 1), {1});

    const auto usage = Core::GetSaveStateUsage(Game);
    REQUIRE(usage.count == 3);
    REQUIRE(usage.size == 3 * 256 + 1000);

    REQUIRE(Core::DeleteSaveStates(Game));
    REQUIRE(Core::GetSaveStateUsage(Game).count == 0);
    REQUIRE(Core::GetSaveStateUsage(Game).size == 0);
    REQUIRE(!directory.Has(PictureName(Game, 150)));
    REQUIRE(directory.Has(fmt::format("{:016X}.txt", Game)));
    REQUIRE(directory.Has(StateName(OtherGame, 1)));
    REQUIRE(directory.Has(PictureName(OtherGame, 1)));
}

TEST_CASE("Savestates of another version are recognized", "[core][savestate]") {
    using Status = Core::SaveStateInfo::ValidationStatus;
    const StatesDirectory directory;
    const auto get_status = [&](const std::string& build_name, const std::string& build_version) {
        directory.WriteState(StateName(Game, 1), Game, 100, build_name, build_version);
        return Core::GetSaveStateInfo(Game, 0, 1).status;
    };

    REQUIRE(get_status("1.0.99", "0.1") == Status::BuildMismatch);
    REQUIRE(get_status("Azahar 2120", "") == Status::BuildMismatch);
}
