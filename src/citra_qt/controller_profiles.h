// Copyright 2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <map>
#include <string>
#include <QObject>
#include <QTimer>
#include "common/common_types.h"
#include "common/settings.h"

class QWidget;

namespace Common {
class ParamPackage;
}

namespace InputCommon {
struct ControllerInfo;
}

/**
 * Every controller can have its own input profile, with its own hotkeys. This keeps the profile of
 * the controller that was used last loaded.
 */
class ControllerProfiles final : public QObject {
    Q_OBJECT

public:
    explicit ControllerProfiles(QObject* parent = nullptr);
    ~ControllerProfiles() override;

    /// Stops switching, for example while the profiles are being edited.
    void Suspend();
    /// Switches again. The current profile stays until another controller is used, unless its own
    /// controller is not connected.
    void Resume();

    /// Links the profile to a controller. What is mapped to its previous one moves to the new one.
    static void SetController(Settings::InputProfile& profile, const std::string& guid,
                              const std::string& name);
    /// Applies the mapping type of the profile to everything that is mapped in it.
    static void ApplyMappingType(Settings::InputProfile& profile);
    static void LoadDefaultHotkeys(Settings::InputProfile& profile);
    /// Maps all buttons and sticks of a controller, and loads the default hotkeys.
    static void MapController(Settings::InputProfile& profile,
                              const InputCommon::ControllerInfo& controller);
    /// Whether the buttons of the profile's controller are known, as for the default hotkeys.
    static bool IsGamepad(const Settings::InputProfile& profile);
    /**
     * Has to be called before an input is mapped in the current profile. Links the profile to the
     * controller of the input, after asking if it belongs to another one.
     * @return Whether the input should be mapped
     */
    static bool PrepareForInput(const Common::ParamPackage& input, QWidget* parent);
    /// Fills in what profiles did not have when hotkeys were still the same for all of them.
    static void UpgradeProfile(Settings::InputProfile& profile,
                               const std::map<std::string, std::string>& old_hotkeys);

    /// Creates a profile for each connected gamepad that nothing is set up for.
    /// @return Whether there are new ones
    static bool AddMissingProfiles();

signals:
    /// Settings::values.current_input_profile has another profile now.
    void ProfileSwitched();
    /// A profile was created for a controller that was connected for the first time.
    void ProfileCreated();

private:
    void Update();
    void SwitchTo(int index);
    int FindOrCreateProfile(const InputCommon::ControllerInfo& controller);

    QTimer timer;
    u64 last_activity = 0;
    /// When the controller was used that the current profile was chosen for
    u64 last_used = 0;
    /// The profile that was used last with a controller, for controllers with more than one
    std::map<std::string, std::string> last_profiles;
};
