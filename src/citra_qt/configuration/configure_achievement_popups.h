// Copyright 2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <string>
#include <QDialog>
#include "common/settings.h"

class AchievementPopup;
class AchievementSound;
class QCheckBox;
class QGroupBox;
class QPushButton;
class QSpinBox;

/// Settings for the look and the sounds of the achievement popups. Changes apply right away.
class ConfigureAchievementPopups : public QDialog {
    Q_OBJECT

public:
    ConfigureAchievementPopups(AchievementPopup& popup, QWidget* parent);

signals:
    void PreviewUnlockRequested();
    void PreviewSetCompletedRequested();
    void PreviewTrackersRequested();

private:
    QWidget* CreateUnlockTab(AchievementPopup& popup);
    QWidget* CreateSetTab(AchievementPopup& popup);
    QWidget* CreateTrackerTab();

    QCheckBox* CreateCheckBox(const QString& text, Settings::Setting<bool>& setting);
    QSpinBox* CreateSpinBox(int minimum, int maximum, int step, const QString& suffix,
                            Settings::Setting<int>& setting);
    QPushButton* CreateColorButton(Settings::Setting<int>& setting);
    QGroupBox* CreateSoundGroup(Settings::Setting<bool>& enabled,
                                Settings::Setting<std::string>& path,
                                Settings::Setting<int>& volume, AchievementSound& sound);
};
