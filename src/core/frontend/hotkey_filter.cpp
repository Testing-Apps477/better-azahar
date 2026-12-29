// Copyright 2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <utility>
#include "common/param_package.h"
#include "common/settings.h"
#include "core/frontend/hotkey_filter.h"

namespace Input {

using namespace std::chrono_literals;

/// The hotkey button counts as a normal press if it is released before this
constexpr auto MaxTapTime = 400ms;
/// How long the console sees that press, which is a few frames
constexpr auto TapTime = 100ms;
/// The console may have read a button just before it was released
constexpr auto ReleaseTime = 20ms;

/// Which button it is, without what can differ for the same one, such as its name.
static std::string GetId(const Common::ParamPackage& params) {
    if (!params.Has("engine")) {
        return {};
    }
    std::string id;
    for (const char* key : {"engine", "guid", "code", "button", "hat", "axis", "direction"}) {
        id += params.Get(key, "") + '/';
    }
    return id;
}

static bool UsesButton(const Common::ParamPackage& analog, const Common::ParamPackage& button) {
    if (analog.Get("engine", "") == "analog_from_button") {
        const std::string id = GetId(button);
        return std::ranges::any_of(
            std::initializer_list<const char*>{"up", "down", "left", "right", "up_left", "up_right",
                                               "down_left", "down_right"},
            [&](const char* direction) {
                return GetId(Common::ParamPackage{analog.Get(direction, "")}) == id;
            });
    }
    const std::string axis = button.Get("axis", "");
    return !axis.empty() && analog.Get("engine", "") == button.Get("engine", "") &&
           analog.Get("guid", "") == button.Get("guid", "") &&
           (analog.Get("axis_x", "") == axis || analog.Get("axis_y", "") == axis);
}

std::size_t HotkeyFilter::AddButton(const Settings::InputProfile& profile,
                                    const std::string& serialized) {
    const Common::ParamPackage params{serialized};
    const std::string id = GetId(params);
    const auto it = std::ranges::find(buttons, id, &Button::id);
    if (it != buttons.end()) {
        return it - buttons.begin();
    }

    Button button{.id = id, .device = CreateDevice<ButtonDevice>(serialized)};
    for (std::size_t i = 0; i < profile.buttons.size(); ++i) {
        if (GetId(Common::ParamPackage{profile.buttons[i]}) == id) {
            button.buttons |= 1U << i;
        }
    }
    for (std::size_t i = 0; i < profile.analogs.size(); ++i) {
        if (UsesButton(Common::ParamPackage{profile.analogs[i]}, params)) {
            button.analogs |= 1U << i;
        }
    }
    // One that is already pressed is not the second button of anything
    button.is_pressed = button.device->GetStatus();
    buttons.push_back(std::move(button));
    return buttons.size() - 1;
}

void HotkeyFilter::Load(const Settings::InputProfile& profile) {
    std::scoped_lock lock{mutex};
    buttons.clear();
    was_used = false;
    tap_end = {};

    has_hotkey_button = Common::ParamPackage{profile.hotkey_button}.Has("engine");
    if (has_hotkey_button) {
        AddButton(profile, profile.hotkey_button);
    }
    for (const auto& [name, hotkey] : profile.hotkeys) {
        const std::size_t separator = hotkey.find("||");
        std::size_t first = 0;
        std::size_t second = 0;
        if (separator != std::string::npos) {
            first = AddButton(profile, hotkey.substr(0, separator));
            second = AddButton(profile, hotkey.substr(separator + 2));
        } else if (has_hotkey_button && !hotkey.empty()) {
            second = AddButton(profile, hotkey);
        }
        if (first != second) {
            buttons[first].partners.push_back(second);
            buttons[second].partners.push_back(first);
        }
    }
}

HotkeyFilter::Result HotkeyFilter::Update(Clock::time_point now) {
    std::scoped_lock lock{mutex};
    std::vector<bool> was_pressed(buttons.size());
    for (std::size_t i = 0; i < buttons.size(); ++i) {
        auto& button = buttons[i];
        was_pressed[i] = button.is_pressed;
        button.is_pressed = button.device->GetStatus();
        if (button.is_pressed != was_pressed[i]) {
            const auto held_time = now - std::exchange(button.changed, now);
            if (button.is_pressed) {
                button.is_blocked = false;
            }
            if (has_hotkey_button && i == 0) {
                if (button.is_pressed) {
                    was_used = false;
                    tap_end = {};
                } else if (!was_used && held_time <= MaxTapTime) {
                    tap_end = now + TapTime;
                }
            }
        }
    }
    for (std::size_t i = 0; i < buttons.size(); ++i) {
        if (!buttons[i].is_pressed || was_pressed[i]) {
            continue;
        }
        for (const std::size_t partner : buttons[i].partners) {
            // Pressing the hotkey button while playing doesn't take away what is already pressed
            const bool is_late = has_hotkey_button && i == 0 && was_pressed[partner];
            if (buttons[partner].is_pressed && !is_late) {
                buttons[i].is_blocked = true;
                buttons[partner].is_blocked = true;
                was_used |= i == 0 || partner == 0;
            }
        }
    }

    Result result;
    for (std::size_t i = 0; i < buttons.size(); ++i) {
        const auto& button = buttons[i];
        const bool is_hotkey_button = has_hotkey_button && i == 0;
        if (is_hotkey_button && now < tap_end) {
            result.pressed_buttons |= button.buttons;
        }
        if (is_hotkey_button ||
            (button.is_blocked && (button.is_pressed || now - button.changed < ReleaseTime))) {
            result.blocked_buttons |= button.buttons;
            result.blocked_analogs |= button.analogs;
        }
    }
    return result;
}

HotkeyFilter& GetHotkeyFilter() {
    static HotkeyFilter filter;
    return filter;
}

} // namespace Input
