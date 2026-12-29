// Copyright 2017-2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <functional>
#include <memory>
#include <utility>
#include <vector>
#include <QKeySequence>
#include <QWidget>
#include "citra_qt/configuration/configure_input.h"

namespace Ui {
class ConfigureHotkeys;
}

class HotkeyRegistry;
class QLabel;
class QPushButton;

/// All hotkeys in one list, with the buttons of the controller and the keys of the keyboard. Those
/// of the controller belong to the current input profile, and are saved in there right away.
class ConfigureHotkeys : public QWidget {
    Q_OBJECT

public:
    explicit ConfigureHotkeys(QWidget* parent = nullptr);
    ~ConfigureHotkeys() override;

    void ApplyConfiguration(HotkeyRegistry& registry);
    void RetranslateUI();

    void EmitHotkeysChanged();

    /**
     * Populates the hotkey list widget using data from the provided registry.
     * Called everytime the Configure dialog is opened.
     * @param registry The HotkeyRegistry whose data is used to populate the list.
     */
    void Populate(const HotkeyRegistry& registry);

public slots:
    void OnInputKeysChanged(QMap<QKeySequence, ConfigureInput::InputBinding> new_key_list);
    void OnClearBinding(ConfigureInput::InputBinding hotkey_to_clear);
    /// Shows the buttons that are set in the current input profile.
    void LoadControllerHotkeys();

signals:
    void HotkeysChanged(QMap<QKeySequence, ConfigureInput::InputBinding> new_key_list);
    void ClearInputBinding(ConfigureInput::InputBinding binding);
    /// The current profile was linked to another controller.
    void ControllerChanged();

private:
    struct Row {
        QString group;
        QString name;
        QKeySequence keyseq;
        QPushButton* controller_button;
        QPushButton* keyboard_button;
    };

    QLabel* AddHeader(int row, int column);
    void UpdateHeaders();

    void SetKey(int row, const QKeySequence& keyseq);
    void ConfigureKey(int row);
    void RestoreKey(int row);
    void RestoreDefaultKeys();
    void ClearKeys();
    std::pair<bool, ConfigureInput::InputBinding> IsUsedKey(QKeySequence key_sequence) const;
    QMap<QKeySequence, ConfigureInput::InputBinding> GetUsedKeyList() const;

    /// Asks for buttons, and links the profile to their controller if necessary. Returns nothing if
    /// it was cancelled.
    QStringList AskForButtons();
    void ConfigureButtons(int row);
    void ConfigureHotkeyButton();
    /// Saves the current input profile and shows it.
    void SaveControllerHotkeys();
    void ShowContextMenu(QPushButton* button, const std::function<void()>& clear,
                         const std::function<void()>& restore = {});

    /**
     * List of keyboard keys currently registered to any of the 3DS inputs.
     * These can't be bound to any hotkey.
     * Synchronised with ConfigureInput via signal-slot.
     */
    QMap<QKeySequence, ConfigureInput::InputBinding> input_keys_list;

    std::unique_ptr<Ui::ConfigureHotkeys> ui;

    std::vector<Row> rows;
    /// The titles in the list, with their untranslated text
    std::vector<std::pair<QLabel*, const char*>> headers;
};
