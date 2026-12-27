// Copyright 2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <QDialog>
#include <QTimer>

class QLabel;
class QListWidget;
class QProgressBar;

namespace Achievements {
class AchievementEngine;
}

/// Lists the locked and unlocked achievements of the running game.
class AchievementListDialog : public QDialog {
    Q_OBJECT

public:
    explicit AchievementListDialog(const Achievements::AchievementEngine& engine, QWidget* parent);

private:
    void Refresh();

    const Achievements::AchievementEngine& engine;
    QLabel* game_label;
    QLabel* summary_label;
    QProgressBar* progress_bar;
    QListWidget* list;
    QTimer refresh_timer;
};
