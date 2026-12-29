// Copyright 2017-2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <array>
#include <QFrame>
#include <QLabel>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include "citra_qt/configuration/config.h"
#include "citra_qt/configuration/configure_hotkeys.h"
#include "citra_qt/controller_profiles.h"
#include "citra_qt/hotkeys.h"
#include "citra_qt/util/sequence_dialog/controller_sequence_dialog.h"
#include "citra_qt/util/sequence_dialog/sequence_dialog.h"
#include "common/param_package.h"
#include "common/settings.h"
#include "ui_configure_hotkeys.h"

namespace {

struct Section {
    const char* title;
    std::vector<const char*> hotkeys;
};

/// The order of the list, with those that are used most at the top. Hotkeys that are missing here
/// are added at the end.
const std::array<Section, 8> sections{{
    {QT_TRANSLATE_NOOP("ConfigureHotkeys", "Most Used"),
     {"Open Quick Menu", "Save to Current Save State", "Load Current Save State",
      "Previous Save State", "Next Save State", "Open Achievements", "Capture Screenshot",
      "Toggle Turbo Mode", "Continue/Pause Emulation", "Stop Emulation"}},
    {QT_TRANSLATE_NOOP("ConfigureHotkeys", "More Save States"),
     {"Quick Save", "Quick Load", "Save to Oldest Non-Quicksave Slot",
      "Load from Newest Non-Quicksave Slot"}},
    {QT_TRANSLATE_NOOP("ConfigureHotkeys", "Speed"),
     {"Turbo Mode (Hold)", "Enable Turbo", "Disable Turbo", "Toggle Per-Application Speed",
      "Increase Speed Limit", "Decrease Speed Limit", "Advance Frame"}},
    {QT_TRANSLATE_NOOP("ConfigureHotkeys", "Screen"),
     {"Fullscreen", "Exit Fullscreen", "Toggle Screen Layout", "Swap Screens",
      "Rotate Screens Upright", "Toggle 3D", "Increase 3D Factor", "Decrease 3D Factor",
      "Toggle Custom Textures", "Toggle Texture Dumping"}},
    {QT_TRANSLATE_NOOP("ConfigureHotkeys", "Sound"),
     {"Audio Mute/Unmute", "Audio Volume Up", "Audio Volume Down"}},
    {QT_TRANSLATE_NOOP("ConfigureHotkeys", "Application"),
     {"Load File", "Restart Emulation", "Load Amiibo", "Remove Amiibo", "Configure",
      "Configure Current Application", "Toggle Filter Bar", "Toggle Status Bar", "Exit Azahar"}},
    {QT_TRANSLATE_NOOP("ConfigureHotkeys", "Multiplayer"),
     {"Multiplayer Browse Public Rooms", "Multiplayer Create Room",
      "Multiplayer Direct Connect to Room", "Multiplayer Show Current Room",
      "Multiplayer Leave Room"}},
    {QT_TRANSLATE_NOOP("ConfigureHotkeys", "Debugging"),
     {"Debug Pause", "Debug Resume", "Debug Step", "Debug Schedule All", "Debug Unschedule All"}},
}};
constexpr const char* OtherSection = QT_TRANSLATE_NOOP("ConfigureHotkeys", "Other");
constexpr const char* ControllerColumn = QT_TRANSLATE_NOOP("ConfigureHotkeys", "Controller");
constexpr const char* KeyboardColumn = QT_TRANSLATE_NOOP("ConfigureHotkeys", "Keyboard");

QStringList SplitButtons(const std::string& buttons) {
    return QString::fromStdString(buttons).split(QStringLiteral("||"), Qt::SkipEmptyParts);
}

/// Which button or axis it is, without everything that can differ for the same one.
QString GetButtonId(const QString& serialized) {
    const Common::ParamPackage params{serialized.toStdString()};
    std::string id = params.Get("engine", "");
    for (const char* key : {"button", "hat", "axis", "direction"}) {
        id += '/' + params.Get(key, "");
    }
    return QString::fromStdString(id);
}

/// The same for all buttons of a hotkey, in any order.
QStringList GetButtonIds(const QStringList& buttons) {
    QStringList ids;
    std::ranges::transform(buttons, std::back_inserter(ids), GetButtonId);
    ids.sort();
    return ids;
}

} // namespace

