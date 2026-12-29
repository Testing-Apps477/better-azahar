// Copyright 2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <utility>
#include <vector>
#include <QApplication>
#include <QShortcut>
#include <QTimer>
#include <QWidget>
#include "core/frontend/input.h"
#include "hotkey_monitor.h"
#include "hotkeys.h"

/// The console still gets a short press of the hotkey button, so that it can be used in games
constexpr int BlockDelayMs = 80;

ControllerHotkeyMonitor::ControllerHotkeyMonitor() {
    m_timer = new QTimer();
    QObject::connect(m_timer, &QTimer::timeout, [this]() { checkAllButtons(); });
}

void ControllerHotkeyMonitor::start(const int msec) {
    m_timer->start(msec);
}

ControllerHotkeyMonitor::~ControllerHotkeyMonitor() {
    delete m_timer;
}

void ControllerHotkeyMonitor::addButton(const QString& name, Hotkey* hk) {
    m_buttons[name] = {.hk = hk};
}

void ControllerHotkeyMonitor::clear() {
    for (const auto& [name, state] : std::exchange(m_buttons, {})) {
        if (state.is_active && state.hk->hold_callback) {
            state.hk->hold_callback(false);
        }
    }
    setHotkeyButton(nullptr);
}

void ControllerHotkeyMonitor::setHotkeyButton(std::unique_ptr<Input::ButtonDevice> device) {
    m_hotkey_button = std::move(device);
    m_was_held = false;
    Input::is_console_input_blocked = false;
}

void ControllerHotkeyMonitor::checkAllButtons() {
    // Buttons that are pressed in a dialog, such as when they are being mapped, are not hotkeys
    const bool is_dialog_open = QApplication::activeModalWidget() != nullptr;
    const bool needs_hold = m_hotkey_button != nullptr;
    const bool is_held = needs_hold && !is_dialog_open && m_hotkey_button->GetStatus();
    const bool just_held = is_held && !m_was_held;
    m_was_held = is_held;

    bool any_pressed = false;
    std::vector<Hotkey*> pressed;
    std::vector<Hotkey*> released;
    for (auto& [name, state] : m_buttons) {
        const bool is_combination = state.hk->button_device2 != nullptr;
        const bool is_pressed = state.hk->button_device->GetStatus() &&
                                (!is_combination || state.hk->button_device2->GetStatus());
        const bool uses_hold = needs_hold && !is_combination;
        if (is_dialog_open || (uses_hold && just_held)) {
            state.is_ignored = is_pressed;
        } else {
            state.is_ignored &= is_pressed;
        }

        const bool counts = is_pressed && !state.is_ignored;
        any_pressed |= counts && uses_hold;
        const bool is_active = counts && (is_held || !uses_hold);
        const bool was_active = std::exchange(state.is_active, is_active);
        if (is_active && !was_active) {
            pressed.push_back(state.hk);
        } else if (!is_active && was_active) {
            released.push_back(state.hk);
        }
    }
    blockConsole(is_held, just_held, any_pressed);

    // Last, as these can open a dialog or load other hotkeys. The registry never deletes a hotkey.
    for (Hotkey* hk : released) {
        if (hk->hold_callback) {
            hk->hold_callback(false);
        }
    }
    for (Hotkey* hk : pressed) {
        trigger(*hk);
    }
}

void ControllerHotkeyMonitor::blockConsole(bool is_held, bool just_held, bool any_pressed) {
    if (just_held) {
        m_held_time.start();
    }
    if (is_held) {
        Input::is_console_input_blocked = any_pressed || m_held_time.elapsed() >= BlockDelayMs;
    } else {
        // If the hotkey button is released first, this waits for the other one
        Input::is_console_input_blocked = Input::is_console_input_blocked && any_pressed;
    }
}

void ControllerHotkeyMonitor::trigger(Hotkey& hk) {
    if (hk.action) {
        hk.action->trigger();
    }
    if (hk.hold_callback) {
        hk.hold_callback(true);
        return;
    }
    for (auto const& [hotkey_name, hotkey_shortcut] : hk.shortcuts) {
        if (hotkey_shortcut && hotkey_shortcut->isEnabled()) {
            QWidget* parent = qobject_cast<QWidget*>(hotkey_shortcut->parent());
            if (!parent)
                continue;
            bool shouldFire = true;
            // Code to honor context, so we can set different contexts and parents
            // appropriately. Mostly ignored currently, but it's there if needed.
            if (hotkey_shortcut->context() == Qt::WidgetShortcut) {
                shouldFire = parent == QApplication::focusWidget();
            } else if (hotkey_shortcut->context() == Qt::WidgetWithChildrenShortcut) {
                shouldFire = parent == QApplication::focusWidget() ||
                             parent->isAncestorOf(QApplication::focusWidget());
            } else if (hotkey_shortcut->context() == Qt::WindowShortcut) {
                shouldFire = parent->window()->isActiveWindow();
            }

            if (shouldFire) {
                emit hotkey_shortcut->activated();
                break;
            }
        }
    }
}
