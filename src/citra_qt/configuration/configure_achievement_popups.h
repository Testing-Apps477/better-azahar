// Copyright 2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <string>
#include <QDialog>
#include "common/settings.h"

class AchievementPopup;
class AchievementSound;
class QComboBox;
class QGroupBox;

/// Settings for the look and the sounds of the achievement popups. Changes apply right away.
class ConfigureAchievementPopups : public QDialog {
    Q_OBJECT

public:
    ConfigureAchievementPopups(AchievementPopup& popup, QWidget* parent);

signals:
    void PreviewUnlockRequested();
    void PreviewSetCompletedRequested();

private:
    QComboBox* CreateComboBox(const QList<std::pair<QString, int>>& choices,
                              Settings::Setting<int>& setting);
    QGroupBox* CreateSoundGroup(const QString& title, Settings::Setting<bool>& enabled,
                                Settings::Setting<std::string>& path,
                                Settings::Setting<int>& volume, AchievementSound& sound);
};