ConfigureHotkeys::ConfigureHotkeys(QWidget* parent)
    : QWidget(parent), ui(std::make_unique<Ui::ConfigureHotkeys>()) {
    ui->setupUi(this);
    setFocusPolicy(Qt::ClickFocus);

    connect(ui->buttonHotkeyButton, &QPushButton::clicked, this,
            &ConfigureHotkeys::ConfigureHotkeyButton);
    ui->buttonHotkeyButton->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(ui->buttonHotkeyButton, &QPushButton::customContextMenuRequested, this, [this] {
        ShowContextMenu(ui->buttonHotkeyButton, [this] {
            Settings::values.current_input_profile.hotkey_button.clear();
            SaveControllerHotkeys();
        });
    });

    connect(ui->buttonControllerDefaults, &QPushButton::clicked, this, [this] {
        ControllerProfiles::LoadDefaultHotkeys(Settings::values.current_input_profile);
        SaveControllerHotkeys();
    });
    connect(ui->buttonControllerClear, &QPushButton::clicked, this, [this] {
        Settings::values.current_input_profile.hotkeys.clear();
        SaveControllerHotkeys();
    });
    connect(ui->buttonKeyboardDefaults, &QPushButton::clicked, this,
            &ConfigureHotkeys::RestoreDefaultKeys);
    connect(ui->buttonKeyboardClear, &QPushButton::clicked, this, &ConfigureHotkeys::ClearKeys);
}

ConfigureHotkeys::~ConfigureHotkeys() = default;

QLabel* ConfigureHotkeys::AddHeader(int row, int column) {
    auto* const label = new QLabel(this);
    QFont font = label->font();
    font.setBold(true);
    label->setFont(font);
    label->setContentsMargins(0, 10, 0, 0);
    if (column != 0) {
        label->setAlignment(Qt::AlignHCenter | Qt::AlignBottom);
    }
    ui->grid->addWidget(label, row, column);
    return label;
}

void ConfigureHotkeys::UpdateHeaders() {
    for (const auto& [label, text] : headers) {
        label->setText(tr(text));
    }
}

