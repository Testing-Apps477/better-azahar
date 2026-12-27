// Copyright 2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <vector>
#include <QDialog>
#include <QTimer>

class QCheckBox;
class QLabel;
class QListWidget;
class QProgressBar;
class QVBoxLayout;

namespace Achievements {
class AchievementEngine;
struct Overview;
} // namespace Achievements

/// Lists the locked and unlocked achievements of the running game.
class AchievementListDialog : public QDialog {
    Q_OBJECT

public:
    explicit AchievementListDialog(Achievements::AchievementEngine& engine, QWidget* parent);

signals:
    void PreviewUnlockRequested();
    void PreviewSetCompletedRequested();

private:
    void Refresh();
    void RefreshPatches(const Achievements::Overview& overview);

    Achievements::AchievementEngine& engine;
    QLabel* game_label;
    QLabel* summary_label;
    QProgressBar* progress_bar;
    QListWidget* list;
    QVBoxLayout* patch_layout;
    std::vector<QCheckBox*> patch_boxes;
    QTimer refresh_timer;
};
