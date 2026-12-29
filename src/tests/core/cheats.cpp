// Copyright 2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <filesystem>
#include <memory>
#include <span>
#include <string>
#include <vector>
#include <catch2/catch_test_macros.hpp>
#include "common/file_util.h"
#include "core/cheats/cheat_base.h"
#include "core/cheats/cheats.h"
#include "core/cheats/gateway_cheat.h"
#include "core/core.h"

using Cheats::GatewayCheat;
using CheatList = std::vector<std::shared_ptr<Cheats::CheatBase>>;

namespace {

constexpr u64 Game = 0x0004000000055D00;

/// Lets the cheats be stored in a directory that is only used by the test.
class CheatsDirectory {
public:
    CheatsDirectory() {
        std::filesystem::remove_all(path);
        std::filesystem::create_directories(path);
        FileUtil::UpdateUserPath(FileUtil::UserPath::CheatsDir, path.string());
    }

    ~CheatsDirectory() {
        FileUtil::UpdateUserPath(FileUtil::UserPath::CheatsDir, original_path);
        std::error_code error;
        std::filesystem::remove_all(path, error);
    }

    std::string Write(const std::string& name, const std::string& text) const {
        const std::u8string name_utf8(name.begin(), name.end());
        const std::u8string file = (path / name_utf8).u8string();
        const std::string file_path(file.begin(), file.end());
        REQUIRE(FileUtil::WriteStringToFile(false, file_path, text) == text.size());
        return file_path;
    }

private:
    std::filesystem::path path = std::filesystem::temp_directory_path() / "azahar_cheats_test";
    std::string original_path = FileUtil::GetUserPath(FileUtil::UserPath::CheatsDir);
};

std::vector<std::string> GetNames(std::span<const std::shared_ptr<Cheats::CheatBase>> cheats) {
    std::vector<std::string> names;
    for (const auto& cheat : cheats) {
        names.push_back(cheat->GetName());
    }
    return names;
}

} // namespace

TEST_CASE("Cheat files that the user chooses are read", "[core][cheats]") {
    const CheatsDirectory directory;
    using Names = std::vector<std::string>;

    SECTION("Windows line ends, a mark at the start and a special file name") {
        const auto cheats = GatewayCheat::ImportFile(
            directory.Write("Pokémon ポケモン.txt", "\xEF\xBB\xBF[Coins]\r\n00200000 00000001\r\n"
                                                    "\r\n[Moon Jump]\r\n*citra_enabled\r\n"
                                                    "00200000 00000002\r\n"));
        REQUIRE(GetNames(cheats) == Names{"Coins", "Moon Jump"});
        REQUIRE(cheats[0]->GetCode() == "00200000 00000001\n");
        REQUIRE(!cheats[0]->IsEnabled());
        REQUIRE(cheats[1]->IsEnabled());
    }

    SECTION("Entries without code are left out") {
        const auto cheats = GatewayCheat::ImportFile(directory.Write(
            "a.txt", "[Section]\n*citra_enabled\n[Text]\nThis is not code\n[Coins]\n"
                     "00200000 00000001\n"));
        REQUIRE(GetNames(cheats) == Names{"Coins"});
        REQUIRE(!cheats[0]->IsEnabled());
    }

    SECTION("Other files have no cheats") {
        REQUIRE(GatewayCheat::ImportFile(directory.Write("a.txt", "Hello\nWorld\n")).empty());
        REQUIRE(GatewayCheat::ImportFile(directory.Write("b.txt", "")).empty());
        REQUIRE(GatewayCheat::ImportFile("/does/not/exist.txt").empty());
    }

    SECTION("Cheats that were hidden in the file are shown") {
        const auto cheats = GatewayCheat::ImportFile(
            directory.Write("a.txt", "[Coins]\n*citra_hidden\n00200000 00000001\n"));
        REQUIRE(cheats.size() == 1);
        REQUIRE(!cheats[0]->IsHidden());
    }
}

TEST_CASE("Cheats are added, replaced and hidden", "[core][cheats]") {
    const CheatsDirectory directory;
    auto& system = Core::System::GetInstance();
    using Names = std::vector<std::string>;
    const auto make = [](const std::string& name, const std::string& code) {
        return std::make_shared<GatewayCheat>(name, code, "Notes");
    };

    Cheats::CheatEngine engine{system};
    const CheatList first{make("A", "00200000 00000001"), make("B", "00200000 00000002")};
    REQUIRE(engine.AddNewCheats(first) == 2);
    // The same name with other code is another cheat
    REQUIRE(engine.AddNewCheats({make("B", "00200000 00000002"), make("B", "00200000 00000003"),
                                 make("C", "00200000 00000004")}) == 2);
    REQUIRE(GetNames(engine.GetCheats()) == Names{"A", "B", "B", "C"});

    engine.GetCheats()[0]->SetHidden(true);
    engine.GetCheats()[0]->SetEnabled(true);
    engine.GetCheats()[3]->SetHidden(true);
    engine.SaveCheatFile(Game);

    Cheats::CheatEngine other{system};
    other.LoadCheatFile(Game);
    const auto cheats = other.GetCheats();
    REQUIRE(GetNames(cheats) == Names{"A", "B", "B", "C"});
    REQUIRE(cheats[0]->IsHidden());
    REQUIRE(cheats[0]->IsEnabled());
    REQUIRE(cheats[0]->GetComments() == engine.GetCheats()[0]->GetComments() + "\n");
    REQUIRE(!cheats[1]->IsHidden());
    REQUIRE(!cheats[1]->IsEnabled());
    REQUIRE(cheats[3]->IsHidden());
    REQUIRE(!cheats[3]->IsEnabled());

    other.SetCheats({make("D", "00200000 00000005")});
    REQUIRE(GetNames(other.GetCheats()) == Names{"D"});
}