void ConfigureHotkeys::Populate(const HotkeyRegistry& registry) {
    int grid_row = ui->grid->rowCount();

    const auto add_header = [&](const char* title) {
        headers.emplace_back(AddHeader(grid_row, 0), title);
        headers.emplace_back(AddHeader(grid_row, 1), ControllerColumn);
        headers.emplace_back(AddHeader(grid_row, 2), KeyboardColumn);
        ++grid_row;
    };
    const auto add_row = [&](const QString& group, const QString& name, const Hotkey& hotkey) {
        const int index = static_cast<int>(rows.size());
        auto* const controller_button = new QPushButton(this);
        auto* const keyboard_button = new QPushButton(this);
        for (auto* button : {controller_button, keyboard_button}) {
            button->setContextMenuPolicy(Qt::CustomContextMenu);
        }
        connect(controller_button, &QPushButton::clicked, this,
                [this, index] { ConfigureButtons(index); });
        connect(controller_button, &QPushButton::customContextMenuRequested, this, [this, index] {
            ShowContextMenu(rows[index].controller_button, [this, index] {
                Settings::values.current_input_profile.hotkeys.erase(
                    rows[index].name.toStdString());
                SaveControllerHotkeys();
            });
        });
        connect(keyboard_button, &QPushButton::clicked, this,
                [this, index] { ConfigureKey(index); });
        connect(keyboard_button, &QPushButton::customContextMenuRequested, this, [this, index] {
            ShowContextMenu(
                rows[index].keyboard_button,
                [this, index] {
                    SetKey(index, {});
                    EmitHotkeysChanged();
                },
                [this, index] { RestoreKey(index); });
        });

        ui->grid->addWidget(new QLabel(name, this), grid_row, 0);
        ui->grid->addWidget(controller_button, grid_row, 1);
        ui->grid->addWidget(keyboard_button, grid_row, 2);
        ++grid_row;
        rows.push_back({group, name, {}, controller_button, keyboard_button});
        SetKey(index, hotkey.keyseq);
    };

    for (const auto& section : sections) {
        bool has_header = false;
        for (const char* hotkey_name : section.hotkeys) {
            const QString name = QString::fromUtf8(hotkey_name);
            for (const auto& [group, hotkeys] : registry.hotkey_groups) {
                const auto it = hotkeys.find(name);
                if (it == hotkeys.end()) {
                    continue;
                }
                if (!std::exchange(has_header, true)) {
                    add_header(section.title);
                }
                add_row(group, name, it->second);
            }
        }
    }
    bool has_header = false;
    for (const auto& [group, hotkeys] : registry.hotkey_groups) {
        for (const auto& [name, hotkey] : hotkeys) {
            if (std::ranges::find(rows, name, &Row::name) != rows.end()) {
                continue;
            }
            if (!std::exchange(has_header, true)) {
                add_header(OtherSection);
            }
            add_row(group, name, hotkey);
        }
    }

    UpdateHeaders();
    LoadControllerHotkeys();
}

void ConfigureHotkeys::ShowContextMenu(QPushButton* button, const std::function<void()>& clear,
                                       const std::function<void()>& restore) {
    QMenu context_menu;
    context_menu.addAction(tr("Clear"), this, clear);
    if (restore) {
        context_menu.addAction(tr("Restore Default"), this, restore);
    }
    context_menu.exec(QCursor::pos());
}

// Keyboard

void ConfigureHotkeys::SetKey(int row, const QKeySequence& keyseq) {
    rows[row].keyseq = keyseq;
    rows[row].keyboard_button->setText(keyseq.toString(QKeySequence::NativeText));
}

void ConfigureHotkeys::EmitHotkeysChanged() {
    emit HotkeysChanged(GetUsedKeyList());
}

QMap<QKeySequence, ConfigureInput::InputBinding> ConfigureHotkeys::GetUsedKeyList() const {
    QMap<QKeySequence, ConfigureInput::InputBinding> list;
    for (int i = 0; i < static_cast<int>(rows.size()); ++i) {
        const auto& seq = rows[i].keyseq;
        if (seq.count() == 1 && seq[0].keyboardModifiers() == Qt::KeyboardModifier::NoModifier) {
            list[seq] = ConfigureInput::InputBinding(ConfigureInput::InputBindingType::Hotkey,
                                                     rows[i].name, i);
        }
    }
    return list;
}

void ConfigureHotkeys::OnInputKeysChanged(
    QMap<QKeySequence, ConfigureInput::InputBinding> new_key_list) {
    input_keys_list = new_key_list;
}

