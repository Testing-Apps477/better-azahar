// Copyright 2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <functional>
#include <utility>
#include <vector>
#include <QMessageBox>
#include <QPushButton>
#include <QStringList>
#include "citra_qt/controller_profiles.h"
#include "citra_qt/uisettings.h"
#include "common/logging/log.h"
#include "common/param_package.h"
#include "common/string_util.h"
#include "input_common/main.h"

namespace {

using InputCommon::ControllerInfo;
using Settings::InputProfile;

constexpr int PollIntervalMs = 16;
constexpr std::size_t GuidLength = 32;
/// Xbox 360 controllers. Many others, and those that are streamed to this PC, say that they are one
constexpr std::string_view GenericController = "5e0400008e02";

/// Goes through all inputs that are mapped in a serialized device.
void ForEachInput(std::string& serialized,
                  const std::function<void(Common::ParamPackage&)>& function) {
    if (serialized.empty()) {
        return;
    }
    Common::ParamPackage params{serialized};
    if (params.Get("engine", "") == "analog_from_button") {
        for (auto& [key, value] : params) {
            if (value.find("engine") != std::string::npos) {
                ForEachInput(value, function);
            }
        }
    } else {
        function(params);
    }
    serialized = params.Serialize();
}

void ForEachInput(InputProfile& profile,
                  const std::function<void(Common::ParamPackage&)>& function) {
    for (auto& button : profile.buttons) {
        ForEachInput(button, function);
    }
    for (auto& analog : profile.analogs) {
        ForEachInput(analog, function);
    }
    ForEachInput(profile.motion_device, function);
    ForEachInput(profile.controller_touch_device, function);
    ForEachInput(profile.hotkey_button, function);
    for (auto& [name, buttons] : profile.hotkeys) {
        QStringList parts;
        for (const QString& part :
             QString::fromStdString(buttons).split(QStringLiteral("||"), Qt::SkipEmptyParts)) {
            std::string input = part.toStdString();
            ForEachInput(input, function);
            parts << QString::fromStdString(input);
        }
        buttons = parts.join(QStringLiteral("||")).toStdString();
    }
}

/// Returns the controller that most of the buttons are mapped to, or nothing for the keyboard.
std::string GuessController(InputProfile profile) {
    profile.motion_device.clear();
    profile.controller_touch_device.clear();
    std::map<std::string, int> counts;
    ForEachInput(profile, [&counts](Common::ParamPackage& params) {
        const std::string guid = params.Get("guid", "");
        if (params.Get("engine", "") == "sdl" && guid.size() == GuidLength) {
            ++counts[guid];
        }
    });
    const auto it = std::ranges::max_element(counts, {}, [](const auto& e) { return e.second; });
    return it == counts.end() ? std::string{} : it->first;
}

/// Vendor and product, which stay the same when for example the firmware is updated. Empty if that
/// says nothing about which controller it is.
std::string GetModel(const std::string& guid) {
    // Bytes 4 to 5 are the vendor and 8 to 9 the product. Zeros follow both, unless the GUID has
    // the name of the controller instead.
    if (guid.size() != GuidLength || guid.substr(12, 4) != "0000") {
        return {};
    }
    const std::string model = guid.substr(8, 4) + guid.substr(12, 4) + guid.substr(16, 4);
    return model == GenericController || model.starts_with("0000") || model.ends_with("0000")
               ? std::string{}
               : model;
}

bool IsForAllControllers(const InputProfile& profile) {
    return !profile.controller_guid.empty() &&
           profile.maptype == Settings::InputMappingType::AllControllers;
}

int FindProfile(const std::function<bool(const InputProfile&)>& condition) {
    const auto& profiles = Settings::values.input_profiles;
    const auto it = std::ranges::find_if(profiles, condition);
    return it == profiles.end() ? -1 : static_cast<int>(it - profiles.begin());
}

/// Finds the profile of the controller, also if its GUID has changed.
int FindProfile(const ControllerInfo& controller, const std::vector<ControllerInfo>& connected) {
    const int exact = FindProfile(
        [&](const InputProfile& profile) { return profile.controller_guid == controller.guid; });
    const std::string model = GetModel(controller.guid);
    if (exact != -1 || model.empty()) {
        return exact;
    }
    const int similar = FindProfile([&](const InputProfile& profile) {
        return GetModel(profile.controller_guid) == model &&
               std::ranges::find(connected, profile.controller_guid, &ControllerInfo::guid) ==
                   connected.end();
    });
    if (similar != -1) {
        LOG_INFO(Input, "Controller {} is known as another one of the same model", controller.guid);
        auto& profile = Settings::values.input_profiles[similar];
        ControllerProfiles::SetController(profile, controller.guid, controller.name);
        if (similar == Settings::values.current_input_profile_index) {
            Settings::LoadProfile(similar);
        }
    }
    return similar;
}

std::string GetUnusedName(const std::string& wanted) {
    const std::string base = wanted.empty() ? "Controller" : wanted;
    std::string name = base;
    for (int i = 2;
         FindProfile([&](const InputProfile& profile) { return profile.name == name; }) != -1;
         ++i) {
        name = base + " " + std::to_string(i);
    }
    return name;
}

int CreateProfile(const ControllerInfo& controller) {
    // Keeps settings such as those for touch
    InputProfile profile = Settings::values.current_input_profile;
    profile.name = GetUnusedName(controller.name);
    profile.maptype = Settings::InputMappingType::Guid;
    ControllerProfiles::MapController(profile, controller);

    LOG_INFO(Input, "Created the profile \"{}\" for controller {}", profile.name, controller.guid);
    Settings::values.input_profiles.push_back(std::move(profile));
    return static_cast<int>(Settings::values.input_profiles.size()) - 1;
}

/// Returns -1 if there is no profile, and none should be created.
int FindOrCreate(const ControllerInfo& controller, const std::vector<ControllerInfo>& connected,
                 bool& is_new) {
    int index = FindProfile(controller, connected);
    if (index == -1) {
        const auto& values = Settings::values;
        index = IsForAllControllers(values.current_input_profile)
                    ? values.current_input_profile_index
                    : FindProfile(IsForAllControllers);
    }
    is_new = index == -1 && controller.is_gamepad;
    return is_new ? CreateProfile(controller) : index;
}

} // namespace

