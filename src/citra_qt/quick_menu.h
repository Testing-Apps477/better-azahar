// Copyright 2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <array>
#include <functional>
#include <memory>
#include <optional>
#include <vector>
#include <QElapsedTimer>
#include <QString>
#include <QTimer>
#include "citra_qt/achievement_overlay.h"
#include "citra_qt/state_slot_popup.h"
#include "core/frontend/input.h"

namespace Cheats {
class CheatBase;
class CheatEngine;
} // namespace Cheats

/// A menu on top of the emulated screens while the game is paused. It is used with the buttons of
/// the emulated console, the arrow keys, Enter and Escape, or the mouse.
class QuickMenu : public AchievementOverlay {
    Q_OBJECT

public:
    /// What to do after the menu was closed. The game continues, unless it is closed as well.
    enum class Action {
        Resume,
        SaveState,
        LoadState,
        TakeScreenshot,
        Restart,
        Stop,
    };

    /// What the menu needs from the window.
    struct Host {
        std::function<StateSlotInfo()> get_state_slot;
        std::function<void(int direction)> change_state_slot;
        std::function<void()> show_achievements;
        /// Applies the settings that were changed for the running game, and stores them.
        std::function<void()> apply_settings;
        std::function<bool()> is_fullscreen;
        std::function<void()> toggle_fullscreen;
        std::function<void(int percent)> set_volume;
        std::function<void()> toggle_mute;
        std::function<bool()> is_fast_forwarding;
        std::function<void(bool)> set_fast_forwarding;
    };

    QuickMenu(Host host, QWidget* parent);
    ~QuickMenu() override;

    /// The game has to be paused already. Opens where the menu was closed, unless that was
    /// forgotten.
    void Open(QWidget* target, const QString& game, Cheats::CheatEngine& cheat_engine,
              u64 title_id);

    /// Hides the menu. Closed is emitted once no button is pressed anymore, so that the game does
    /// not react to the one that closed the menu.
    void Close(Action action = Action::Resume);

    /// Hides the menu without emitting Closed.
    void Dismiss();

    /// The menu opens on its first page the next time.
    void ForgetPosition();

    /// Has to be called when the selected slot or its save state changed.
    void UpdateStateSlot();

    /// Has to be called when the controls changed. Buttons that are pressed at that time do not
    /// count.
    void ReloadButtons();

    bool IsOpen() const {
        return is_open;
    }

signals:
    void Closed(QuickMenu::Action action);

protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    bool eventFilter(QObject* object, QEvent* event) override;
    QRect GetArea(const QSize& target_size) const override;

private:
    enum class Page {
        Main,
        Graphics,
        Cheats,
        HiddenCheats,
        Files,
        LoadCheats,
        SoundAndSpeed,
    };

    enum Button { A, B, Up, Down, Left, Right, X, Y, NumButtons };

    struct Row {
        QString label;
        std::function<QString()> value;
        std::function<void(int direction)> change;
        std::function<void()> confirm;
        std::function<bool()> is_enabled;
        /// Takes the row out of the list. Done with X, or the button in the row.
        std::function<void()> hide;
        /// Deletes what the row stands for. Done with Y pressed twice, or the button in the row.
        std::function<void()> remove;
        /// Has to be confirmed twice.
        bool ask_first = false;
    };

    /// Where the menu was closed.
    struct Position {
        Page page = Page::Main;
        std::size_t selected = 0;
        QString selected_label;
        std::size_t first_visible = 0;
        std::size_t main_selected = 0;
    };

    /// Something that can be clicked, in the coordinates of the window.
    struct ClickTarget {
        QRectF rect;
        std::function<void(int direction)> action;
    };

    void Hide();
    void CreateDevices();
    void PollButtons();
    std::array<bool, NumButtons> ReadButtons() const;
    void Press(Button button);
    void Confirm(bool is_confirmed);
    void GoBack();
    void MoveSelection(int direction);
    void SelectEnabledRow();

    void ShowPage(Page page);
    /// Makes the rows of the page again after there are more or less of them.
    void UpdateRows();
    void SetRows();
    void RemoveCheat(const Cheats::CheatBase& cheat);
    void UpdateCheatRows();
    void SetCheatHidden(Cheats::CheatBase& cheat, bool is_hidden);
    void SelectRow(const QString& label);
    /// An empty path shows the drives and usual folders.
    void ShowFolder(const QString& path);
    void ShowParentFolder();
    void ReadCheats(const QString& path);
    void UseLoadedCheats(bool is_replacing);
    void StorePosition();
    void RestorePosition();

    std::vector<Row> MakeMainRows();
    std::vector<Row> MakeGraphicsRows();
    std::vector<Row> MakeCheatRows();
    std::vector<Row> MakeHiddenCheatRows();
    std::vector<Row> MakeFileRows();
    std::vector<Row> MakeLoadCheatsRows();
    std::vector<Row> MakeSoundRows();
    Row MakePageRow(const QString& label, Page target);
    Row MakeActionRow(const QString& label, Action action, bool ask_first = false);

    qreal GetScale() const;
    qreal GetMenuWidth() const;
    void PaintMenu(QPainter& painter, const QRectF& area);

    Host host;
    Cheats::CheatEngine* cheat_engine = nullptr;
    u64 title_id = 0;
    QString game;

    bool is_open = false;
    Action action_after_closing = Action::Resume;
    Page page = Page::Main;
    std::vector<Row> rows;
    std::size_t selected = 0;
    std::size_t first_visible = 0;
    std::size_t main_selected = 0;
    /// The button that has to be pressed again.
    Button confirming = NumButtons;
    bool has_changed_settings = false;
    bool has_changed_cheats = false;
    QString folder;
    QString loaded_file_name;
    std::vector<std::shared_ptr<Cheats::CheatBase>> loaded_cheats;
    /// Shown instead of the hint until the next button.
    QString message;
    std::optional<Position> position;
    StateSlotInfo state_slot;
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
