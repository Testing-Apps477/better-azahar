// Copyright 2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <chrono>
#include <memory>
#include <mutex>
#include <string>
#include <vector>
#include "common/common_types.h"
#include "core/frontend/input.h"

namespace Settings {
struct InputProfile;
}

namespace Input {

/**
 * Keeps buttons that are used for a hotkey from the emulated console. Only these are affected, so
 * that the game can still be played while a hotkey is held.
 *
 * - In a combination of two buttons, the console doesn't see the second one, nor the first one from
 *   then on. Until then, it is a normal button.
 * - The console never sees the hotkey button, as it does nothing without another one. If it is only
 *   pressed shortly, the console gets a press afterwards.
 *
 * This looks at the buttons whenever the console does, as it could otherwise see them first.
 */
class HotkeyFilter {
public:
    using Clock = std::chrono::steady_clock;

    /// What the console should see. The bits are those of Settings::NativeButton and NativeAnalog.
    struct Result {
        u32 blocked_buttons = 0;
        u32 pressed_buttons = 0;
        u32 blocked_analogs = 0;

        bool Button(int id, bool is_pressed) const {
            return (is_pressed && !(blocked_buttons >> id & 1)) || (pressed_buttons >> id & 1);
        }
        bool IsAnalogBlocked(int id) const {
            return blocked_analogs >> id & 1;
        }
    };

    /// Loads the hotkeys of the profile, and what their buttons are for the console.
    void Load(const Settings::InputProfile& profile);

    /// Has to be called after the devices of the console were read, not before.
    Result Update(Clock::time_point now = Clock::now());

private:
    struct Button {
        std::string id;
        std::unique_ptr<ButtonDevice> device;
        /// What it is mapped to
        u32 buttons = 0;
        u32 analogs = 0;
        /// The buttons that are a hotkey together with this one
        std::vector<std::size_t> partners;

        bool is_pressed = false;
        bool is_blocked = false;
        Clock::time_point changed{};
    };

    std::size_t AddButton(const Settings::InputProfile& profile, const std::string& serialized);

    std::mutex mutex;
    std::vector<Button> buttons;
    bool has_hotkey_button = false;
    /// The hotkey button, which is the first one, was used for a hotkey since it was pressed.
    bool was_used = false;
    Clock::time_point tap_end{};
};

/// The one that the emulated console uses.
HotkeyFilter& GetHotkeyFilter();

} // namespace Input
