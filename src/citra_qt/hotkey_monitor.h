// Copyright 2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <map>
#include <memory>
#include <QString>
#include "core/frontend/input.h"

class QTimer;
struct Hotkey;

class ControllerHotkeyMonitor {
public:
    explicit ControllerHotkeyMonitor();
    ~ControllerHotkeyMonitor();
    void addButton(const QString& name, Hotkey* hk);
    void start(const int msec);

    /// Removes all buttons. Hotkeys that are being held are released.
    void clear();

    /**
     * Sets the button that has to be held for hotkeys of a single button to work.
     */
    void setHotkeyButton(std::unique_ptr<Input::ButtonDevice> device);

private:
    struct ButtonState {
        Hotkey* hk = nullptr;
        /// The hotkey is being used
        bool is_active = false;
        bool was_pressed = false;
        /// Was already pressed for something else, so it does not count until it is released
        bool is_ignored = false;
    };

    void checkAllButtons();
    static void trigger(Hotkey& hk);

    std::map<QString, ButtonState> m_buttons;
    std::unique_ptr<Input::ButtonDevice> m_hotkey_button;
    bool m_was_held = false;
    QTimer* m_timer;
};