void ConfigureHotkeys::ConfigureKey(int row) {
    SequenceDialog hotkey_dialog{this};

    const int return_code = hotkey_dialog.exec();
    const auto key_sequence = hotkey_dialog.GetSequence();
    if (return_code == QDialog::Rejected || key_sequence.isEmpty()) {
        return;
    }
    const auto [key_sequence_used, current_binding] = IsUsedKey(key_sequence);

    // Check for turbo/per-game speed conflict. Needed to prevent the user from binding both hotkeys
    // to the same action. Which cuases problems resetting the frame limit.to the inititla value.
    const QString turbo = QStringLiteral("Toggle Turbo Mode");
    const QString per_game = QStringLiteral("Toggle Per-Application Speed");
    if (rows[row].name == turbo || rows[row].name == per_game) {
        const auto other =
            std::ranges::find(rows, rows[row].name == turbo ? per_game : turbo, &Row::name);

        // Show warning if either hotkey is already set
        if (other != rows.end() && !other->keyseq.isEmpty()) {
            QMessageBox::warning(this, tr("Conflicting Hotkeys"),
                                 tr("The per-application speed and turbo speed hotkeys cannot be "
                                    "bound at the same time."));
            return;
        }
    }

    if (key_sequence_used && key_sequence != rows[row].keyseq) {
        auto response = QMessageBox::information(
            this, tr("Combination Already Bound"),
            tr("This key combination is already bound to the '%1' input.\n\n"
               "Continuing will remove the previous binding. Proceed?")
                .arg(current_binding.name),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::Yes);
        if (response == QMessageBox::No) {
            return;
        }
        if (current_binding.binding_type == ConfigureInput::InputBindingType::Hotkey) {
            SetKey(current_binding.index, {});
        } else {
            emit ClearInputBinding(current_binding);
        }
    }

    SetKey(row, key_sequence);
    EmitHotkeysChanged();
}

void ConfigureHotkeys::OnClearBinding(ConfigureInput::InputBinding hotkey_to_clear) {
    if (hotkey_to_clear.binding_type == ConfigureInput::InputBindingType::Hotkey) {
        SetKey(hotkey_to_clear.index, {});
    }
    EmitHotkeysChanged();
}

std::pair<bool, ConfigureInput::InputBinding> ConfigureHotkeys::IsUsedKey(
    QKeySequence key_sequence) const {
    const ConfigureInput::InputBinding nothing{ConfigureInput::InputBindingType::Empty, QString(),
                                               -1};
    if (key_sequence.isEmpty()) {
        return {false, nothing};
    }
    if (input_keys_list.contains(key_sequence)) {
        return {true, input_keys_list[key_sequence]};
    }
    const auto it = std::ranges::find(rows, key_sequence, &Row::keyseq);
    if (it == rows.end()) {
        return {false, nothing};
    }
    return {true, ConfigureInput::InputBinding{ConfigureInput::InputBindingType::Hotkey, it->name,
                                               static_cast<int>(it - rows.begin())}};
}

void ConfigureHotkeys::ApplyConfiguration(HotkeyRegistry& registry) {
    for (const auto& row : rows) {
        registry.hotkey_groups[row.group][row.name].keyseq = row.keyseq;
    }
    registry.SaveHotkeys();
}

static QKeySequence GetDefaultKey(const QString& name) {
    const auto it = std::ranges::find(QtConfig::default_hotkeys, name, &UISettings::Shortcut::name);
    return it == QtConfig::default_hotkeys.end()
               ? QKeySequence{}
               : QKeySequence::fromString(it->shortcut.keyseq, QKeySequence::PortableText);
}

void ConfigureHotkeys::RestoreDefaultKeys() {
    for (int i = 0; i < static_cast<int>(rows.size()); ++i) {
        SetKey(i, GetDefaultKey(rows[i].name));
    }
    EmitHotkeysChanged();
}

void ConfigureHotkeys::ClearKeys() {
    for (int i = 0; i < static_cast<int>(rows.size()); ++i) {
        SetKey(i, {});
    }
    EmitHotkeysChanged();
}

void ConfigureHotkeys::RestoreKey(int row) {
    const QKeySequence key_sequence = GetDefaultKey(rows[row].name);
    const auto [key_sequence_used, used_action] = IsUsedKey(key_sequence);

    if (key_sequence_used && key_sequence != rows[row].keyseq) {
        QMessageBox::warning(
            this, tr("Failed to Restore"),
            tr("Unable to restore the default binding for this hotkey, as it's already "
               "bound to the '%1' input.")
                .arg(used_action.name));
    } else {
        SetKey(row, key_sequence);
    }
    EmitHotkeysChanged();
}