ControllerProfiles::ControllerProfiles(QObject* parent) : QObject(parent) {
    connect(&timer, &QTimer::timeout, this, &ControllerProfiles::Update);
    timer.start(PollIntervalMs);
}

ControllerProfiles::~ControllerProfiles() = default;

void ControllerProfiles::Suspend() {
    timer.stop();
}

void ControllerProfiles::Resume() {
    last_used = InputCommon::GetControllerActivity();
    last_activity = 0;
    timer.start(PollIntervalMs);
}

void ControllerProfiles::Update() {
    const u64 activity = InputCommon::GetControllerActivity();
    if (activity == last_activity || !UISettings::values.auto_switch_profiles) {
        return;
    }
    last_activity = activity;

    const auto& current = Settings::values.current_input_profile;
    const auto controllers = InputCommon::GetControllers();
    if (controllers.empty()) {
        if (!current.controller_guid.empty()) {
            SwitchTo(::FindProfile(
                [](const InputProfile& profile) { return profile.controller_guid.empty(); }));
        }
        return;
    }

    const auto newest = std::ranges::max_element(controllers, {}, &ControllerInfo::last_used);
    const bool is_current_connected = current.controller_guid.empty() ||
                                      std::ranges::find(controllers, current.controller_guid,
                                                        &ControllerInfo::guid) != controllers.end();
    // At the start, the last profile is kept if its controller is there
    const bool is_start = last_used == 0 && !current.controller_guid.empty();
    if (is_current_connected && (is_start || newest->last_used <= last_used)) {
        last_used = std::max(last_used, newest->last_used);
        return;
    }
    last_used = newest->last_used;
    SwitchTo(FindOrCreateProfile(*newest));
}

