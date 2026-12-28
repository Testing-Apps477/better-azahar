// Copyright 2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <functional>
#include <vector>
#include <QDialog>
#include <QPixmap>
#include <QStringList>
#include <QTimer>

class QCheckBox;
class QLabel;
class QListWidget;
class QProgressBar;
class QVBoxLayout;

namespace Achievements {
class AchievementEngine;
struct AchievementInfo;
struct Overview;
} // namespace Achievements

/// Lists the locked and unlocked achievements of the running game.
class AchievementListDialog : public QDialog {
    Q_OBJECT

public:
    /// Returns the icon to show for an achievement, which depends on whether it is unlocked.
    using IconProvider =
        std::function<QPixmap(quint64 title_id, const Achievements::AchievementInfo& info)>;

    AchievementListDialog(Achievements::AchievementEngine& engine, IconProvider icon_provider,
                          QWidget* parent);

signals:
    void PopupSettingsRequested();

private:
    void Refresh();
    void RefreshPatches(const Achievements::Overview& overview);
    void ShowResetMenu(const QPoint& position);
    void ConfirmReset(const QStringList& ids);

    Achievements::AchievementEngine& engine;
    IconProvider icon_provider;
    QLabel* game_label;
    QLabel* summary_label;
    QProgressBar* progress_bar;
    QListWidget* list;
    QVBoxLayout* patch_layout;
    std::vector<QCheckBox*> patch_boxes;
    QTimer refresh_timer;
};