// Controller

void ConfigureHotkeys::LoadControllerHotkeys() {
    const auto& profile = Settings::values.current_input_profile;
    const QStringList hotkey_button = SplitButtons(profile.hotkey_button);
    ui->buttonHotkeyButton->setText(
        hotkey_button.isEmpty() || !Common::ParamPackage{profile.hotkey_button}.Has("engine")
            ? tr("None")
            : HotkeyRegistry::SequenceToString(hotkey_button[0]));
    for (const auto& row : rows) {
        const auto it = profile.hotkeys.find(row.name.toStdString());
        row.controller_button->setText(
            it == profile.hotkeys.end()
                ? QString{}
                : HotkeyRegistry::SequenceToString(QString::fromStdString(it->second)));
    }
    ui->buttonControllerDefaults->setEnabled(ControllerProfiles::IsGamepad(profile));
}

void ConfigureHotkeys::SaveControllerHotkeys() {
    ControllerProfiles::ApplyMappingType(Settings::values.current_input_profile);
    Settings::SaveProfile(Settings::values.current_input_profile_index);
    LoadControllerHotkeys();
}

QStringList ConfigureHotkeys::AskForButtons() {
    ControllerSequenceDialog hotkey_dialog{this};
    if (hotkey_dialog.exec() == QDialog::Rejected) {
        return {};
    }
    const QStringList buttons = SplitButtons(hotkey_dialog.GetSequence().toStdString());
    const auto& profile = Settings::values.current_input_profile;
    const std::string old_controller = profile.controller_guid;
    const bool should_map =
        !buttons.isEmpty() &&
        ControllerProfiles::PrepareForInput(Common::ParamPackage{buttons[0].toStdString()}, this);
    if (profile.controller_guid != old_controller) {
        LoadControllerHotkeys();
        emit ControllerChanged();
    }
    return should_map ? buttons : QStringList{};
}

void ConfigureHotkeys::ConfigureButtons(int row) {
    QStringList buttons = AskForButtons();
    if (buttons.isEmpty()) {
        return;
    }

    auto& profile = Settings::values.current_input_profile;
    // It has to be held anyway
    const QString hotkey_button = GetButtonId(QString::fromStdString(profile.hotkey_button));
    const auto is_hotkey_button = [&hotkey_button](const QString& button) {
        return GetButtonId(button) == hotkey_button;
    };
    if (!profile.hotkey_button.empty()) {
        buttons.removeIf(is_hotkey_button);
        if (buttons.isEmpty()) {
            QMessageBox::information(
                this, tr("Hotkey Button"),
                tr("This is the button that you hold for hotkeys. Choose another one."));
            return;
        }
    }

    const std::string name = rows[row].name.toStdString();
    const auto same = std::ranges::find_if(profile.hotkeys, [&](const auto& hotkey) {
        return hotkey.first != name &&
               GetButtonIds(SplitButtons(hotkey.second)) == GetButtonIds(buttons);
    });
    if (same != profile.hotkeys.end()) {
        if (QMessageBox::question(this, tr("Button Already Used"),
                                  tr("This is already used for \"%1\". Use it for \"%2\" instead?")
                                      .arg(QString::fromStdString(same->first), rows[row].name)) !=
            QMessageBox::Yes) {
            return;
        }
        profile.hotkeys.erase(same);
    }
    profile.hotkeys[name] = buttons.join(QStringLiteral("||")).toStdString();
    SaveControllerHotkeys();
}

void ConfigureHotkeys::ConfigureHotkeyButton() {
    const QStringList buttons = AskForButtons();
    if (buttons.isEmpty()) {
        return;
    }
    Settings::values.current_input_profile.hotkey_button = buttons[0].toStdString();
    SaveControllerHotkeys();
}

void ConfigureHotkeys::RetranslateUI() {
    ui->retranslateUi(this);
    UpdateHeaders();
    LoadControllerHotkeys();
}