void ControllerProfiles::SwitchTo(int index) {
    if (index == -1 || index == Settings::values.current_input_profile_index) {
        return;
    }
    Settings::LoadProfile(index);
    const auto& profile = Settings::values.current_input_profile;
    if (!profile.controller_guid.empty()) {
        last_profiles[profile.controller_guid] = profile.name;
    }
    LOG_INFO(Input, "Switched to the input profile \"{}\"", profile.name);
    emit ProfileSwitched();
}

int ControllerProfiles::FindOrCreateProfile(const ControllerInfo& controller) {
    const auto& current = Settings::values.current_input_profile;
    if (current.controller_guid == controller.guid) {
        last_profiles[controller.guid] = current.name;
        return Settings::values.current_input_profile_index;
    }
    if (const auto it = last_profiles.find(controller.guid); it != last_profiles.end()) {
        const int index = ::FindProfile([&](const InputProfile& profile) {
            return profile.controller_guid == controller.guid && profile.name == it->second;
        });
        if (index != -1) {
            return index;
        }
    }
    bool is_new = false;
    const int index = FindOrCreate(controller, InputCommon::GetControllers(), is_new);
    if (is_new) {
        emit ProfileCreated();
    }
    return index;
}

bool ControllerProfiles::AddMissingProfiles() {
    const auto controllers = InputCommon::GetControllers();
    bool any_new = false;
    for (const auto& controller : controllers) {
        bool is_new = false;
        FindOrCreate(controller, controllers, is_new);
        any_new |= is_new;
    }
    return any_new;
}

void ControllerProfiles::SetController(InputProfile& profile, const std::string& guid,
                                       const std::string& name) {
    if (!guid.empty()) {
        ForEachInput(profile, [&guid](Common::ParamPackage& params) {
            if (params.Get("engine", "") == "sdl") {
                params.Set("guid", guid);
                params.Set("port", 0);
            }
        });
    }
    profile.controller_guid = guid;
    profile.controller_name = name;
    ApplyMappingType(profile);
}

void ControllerProfiles::ApplyMappingType(InputProfile& profile) {
    const char* type = profile.maptype == Settings::InputMappingType::AllControllers ? "all"
                       : profile.maptype == Settings::InputMappingType::Guid         ? "guid"
                                                                                     : "guid+port";
    ForEachInput(profile, [type](Common::ParamPackage& params) {
        if (params.Get("engine", "") == "sdl") {
            params.Set("maptype", type);
        }
    });
}

void ControllerProfiles::LoadDefaultHotkeys(InputProfile& profile) {
    profile.hotkeys.clear();
    profile.hotkey_button.clear();
    if (profile.controller_guid.empty()) {
        return;
    }

    // Numbers of SDL, which are the same for all gamepads
    const auto button = [&profile](int id, const char* name) {
        return Common::ParamPackage{
            {"engine", "sdl"}, {"api", "controller"},          {"guid", profile.controller_guid},
            {"port", "0"},     {"button", std::to_string(id)}, {"name", name}}
            .Serialize();
    };
    const std::string right_trigger =
        Common::ParamPackage{
            {"engine", "sdl"},    {"api", "controller"}, {"guid", profile.controller_guid},
            {"port", "0"},        {"axis", "5"},         {"direction", "+"},
            {"threshold", "0.5"}, {"name", "RT"}}
            .Serialize();

    // The same layout as in our version of Dolphin, which is mostly the one of RetroArch
    profile.hotkey_button = button(4, "Back/Select");
    profile.hotkeys = {
        {"Stop Emulation", button(6, "Start")},
        {"Open Quick Menu", button(3, "Y / ▲")},
        {"Continue/Pause Emulation", button(0, "A / ✖")},
        {"Capture Screenshot", button(2, "X / ■")},
        {"Toggle Turbo Mode", right_trigger},
        {"Save to Current Save State", button(10, "RB")},
        {"Load Current Save State", button(9, "LB")},
        {"Previous Save State", button(13, "D-Pad Left")},
        {"Next Save State", button(14, "D-Pad Right")},
    };
    ApplyMappingType(profile);
}

