// Copyright 2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <array>
#include <functional>
#include <memory>
#include <set>
#include <string>
#include <vector>
#include <QElapsedTimer>
#include <QPixmap>
#include <QPoint>
#include <QRectF>
#include <QString>
#include <QTimer>
#include "citra_qt/achievement_overlay.h"
#include "citra_qt/util/achievement_games.h"
#include "common/settings.h"
#include "core/achievements/achievements.h"
#include "core/frontend/input.h"

class AchievementSound;

/// The achievements of the running game and their settings, on top of the emulated screens. Without
/// a running game, it covers the game list and starts with the settings, which lead to all games
/// that have achievements. It is used with the buttons of the emulated console, the arrow keys,
/// Enter and Escape, or the mouse.
class AchievementMenu : public AchievementOverlay {
    Q_OBJECT

public:
    /// Returns the icon to show for an achievement, which depends on whether it is unlocked.
    using IconProvider =
        std::function<QPixmap(quint64 title_id, const Achievements::AchievementInfo& info)>;

    /// Closes an example that covers the menu, and returns whether there was one.
    using PreviewDismisser = std::function<bool()>;

    AchievementMenu(Achievements::AchievementEngine& engine, IconProvider icon_provider,
                    PreviewDismisser dismiss_preview, AchievementSound& unlock_sound,
                    AchievementSound& set_completed_sound, QWidget* parent);
    ~AchievementMenu() override;

    /// The game has to be paused already.
    void Open(QWidget* target, const QPixmap& game_icon);

    /// Finds the games to choose from.
    using GameProvider = std::function<std::vector<AchievementGame>()>;
    /// Loads the achievements of a game into the engine, and returns the icon of the game.
    using GameLoader = std::function<QPixmap(quint64 title_id)>;

    /// Starts with the settings. The given game is selected in the list of games.
    void OpenWithoutGame(QWidget* target, GameProvider game_provider, GameLoader game_loader,
                         quint64 title_id);

    /// Hides the menu. Closed is emitted once no button is pressed anymore, so that the game does
    /// not react to the one that closed the menu.
    void Close();

    /// Hides the menu without emitting Closed.
    void Dismiss();

    /// Uses the buttons of the current controller profile. Must be called when it changes.
    void ReloadButtons();

    bool IsOpen() const {
        return is_open;
    }

signals:
    void Closed();
    void PreviewUnlockRequested();
    void PreviewSetCompletedRequested();
    void PreviewTrackersRequested();

protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    bool eventFilter(QObject* object, QEvent* event) override;
    QRect GetArea(const QSize& target_size) const override;

private:
    enum class Page {
        Games,
        Achievements,
        Settings,
        UnlockPopup,
        SetPopup,
        Trackers,
        SoundFiles,
    };

    enum Button { A, B, X, Y, Up, Down, Left, Right, NumButtons };

    struct Row {
        QString label;
        std::function<QString()> value;
        std::function<void(int direction)> change;
        std::function<void()> confirm;
        bool is_enabled = true;
        /// Has to be confirmed twice.
        bool ask_first = false;
    };

    struct Entry {
        Achievements::AchievementInfo info;
        QString title;
        QString description;
        QString date;
        QPixmap icon;
    };

    struct Section {
        QString name;
        std::size_t first_entry;
    };

    struct Set {
        QString title;
        std::vector<Section> sections;
        std::vector<Entry> entries;
        int unlocked = 0;
        quint64 points = 0;
        quint64 unlocked_points = 0;
    };

    struct ListRow {
        QStringList title;
        QStringList description;
        qreal text_height = 0;
        /// Relative to the start of the list
        qreal top = 0;
        qreal height = 0;
    };

    /// Something that can be clicked, in the coordinates of the window.
    struct ClickTarget {
        QRectF rect;
        std::function<void(int direction)> action;
    };

    void Show(QWidget* target);
    void Hide();
    void CreateDevices();
    void PollButtons();
    std::array<bool, NumButtons> ReadButtons() const;
    void Press(Button button);
    void Confirm();
    void GoBack();

    /// Updates the list of games and selects one of them.
    void FindGames(quint64 title_id);
    void ShowGame(std::size_t index);
    void LoadAchievements();
    void ShowPage(Page page, std::size_t selected = 0);
    void ShowSet(std::size_t index);
    void ShowNextSection();
    void UpdateRows();

    std::vector<Row> MakeGameRows();
    std::vector<Row> MakeSettingsRows();
    std::vector<Row> MakeUnlockRows();
    std::vector<Row> MakeSetRows();
    std::vector<Row> MakeTrackerRows();
    std::vector<Row> MakeSoundFileRows();
    void AddSoundRows(std::vector<Row>& rows, bool is_set, Settings::Setting<bool>& enabled,
                      Settings::Setting<int>& volume);
    Settings::Setting<std::string>& GetSoundPath() const;
    void TestSound(bool is_set);
    /// Shows the file dialog in place of the menu.
    void ChooseSoundFile();

    std::size_t GetRowCount() const;
    qreal GetScale() const;
    void UpdateListLayout(qreal width);
    void UpdateScroll(qreal visible_height);
    void PaintAchievements(QPainter& painter, const QRectF& screen);
    void PaintTabs(QPainter& painter, const QRectF& area);
    void PaintEntry(QPainter& painter, const Entry& entry, const ListRow& row, const QRectF& rect,
                    bool is_selected) const;
    void PaintRows(QPainter& painter, const QRectF& screen);
    /// Draws hints that can be clicked, and returns where they end.
    qreal PaintHint(QPainter& painter, QPointF position, const QString& text, Button button);
    void AddTarget(const QPainter& painter, const QRectF& rect,
                   std::function<void(int direction)> action);

    Achievements::AchievementEngine& engine;
    IconProvider icon_provider;
    PreviewDismisser dismiss_preview;
    AchievementSound& unlock_sound;
    AchievementSound& set_completed_sound;

    bool is_open = false;
    Page page = Page::Achievements;
    std::size_t selected = 0;
    std::vector<Row> rows;
    bool is_confirming = false;
    QString notice;

    /// Only used without a running game.
    bool has_running_game = false;
    GameProvider game_provider;
    GameLoader game_loader;
    std::vector<AchievementGame> games;
    std::size_t current_game = 0;

    QPixmap game_icon;
    QString game;
    /// Shown instead of the list.
    QString message;
    bool is_tracking = false;
    std::vector<Set> sets;
    std::vector<Achievements::PatchInfo> patches;
    std::size_t current_set = 0;
    std::size_t selected_entry = 0;
    /// The page to go back to from the settings. The settings themselves if they were opened first.
    Page settings_origin = Page::Achievements;
    std::set<std::size_t> opened_entries;
    bool is_set_sound = false;
    bool is_choosing_file = false;

    std::vector<ListRow> list_rows;
    qreal list_height = 0;
    qreal scroll = 0;
    qreal row_scroll = 0;
    std::vector<ClickTarget> targets;

    std::array<std::unique_ptr<Input::ButtonDevice>, NumButtons> buttons;
    std::unique_ptr<Input::AnalogDevice> circle_pad;
    std::array<bool, NumButtons> held{};
    Button repeated = NumButtons;
    QElapsedTimer held_time;
    int repeat_after = 0;
    QElapsedTimer closing_time;
    QTimer input_timer;
};
