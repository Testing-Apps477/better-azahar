// Copyright 2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <map>
#include <memory>
#include <string>
#include <catch2/catch_test_macros.hpp>
#include "common/param_package.h"
#include "common/settings.h"
#include "core/frontend/hotkey_filter.h"

using namespace std::chrono_literals;
using namespace Settings;

namespace {

std::map<int, bool> pressed;

class FakeButton final : public Input::ButtonDevice {
public:
    explicit FakeButton(int id_) : id{id_} {}
    bool GetStatus() const override {
        return pressed[id];
    }

private:
    int id;
};

class FakeFactory final : public Input::Factory<Input::ButtonDevice> {
public:
    std::unique_ptr<Input::ButtonDevice> Create(const Common::ParamPackage& params) override {
        return std::make_unique<FakeButton>(params.Get("button", 0));
    }
};

enum { BackButton, YButton, RightButton, StickButton, AButton };

std::string Param(int button, const std::string& name = "") {
    return Common::ParamPackage{
        {"engine", "fake"}, {"button", std::to_string(button)}, {"name", name}}
        .Serialize();
}

struct Fixture {
    Fixture() {
        pressed.clear();
        Input::RegisterFactory<Input::ButtonDevice>("fake", std::make_shared<FakeFactory>());
        profile.buttons[NativeButton::Select] = Param(BackButton);
        profile.buttons[NativeButton::X] = Param(YButton);
        profile.buttons[NativeButton::Right] = Param(RightButton);
        profile.buttons[NativeButton::A] = Param(AButton);
        profile.analogs[NativeAnalog::CirclePad] = Common::ParamPackage{
            {"engine", "analog_from_button"},
            {"right", Param(RightButton)}}.Serialize();
    }
    ~Fixture() {
        Input::UnregisterFactory<Input::ButtonDevice>("fake");
    }

    Input::HotkeyFilter::Result After(std::chrono::milliseconds time) {
        now += time;
        return filter.Update(now);
    }
    static bool Sees(const Input::HotkeyFilter::Result& result, int console_button, int button) {
        return result.Button(console_button, pressed[button]);
    }

    InputProfile profile{};
    Input::HotkeyFilter filter;
    Input::HotkeyFilter::Clock::time_point now{1h};
};

} // namespace

TEST_CASE("HotkeyFilter hides combinations of two buttons", "[core]") {
    Fixture f;
    // The names can be different for the same button
    f.profile.hotkeys["Next Save State"] =
        Param(StickButton, "L3") + "||" + Param(RightButton, "D-Pad Right");
    f.filter.Load(f.profile);

    // On its own, it is a normal button
    pressed[RightButton] = true;
    auto result = f.After(5ms);
    REQUIRE(f.Sees(result, NativeButton::Right, RightButton));
    REQUIRE(!result.IsAnalogBlocked(NativeAnalog::CirclePad));
    pressed[RightButton] = false;
    f.After(5ms);

    pressed[StickButton] = true;
    f.After(5ms);
    pressed[RightButton] = true;
    pressed[AButton] = true;
    result = f.After(5ms);
    REQUIRE(!f.Sees(result, NativeButton::Right, RightButton));
    REQUIRE(result.IsAnalogBlocked(NativeAnalog::CirclePad));
    // The rest of the controller still works
    REQUIRE(f.Sees(result, NativeButton::A, AButton));

    // Also if the first button is released before
    pressed[StickButton] = false;
    result = f.After(500ms);
    REQUIRE(!f.Sees(result, NativeButton::Right, RightButton));

    // The console may have read it just before it was released
    pressed[RightButton] = false;
    REQUIRE(!f.After(5ms).Button(NativeButton::Right, true));
    f.After(50ms);
    pressed[RightButton] = true;
    REQUIRE(f.Sees(f.After(5ms), NativeButton::Right, RightButton));
}

TEST_CASE("HotkeyFilter hides both buttons if they are pressed at once", "[core]") {
    Fixture f;
    f.profile.hotkeys["Next Save State"] = Param(AButton) + "||" + Param(RightButton);
    f.filter.Load(f.profile);
    pressed[AButton] = pressed[RightButton] = true;
    const auto result = f.After(5ms);
    REQUIRE(!f.Sees(result, NativeButton::A, AButton));
    REQUIRE(!f.Sees(result, NativeButton::Right, RightButton));
}

TEST_CASE("HotkeyFilter hides the hotkey button", "[core]") {
    Fixture f;
    f.profile.hotkey_button = Param(BackButton);
    f.profile.hotkeys["Open Quick Menu"] = Param(YButton);
    f.filter.Load(f.profile);

    SECTION("while a hotkey is used") {
        pressed[BackButton] = true;
        REQUIRE(!f.Sees(f.After(5ms), NativeButton::Select, BackButton));
        pressed[YButton] = true;
        const auto result = f.After(5ms);
        REQUIRE(!f.Sees(result, NativeButton::Select, BackButton));
        REQUIRE(!f.Sees(result, NativeButton::X, YButton));
        pressed[YButton] = pressed[BackButton] = false;
        REQUIRE(!f.Sees(f.After(5ms), NativeButton::Select, BackButton));
    }
    SECTION("but passes on a short press") {
        pressed[BackButton] = true;
        f.After(5ms);
        pressed[BackButton] = false;
        REQUIRE(f.Sees(f.After(50ms), NativeButton::Select, BackButton));
        REQUIRE(!f.Sees(f.After(200ms), NativeButton::Select, BackButton));
    }
    SECTION("and leaves what was pressed before") {
        pressed[YButton] = true;
        f.After(5ms);
        pressed[BackButton] = true;
        REQUIRE(f.Sees(f.After(5ms), NativeButton::X, YButton));
    }
}