void ControllerProfiles::UpgradeProfile(InputProfile& profile,
                                        const std::map<std::string, std::string>& old_hotkeys) {
    profile.controller_guid = GuessController(profile);
    if (profile.controller_guid.empty()) {
        return;
    }
    for (const auto& [name, buttons] : old_hotkeys) {
        if (buttons.find(profile.controller_guid) != std::string::npos ||
            buttons.find("maptype:all") != std::string::npos) {
            profile.hotkeys[name] = buttons;
        }
    }
    if (profile.hotkeys.empty() && IsGamepad(profile)) {
        LoadDefaultHotkeys(profile);
    }
}

void ControllerProfiles::MapController(InputProfile& profile, const ControllerInfo& controller) {
    const Common::ParamPackage source{{"engine", "sdl"}, {"guid", controller.guid}, {"port", "0"}};
    for (int i = 0; i < Settings::NativeButton::NumButtons; ++i) {
        const auto params = InputCommon::GetControllerButtonBinds(source, i);
        // Not an empty string, which stands for the default
        profile.buttons[i] = (params.Has("engine") ? params : Common::ParamPackage{}).Serialize();
    }
    for (int i = 0; i < Settings::NativeAnalog::NumAnalogs; ++i) {
        auto params = InputCommon::GetControllerAnalogBinds(source, i);
        params.Set("deadzone", 0.1f);
        profile.analogs[i] = params.Serialize();
    }
    SetController(profile, controller.guid, controller.name);
    LoadDefaultHotkeys(profile);
}

bool ControllerProfiles::IsGamepad(const InputProfile& profile) {
    if (profile.controller_guid.empty()) {
        return false;
    }
    const auto controllers = InputCommon::GetControllers();
    const auto it = std::ranges::find(controllers, profile.controller_guid, &ControllerInfo::guid);
    if (it != controllers.end()) {
        return it->is_gamepad;
    }
    return std::ranges::any_of(profile.buttons, [](const std::string& button) {
        return button.find("api:controller") != std::string::npos;
    });
}

bool ControllerProfiles::PrepareForInput(const Common::ParamPackage& input, QWidget* parent) {
    auto& profile = Settings::values.current_input_profile;
    const std::string guid = input.Get("guid", "");
    if (input.Get("engine", "") != "sdl" || guid.size() != GuidLength ||
        guid == profile.controller_guid) {
        return true;
    }

    std::string name;
    for (const auto& controller : InputCommon::GetControllers()) {
        if (controller.guid == guid) {
            name = controller.name;
        }
    }
    const bool is_new = profile.controller_guid.empty();
    if (!is_new) {
        QMessageBox box(
            QMessageBox::Question, tr("Another Controller"),
            tr("This profile is for \"%1\", but that was a button of \"%2\".")
                .arg(QString::fromStdString(profile.controller_name), QString::fromStdString(name)),
            QMessageBox::Cancel, parent);
        const auto* change =
            box.addButton(tr("Use the profile for that one"), QMessageBox::YesRole);
        const auto* only_this = box.addButton(tr("Only map this button"), QMessageBox::NoRole);
        box.exec();
        if (box.clickedButton() == only_this) {
            return true;
        }
        if (box.clickedButton() != change) {
            return false;
        }
    }
    SetController(profile, guid, name);
    if (is_new && profile.hotkeys.empty() && IsGamepad(profile)) {
        LoadDefaultHotkeys(profile);
    }
    Settings::SaveProfile(Settings::values.current_input_profile_index);
    return true;
}
