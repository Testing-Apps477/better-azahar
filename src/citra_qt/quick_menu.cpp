// Copyright 2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <cmath>
#include <functional>
#include <span>
#include <type_traits>
#include <utility>
#include <QApplication>
#include <QDir>
#include <QFileInfo>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QStandardPaths>
#include <QWheelEvent>
#include "citra_qt/achievement_theme.h"
#include "citra_qt/quick_menu.h"
#include "citra_qt/uisettings.h"
#include "citra_qt/util/util.h"
#include "common/settings.h"
#include "core/cheats/cheat_base.h"
#include "core/cheats/cheats.h"
#include "core/cheats/gateway_cheat.h"
#include "input_common/main.h"

using namespace AchievementTheme;

namespace {

constexpr int PollIntervalMs = 16;
constexpr int RepeatDelayMs = 380;
constexpr int RepeatIntervalMs = 85;
constexpr int MaxClosingMs = 1500;
constexpr float StickThreshold = 0.55f;

constexpr qreal MainWidth = 330;
constexpr qreal PageWidth = 430;
constexpr qreal SlotWidth = 210;
constexpr qreal Gap = 12;
constexpr qreal Edge = 18;
constexpr qreal RowHeight = 29;
constexpr int TitleSize = 20;
constexpr int RowSize = 16;
constexpr int HintSize = 13;

constexpr char LoadCheatsText[] = QT_TRANSLATE_NOOP("QuickMenu", "Load Cheat File");

QString OnOff(bool value) {
    return value ? QuickMenu::tr("On") : QuickMenu::tr("Off");
}

QString Percent(int value) {
    return QStringLiteral("%1 %").arg(value);
}

QString GetCheatName(const Cheats::CheatBase& cheat) {
    const QString name = QString::fromStdString(cheat.GetName());
    return name.isEmpty() ? QuickMenu::tr("Cheat without a name") : name;
}

/// Changes the setting for the running game only.
template <typename Type, bool ranged>
void SetForGame(Settings::SwitchableSetting<Type, ranged>& setting,
                const std::type_identity_t<Type>& value) {
    setting.SetGlobal(false);
    setting.SetValue(value);
}

template <typename Type>
using Choices = std::vector<std::pair<QString, Type>>;

} // namespace

QuickMenu::QuickMenu(Host host_, QWidget* parent)
    : AchievementOverlay(parent, true), host{std::move(host_)} {
    input_timer.setInterval(PollIntervalMs);
    connect(&input_timer, &QTimer::timeout, this, &QuickMenu::PollButtons);
}

QuickMenu::~QuickMenu() = default;

void QuickMenu::Open(QWidget* target, const QString& game_, Cheats::CheatEngine& cheat_engine_,
                     u64 title_id_) {
    game = game_;
    cheat_engine = &cheat_engine_;
    title_id = title_id_;
    state_slot = host.get_state_slot();
    is_open = true;
    closing_time.invalidate();
    main_selected = selected = 0;
    page = Page::Main;
    ShowPage(Page::Main);
    RestorePosition();

    // Buttons that are still pressed from opening it do not count
    ReloadButtons();
    input_timer.start();
    qApp->installEventFilter(this);
    ShowOver(target);
    raise();
}

void QuickMenu::Close(Action action) {
    if (!is_open) {
        return;
    }
    action_after_closing = action;
    Hide();
    closing_time.start();
}

void QuickMenu::Dismiss() {
    Hide();
    input_timer.stop();
}

void QuickMenu::Hide() {
    if (is_open) {
        StorePosition();
        if (std::exchange(has_changed_settings, false)) {
            host.apply_settings();
        }
        if (std::exchange(has_changed_cheats, false)) {
            cheat_engine->SaveCheatFile(title_id);
        }
    }
    is_open = false;
    qApp->removeEventFilter(this);
    HideOverlay();
}

void QuickMenu::ForgetPosition() {
    position.reset();
}

void QuickMenu::StorePosition() {
    position = Position{
        .page = page,
        .selected = selected,
        .selected_label = selected < rows.size() ? rows[selected].label : QString(),
        .first_visible = first_visible,
        .main_selected = page == Page::Main ? selected : main_selected,
    };
}

// Expects the main page to be shown
void QuickMenu::RestorePosition() {
    if (!position) {
        return;
    }
    selected = std::min(position->main_selected, rows.size() - 1);
    if (position->page != Page::Main) {
        ShowPage(position->page);
    }
    first_visible = position->first_visible;
    if (rows.empty()) {
        return;
    }
    // The rows may have changed, for example because cheats were added in the main window
    selected = std::min(position->selected, rows.size() - 1);
    if (rows[selected].label != position->selected_label) {
        const auto it = std::ranges::find(rows, position->selected_label, &Row::label);
        if (it != rows.end()) {
            selected = it - rows.begin();
        }
    }
    SelectEnabledRow();
}

void QuickMenu::UpdateStateSlot() {
    if (is_open) {
        state_slot = host.get_state_slot();
        SelectEnabledRow();
        update();
    }
}

QRect QuickMenu::GetArea(const QSize& size) const {
    return QRect(QPoint(0, 0), size);
}

// Input

void QuickMenu::ReloadButtons() {
    if (!is_open) {
        return;
    }
    CreateDevices();
    held = ReadButtons();
    repeated = NumButtons;
}

void QuickMenu::CreateDevices() {
    using namespace Settings::NativeButton;
    constexpr std::array sources{Values::A,    Values::B,     Values::Up, Values::Down,
                                 Values::Left, Values::Right, Values::X,  Values::Y};
    const auto& profile = Settings::values.current_input_profile;
    for (std::size_t i = 0; i < buttons.size(); ++i) {
        buttons[i] = Input::CreateDevice<Input::ButtonDevice>(profile.buttons[sources[i]]);
    }
    circle_pad = Input::CreateDevice<Input::AnalogDevice>(
        profile.analogs[Settings::NativeAnalog::CirclePad]);
}

std::array<bool, QuickMenu::NumButtons> QuickMenu::ReadButtons() const {
    std::array<bool, NumButtons> state{};
    for (std::size_t i = 0; i < buttons.size(); ++i) {
        state[i] = buttons[i] && buttons[i]->GetStatus();
    }
    if (circle_pad) {
        const auto [x, y] = circle_pad->GetStatus();
        state[Up] |= y > StickThreshold;
        state[Down] |= y < -StickThreshold;
        state[Left] |= x < -StickThreshold;
        state[Right] |= x > StickThreshold;
    }
    return state;
}

void QuickMenu::PollButtons() {
    const auto state = ReadButtons();
    if (!is_open) {
        if (std::ranges::none_of(state, std::identity{}) ||
            closing_time.elapsed() >= MaxClosingMs) {
            input_timer.stop();
            emit Closed(action_after_closing);
        }
        return;
    }
    const auto previous = std::exchange(held, state);
    for (int i = 0; i < NumButtons && is_open; ++i) {
        const auto button = static_cast<Button>(i);
        const bool can_repeat = button >= Up && button <= Right;
        if (state[i] && !previous[i]) {
            repeated = can_repeat ? button : NumButtons;
            repeat_after = RepeatDelayMs;
            held_time.start();
            Press(button);
        } else if (!state[i] && repeated == button) {
            repeated = NumButtons;
        }
    }
    if (is_open && repeated != NumButtons && held_time.elapsed() >= repeat_after) {
        repeat_after = RepeatIntervalMs;
        held_time.start();
        Press(repeated);
    }
}

bool QuickMenu::eventFilter(QObject* object, QEvent* event) {
    if (!is_open ||
        (event->type() != QEvent::KeyPress && event->type() != QEvent::ShortcutOverride) ||
        !Target() || QApplication::activeModalWidget() || QApplication::activePopupWidget() ||
        QApplication::activeWindow() != Target()->window()) {
        return AchievementOverlay::eventFilter(object, event);
    }
    const auto* key_event = static_cast<QKeyEvent*>(event);
    if ((key_event->modifiers() & ~Qt::KeypadModifier) != Qt::NoModifier) {
        return AchievementOverlay::eventFilter(object, event);
    }
    Button button = NumButtons;
    switch (key_event->key()) {
    case Qt::Key_Up:
        button = Up;
        break;
    case Qt::Key_Down:
        button = Down;
        break;
    case Qt::Key_Left:
        button = Left;
        break;
    case Qt::Key_Right:
        button = Right;
        break;
    case Qt::Key_Return:
    case Qt::Key_Enter:
        button = A;
        break;
    case Qt::Key_Escape:
    case Qt::Key_Backspace:
        button = B;
        break;
    case Qt::Key_Delete:
        button = Y;
        break;
    default:
        // Keys that are set as buttons of the console go through the devices
        return AchievementOverlay::eventFilter(object, event);
    }
    event->accept();
    // Accepting the override turns off shortcuts such as leaving fullscreen, the press follows
    if (event->type() == QEvent::KeyPress &&
        (!key_event->isAutoRepeat() || (button >= Up && button <= Right))) {
        Press(button);
    }
    return true;
}

void QuickMenu::mousePressEvent(QMouseEvent* event) {
    // Copied, as the action can replace the targets
    const auto it = std::ranges::find_if(
        targets, [&](const ClickTarget& entry) { return entry.rect.contains(event->position()); });
    if (it != targets.end()) {
        const auto action = it->action;
        action(event->button() == Qt::RightButton ? -1 : 1);
    }
    event->accept();
}

void QuickMenu::wheelEvent(QWheelEvent* event) {
    if (event->angleDelta().y() != 0) {
        Press(event->angleDelta().y() > 0 ? Up : Down);
    }
    event->accept();
}

void QuickMenu::MoveSelection(int direction) {
    const std::size_t count = rows.size();
    for (std::size_t i = 0; i < count; ++i) {
        selected = (selected + count + direction) % count;
        if (!rows[selected].is_enabled || rows[selected].is_enabled()) {
            return;
        }
    }
}

void QuickMenu::SelectEnabledRow() {
    if (selected < rows.size() && rows[selected].is_enabled && !rows[selected].is_enabled()) {
        MoveSelection(-1);
    }
}

void QuickMenu::Press(Button button) {
    const Button was_confirming = std::exchange(confirming, NumButtons);
    message.clear();
    switch (button) {
    case Up:
        MoveSelection(-1);
        break;
    case Down:
        MoveSelection(1);
        break;
    case Left:
    case Right:
        if (selected < rows.size() && rows[selected].change) {
            // Copied, as the action can replace the rows
            const auto change = rows[selected].change;
            change(button == Left ? -1 : 1);
        }
        break;
    case A:
        Confirm(was_confirming == A);
        break;
    case B:
        if (was_confirming == NumButtons) {
            GoBack();
        }
        break;
    case X:
        if (selected < rows.size() && rows[selected].hide) {
            const auto hide = rows[selected].hide;
            hide();
        }
        break;
    case Y:
        if (selected < rows.size() && rows[selected].remove) {
            if (was_confirming == Y) {
                const auto remove = rows[selected].remove;
                remove();
            } else {
                confirming = Y;
            }
        }
        break;
    case NumButtons:
        break;
    }
    update();
}

void QuickMenu::Confirm(bool is_confirmed) {
    if (selected >= rows.size()) {
        return;
    }
    // Copied, as the action can replace the rows
    const Row row = rows[selected];
    if (row.is_enabled && !row.is_enabled()) {
        return;
    }
    if (row.ask_first && !is_confirmed) {
        confirming = A;
        return;
    }
    if (row.confirm) {
        row.confirm();
    }
}

void QuickMenu::GoBack() {
    if (page == Page::Main) {
        Close();
    } else if (page == Page::HiddenCheats) {
        ShowPage(Page::Cheats);
        // The row that it was opened with, unless there are no hidden cheats anymore
        selected = rows.size() - 1;
        update();
    } else if (page == Page::Files) {
        ShowParentFolder();
    } else if (page == Page::LoadCheats) {
        ShowPage(Page::Files);
        SelectRow(loaded_file_name);
    } else {
        ShowPage(Page::Main);
    }
}

void QuickMenu::SelectRow(const QString& label) {
    const auto it = std::ranges::find(rows, label, &Row::label);
    if (it != rows.end()) {
        selected = it - rows.begin();
    }
    update();
}

// Pages

void QuickMenu::ShowPage(Page page_) {
    if (page == Page::Main) {
        main_selected = selected;
    }
    page = page_;
    selected = 0;
    first_visible = 0;
    confirming = NumButtons;
    SetRows();
    if (page == Page::Main) {
        selected = std::min(main_selected, rows.size() - 1);
    }
    SelectEnabledRow();
    update();
}

void QuickMenu::UpdateRows() {
    confirming = NumButtons;
    SetRows();
    selected = rows.empty() ? 0 : std::min(selected, rows.size() - 1);
    SelectEnabledRow();
    update();
}

void QuickMenu::SetRows() {
    switch (page) {
    case Page::Main:
        rows = MakeMainRows();
        break;
    case Page::Graphics:
        rows = MakeGraphicsRows();
        break;
    case Page::Cheats:
        rows = MakeCheatRows();
        break;
    case Page::HiddenCheats:
        rows = MakeHiddenCheatRows();
        break;
    case Page::Files:
        rows = MakeFileRows();
        break;
    case Page::LoadCheats:
        rows = MakeLoadCheatsRows();
        break;
    case Page::SoundAndSpeed:
        rows = MakeSoundRows();
        break;
    }
}

QuickMenu::Row QuickMenu::MakePageRow(const QString& label, Page target) {
    return {
        .label = label,
        .value = [] { return QStringLiteral(">"); },
        .confirm = [this, target] { ShowPage(target); },
    };
}

QuickMenu::Row QuickMenu::MakeActionRow(const QString& label, Action action, bool ask_first) {
    return {
        .label = label,
        .confirm = [this, action] { Close(action); },
        .ask_first = ask_first,
    };
}

std::vector<QuickMenu::Row> QuickMenu::MakeMainRows() {
    std::vector<Row> result;
    result.push_back(MakeActionRow(tr("Resume"), Action::Resume));
    result.push_back({
        .label = tr("State Slot"),
        .value =
            [this] {
                return state_slot.is_used ? QString::number(state_slot.slot)
                                          : tr("%1 (empty)").arg(state_slot.slot);
            },
        .change = [this](int direction) { host.change_state_slot(direction); },
    });
    result.push_back(MakeActionRow(tr("Save State"), Action::SaveState));
    result.push_back(MakeActionRow(tr("Load State"), Action::LoadState));
    result.back().is_enabled = [this] { return state_slot.is_used; };
    result.push_back({
        .label = tr("Achievements"),
        .value = [] { return QStringLiteral(">"); },
        .confirm = [this] { host.show_achievements(); },
    });
    result.push_back(MakePageRow(tr("Graphics"), Page::Graphics));
    result.push_back(MakePageRow(tr("Cheats"), Page::Cheats));
    result.push_back(MakePageRow(tr("Sound and Speed"), Page::SoundAndSpeed));
    result.push_back(MakeActionRow(tr("Take Screenshot"), Action::TakeScreenshot));
    result.push_back({
        .label = tr("Fullscreen"),
        .value = [this] { return OnOff(host.is_fullscreen()); },
        .change = [this](int) { host.toggle_fullscreen(); },
        .confirm = [this] { host.toggle_fullscreen(); },
    });
    result.push_back(MakeActionRow(tr("Restart Game"), Action::Restart, true));
    result.push_back(MakeActionRow(tr("Close Game"), Action::Stop, true));
    return result;
}

std::vector<QuickMenu::Row> QuickMenu::MakeGraphicsRows() {
    auto& values = Settings::values;
    std::vector<Row> result;
    const auto add_toggle = [&](const QString& label, Settings::SwitchableSetting<bool>& setting) {
        const auto toggle = [this, &setting] {
            SetForGame(setting, !setting.GetValue());
            has_changed_settings = true;
        };
        result.push_back({
            .label = label,
            .value = [&setting] { return OnOff(setting.GetValue()); },
            .change = [toggle](int) { toggle(); },
            .confirm = toggle,
        });
    };
    const auto add_choice = [&]<typename Type>(const QString& label,
                                               Settings::SwitchableSetting<Type>& setting,
                                               const Choices<Type>& choices) {
        const auto find = [&setting, choices] {
            return static_cast<int>(
                std::ranges::find(choices, setting.GetValue(), &std::pair<QString, Type>::second) -
                choices.begin());
        };
        const int count = static_cast<int>(choices.size());
        result.push_back({
            .label = label,
            .value =
                [find, choices, count] {
                    const int index = find();
                    return index == count ? QuickMenu::tr("Other") : choices[index].first;
                },
            .change =
                [this, find, choices, count, &setting](int direction) {
                    const int index = find();
                    const int next = index == count ? 0 : (index + count + direction) % count;
                    SetForGame(setting, choices[next].second);
                    has_changed_settings = true;
                },
        });
    };

    result.push_back({
        .label = tr("Internal Resolution"),
        .value =
            [&values] {
                const u32 factor = values.resolution_factor.GetValue();
                return factor == 0 ? tr("Window Size") : tr("%1x").arg(factor);
            },
        .change =
            [this, &values](int direction) {
                constexpr int MaxFactor = 10;
                const int factor = static_cast<int>(values.resolution_factor.GetValue());
                SetForGame(values.resolution_factor,
                           static_cast<u32>(
                               std::clamp(factor + direction, 0, std::max(factor, MaxFactor))));
                has_changed_settings = true;
            },
        .is_enabled =
            [] { return Settings::GetWorkingGraphicsAPI() != Settings::GraphicsAPI::Software; },
    });
    using Settings::LayoutOption;
    add_choice(tr("Screen Layout"), values.layout_option,
               Choices<LayoutOption>{
                   {tr("Default"), LayoutOption::Default},
                   {tr("Single Screen"), LayoutOption::SingleScreen},
                   {tr("Large Screen"), LayoutOption::LargeScreen},
                   {tr("Side by Side"), LayoutOption::SideScreen},
                   {tr("Separate Windows"), LayoutOption::SeparateWindows},
                   {tr("Hybrid Screen"), LayoutOption::HybridScreen},
                   {tr("Custom Layout"), LayoutOption::CustomLayout},
               });
    using Settings::SmallScreenPosition;
    add_choice(tr("Small Screen"), values.small_screen_position,
               Choices<SmallScreenPosition>{
                   {tr("Top Right"), SmallScreenPosition::TopRight},
                   {tr("Middle Right"), SmallScreenPosition::MiddleRight},
                   {tr("Bottom Right"), SmallScreenPosition::BottomRight},
                   {tr("Below"), SmallScreenPosition::BelowLarge},
                   {tr("Bottom Left"), SmallScreenPosition::BottomLeft},
                   {tr("Middle Left"), SmallScreenPosition::MiddleLeft},
                   {tr("Top Left"), SmallScreenPosition::TopLeft},
                   {tr("Above"), SmallScreenPosition::AboveLarge},
               });
    result.back().is_enabled = [&values] {
        return values.layout_option.GetValue() == LayoutOption::LargeScreen;
    };
    add_toggle(tr("Swap Screens"), values.swap_screen);
    using Settings::TextureFilter;
    add_choice(tr("Texture Filter"), values.texture_filter,
               Choices<TextureFilter>{
                   {tr("None"), TextureFilter::NoFilter},
                   {QStringLiteral("Anime4K"), TextureFilter::Anime4K},
                   {QStringLiteral("Bicubic"), TextureFilter::Bicubic},
                   {QStringLiteral("ScaleForce"), TextureFilter::ScaleForce},
                   {QStringLiteral("xBRZ"), TextureFilter::xBRZ},
                   {QStringLiteral("MMPX"), TextureFilter::MMPX},
               });
    add_toggle(tr("Linear Filtering"), values.filter_mode);
    add_toggle(tr("Integer Scaling"), values.use_integer_scaling);
    add_toggle(tr("Custom Textures"), values.custom_textures);

    // Everything above
    const auto for_all = [&values](const auto& function) {
        function(values.resolution_factor);
        function(values.layout_option);
        function(values.small_screen_position);
        function(values.swap_screen);
        function(values.texture_filter);
        function(values.filter_mode);
        function(values.use_integer_scaling);
        function(values.custom_textures);
    };
    result.push_back({
        .label = tr("Use General Settings"),
        .confirm =
            [this, for_all] {
                for_all([](auto& setting) { setting.SetGlobal(true); });
                has_changed_settings = true;
                SelectEnabledRow();
            },
        .is_enabled =
            [for_all] {
                bool has_own = false;
                for_all([&has_own](const auto& setting) { has_own |= !setting.UsingGlobal(); });
                return has_own;
            },
        .ask_first = true,
    });
    return result;
}

std::vector<QuickMenu::Row> QuickMenu::MakeCheatRows() {
    std::vector<Row> result;
    std::size_t hidden_count = 0;
    for (const auto& cheat : cheat_engine->GetCheats()) {
        if (cheat->IsHidden()) {
            ++hidden_count;
            continue;
        }
        const auto toggle = [this, cheat] {
            cheat->SetEnabled(!cheat->IsEnabled());
            has_changed_cheats = true;
        };
        result.push_back({
            .label = GetCheatName(*cheat),
            .value = [cheat] { return OnOff(cheat->IsEnabled()); },
            .change = [toggle](int) { toggle(); },
            .confirm = toggle,
            .hide = [this, cheat] { SetCheatHidden(*cheat, true); },
            .remove = [this, cheat] { RemoveCheat(*cheat); },
        });
    }
    result.push_back({
        .label = tr(LoadCheatsText),
        .value = [] { return QStringLiteral(">"); },
        .confirm =
            [this] {
                const QString& last = UISettings::values.cheat_file_path;
                ShowFolder(QFileInfo(last).isDir() ? last : QString());
            },
    });
    if (hidden_count != 0) {
        result.push_back(
            MakePageRow(tr("Hidden Cheats (%1)").arg(hidden_count), Page::HiddenCheats));
    }
    return result;
}

std::vector<QuickMenu::Row> QuickMenu::MakeHiddenCheatRows() {
    std::vector<Row> result;
    for (const auto& cheat : cheat_engine->GetCheats()) {
        if (cheat->IsHidden()) {
            result.push_back({
                .label = GetCheatName(*cheat),
                .value = [cheat] { return OnOff(cheat->IsEnabled()); },
                .confirm = [this, cheat] { SetCheatHidden(*cheat, false); },
                .remove = [this, cheat] { RemoveCheat(*cheat); },
            });
        }
    }
    return result;
}

void QuickMenu::SetCheatHidden(Cheats::CheatBase& cheat, bool is_hidden) {
    cheat.SetHidden(is_hidden);
    UpdateCheatRows();
}

void QuickMenu::RemoveCheat(const Cheats::CheatBase& cheat) {
    const auto cheats = cheat_engine->GetCheats();
    const auto it = std::ranges::find(cheats, &cheat, &std::shared_ptr<Cheats::CheatBase>::get);
    if (it != cheats.end()) {
        cheat_engine->RemoveCheat(it - cheats.begin());
    }
    UpdateCheatRows();
}

void QuickMenu::UpdateCheatRows() {
    has_changed_cheats = true;
    UpdateRows();
    if (rows.empty()) {
        // There are no hidden ones left
        GoBack();
    }
}

std::vector<QuickMenu::Row> QuickMenu::MakeFileRows() {
    std::vector<Row> result;
    const auto add_folder = [&](const QString& label, const QString& path) {
        result.push_back({
            .label = label,
            .value = [] { return QStringLiteral(">"); },
            .confirm = [this, path] { ShowFolder(path); },
        });
    };
    if (folder.isEmpty()) {
        const std::array<std::pair<QStandardPaths::StandardLocation, QString>, 3> locations{{
            {QStandardPaths::DownloadLocation, tr("Downloads")},
            {QStandardPaths::DesktopLocation, tr("Desktop")},
            {QStandardPaths::DocumentsLocation, tr("Documents")},
        }};
        for (const auto& [location, name] : locations) {
            const QString path = QStandardPaths::writableLocation(location);
            if (QFileInfo(path).isDir()) {
                add_folder(name, path);
            }
        }
        for (const auto& drive : QDir::drives()) {
            add_folder(QDir::toNativeSeparators(drive.absoluteFilePath()),
                       drive.absoluteFilePath());
        }
        return result;
    }
    const auto entries = QDir(folder).entryInfoList(
        {QStringLiteral("*.txt")}, QDir::AllDirs | QDir::Files | QDir::NoDotAndDotDot,
        QDir::DirsFirst | QDir::Name | QDir::IgnoreCase | QDir::LocaleAware);
    for (const auto& entry : entries) {
        if (entry.isDir()) {
            add_folder(entry.fileName(), entry.absoluteFilePath());
        } else {
            result.push_back({
                .label = entry.fileName(),
                .value = [size = ReadableByteSize(entry.size())] { return size; },
                .confirm = [this, path = entry.absoluteFilePath()] { ReadCheats(path); },
            });
        }
    }
    return result;
}

void QuickMenu::ShowFolder(const QString& path) {
    folder = path;
    ShowPage(Page::Files);
}

void QuickMenu::ShowParentFolder() {
    if (folder.isEmpty()) {
        ShowPage(Page::Cheats);
        SelectRow(tr(LoadCheatsText));
        return;
    }
    const QFileInfo child(folder);
    // Empty for a drive, which shows the list of drives and usual folders
    ShowFolder(child.isRoot() ? QString() : child.absolutePath());
    SelectRow(child.isRoot() ? QDir::toNativeSeparators(child.absoluteFilePath())
                             : child.fileName());
}

void QuickMenu::ReadCheats(const QString& path) {
    loaded_cheats = Cheats::GatewayCheat::ImportFile(path.toStdString());
    loaded_file_name = QFileInfo(path).fileName();
    if (loaded_cheats.empty()) {
        message = tr("There are no cheats in this file.");
        return;
    }
    UISettings::values.cheat_file_path = QFileInfo(path).absolutePath();
    if (cheat_engine->GetCheats().empty()) {
        UseLoadedCheats(true);
    } else {
        ShowPage(Page::LoadCheats);
    }
}

std::vector<QuickMenu::Row> QuickMenu::MakeLoadCheatsRows() {
    std::vector<Row> result;
    result.push_back({
        .label = tr("Add to the Cheats of This Game"),
        .confirm = [this] { UseLoadedCheats(false); },
    });
    result.push_back({
        .label = tr("Replace the Cheats of This Game"),
        .confirm = [this] { UseLoadedCheats(true); },
        .ask_first = true,
    });
    return result;
}

void QuickMenu::UseLoadedCheats(bool is_replacing) {
    auto cheats = std::exchange(loaded_cheats, {});
    std::size_t count = cheats.size();
    // The first new one gets selected
    std::size_t first_new = 0;
    if (is_replacing) {
        cheat_engine->SetCheats(std::move(cheats));
    } else {
        first_new = std::ranges::count_if(cheat_engine->GetCheats(),
                                          [](const auto& cheat) { return !cheat->IsHidden(); });
        count = cheat_engine->AddNewCheats(cheats);
    }
    has_changed_cheats = true;
    ShowPage(Page::Cheats);
    if (count != 0) {
        selected = std::min(first_new, rows.size() - 1);
        message = tr("Cheats loaded: %1").arg(count);
    } else {
        message = tr("All of these cheats were already there.");
    }
}

std::vector<QuickMenu::Row> QuickMenu::MakeSoundRows() {
    auto& values = Settings::values;
    std::vector<Row> result;
    result.push_back({
        .label = tr("Volume"),
        .value = [&values] { return Percent(std::lround(values.volume.GetValue() * 100)); },
        .change =
            [this, &values](int direction) {
                const int volume = static_cast<int>(std::lround(values.volume.GetValue() * 100));
                host.set_volume(std::clamp(volume + direction * 5, 0, 100));
            },
    });
    result.push_back({
        .label = tr("Mute"),
        .value = [&values] { return OnOff(values.audio_muted); },
        .change = [this](int) { host.toggle_mute(); },
        .confirm = [this] { host.toggle_mute(); },
    });
    const auto toggle_speed = [this] { host.set_fast_forwarding(!host.is_fast_forwarding()); };
    result.push_back({
        .label = tr("Fast Forward"),
        .value = [this] { return OnOff(host.is_fast_forwarding()); },
        .change = [toggle_speed](int) { toggle_speed(); },
        .confirm = toggle_speed,
    });
    result.push_back({
        .label = tr("Fast Forward Speed"),
        .value =
            [&values] {
                const int limit = static_cast<int>(std::lround(values.turbo_limit.GetValue()));
                return limit == 0 ? tr("No Limit") : Percent(limit);
            },
        .change =
            [this, &values](int direction) {
                // There is no limit after the highest one
                constexpr int Step = 25;
                constexpr int Maximum = 1000;
                const int limit = static_cast<int>(std::lround(values.turbo_limit.GetValue()));
                const int next = (limit == 0 ? Maximum + Step : limit) + direction * Step;
                values.turbo_limit = next > Maximum ? 0 : std::max(next, Step);
                host.set_fast_forwarding(host.is_fast_forwarding());
            },
    });
    return result;
}

// Painting

qreal QuickMenu::GetMenuWidth() const {
    return page == Page::Main ? MainWidth : PageWidth;
}

qreal QuickMenu::GetScale() const {
    // The same for all pages, so that the text does not change its size
    return std::min(std::max(height() / 720.0 * 1.3, 0.8),
                    width() / (MainWidth + Gap + SlotWidth + 24));
}

void QuickMenu::paintEvent(QPaintEvent*) {
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    painter.fillRect(rect(), QColor(0, 0, 0, 110));
    const qreal scale = GetScale();
    painter.scale(scale, scale);
    targets.clear();
    PaintMenu(painter, QRectF(QPointF(0, 0), QSizeF(size()) / scale));
}

void QuickMenu::PaintMenu(QPainter& painter, const QRectF& screen) {
    QString title;
    QString hint;
    switch (page) {
    case Page::Main:
        title = game.isEmpty() ? tr("Quick Menu") : game;
        break;
    case Page::Graphics:
        title = tr("Graphics");
        hint = tr("For this game only. Shows when you resume.");
        break;
    case Page::Cheats:
        title = tr("Cheats");
        if (selected < rows.size() && rows[selected].hide) {
            hint = tr("A: Change   X: Hide   Y: Delete");
        }
        break;
    case Page::HiddenCheats:
        title = tr("Hidden Cheats");
        hint = tr("A: Show Again   Y: Delete");
        break;
    case Page::Files:
        title = folder.isEmpty()             ? tr(LoadCheatsText)
                : QFileInfo(folder).isRoot() ? QDir::toNativeSeparators(folder)
                                             : QFileInfo(folder).fileName();
        hint = rows.empty() ? tr("No folders or text files here.") : QString();
        break;
    case Page::LoadCheats:
        title = loaded_file_name;
        hint = tr("Cheats in the file: %1. In the game: %2.")
                   .arg(loaded_cheats.size())
                   .arg(cheat_engine->GetCheats().size());
        break;
    case Page::SoundAndSpeed:
        title = tr("Sound and Speed");
        break;
    }
    if (!message.isEmpty()) {
        hint = message;
    } else if (hint.isEmpty() && selected < rows.size()) {
        const auto& row = rows[selected];
        hint = !row.change   ? tr("A: Select")
               : row.confirm ? tr("A: Change")
                             : tr("Left / Right: Change");
    }

    const QFont title_font = TitleFont(TitleSize);
    const QFont row_font = TextFont(RowSize);
    const QFont hint_font = TextFont(HintSize);
    const qreal frame_height = 2 * Edge + LineHeight(title_font) + 10 + 10 + LineHeight(hint_font);
    // Whole rows only
    const auto room = static_cast<std::size_t>(
        std::max(std::floor((screen.height() - 28 - frame_height) / RowHeight), 1.0));
    const std::size_t visible_rows = std::min(room, rows.size());
    const qreal menu_width = GetMenuWidth();
    const qreal full_width = menu_width + (page == Page::Main ? Gap + SlotWidth : 0);
    const qreal menu_height = frame_height + visible_rows * RowHeight;
    const QRectF panel(screen.center().x() - full_width / 2, screen.center().y() - menu_height / 2,
                       menu_width, menu_height);
    DrawPanel(painter, panel, Outline, 0.97, 1.5, 16);
    if (page == Page::Main) {
        DrawStateSlot(painter,
                      QRectF(panel.right() + Gap, panel.top(), SlotWidth,
                             GetStateSlotHeight(SlotWidth, state_slot)),
                      tr("State Slot %1").arg(state_slot.slot), state_slot);
    }

    const qreal left = panel.left() + Edge;
    const qreal right = panel.right() - Edge;
    const auto draw_separator = [&](qreal position) {
        painter.setPen(QPen(CardLine, 1));
        painter.drawLine(QPointF(left, position), QPointF(right, position));
    };
    const auto add_target = [&](const QRectF& rect, std::function<void(int)> action) {
        targets.push_back({painter.transform().mapRect(rect), std::move(action)});
    };
    qreal y = panel.top() + Edge;
    DrawLine(painter, title_font, {left, y}, Text, Shorten(title_font, title, right - left));
    y += LineHeight(title_font) + 5;
    draw_separator(y);
    y += 5;

    const qreal rows_top = y;
    if (visible_rows > 0) {
        first_visible = std::min(first_visible, selected);
        first_visible = std::max(first_visible + visible_rows, selected + 1) - visible_rows;
        first_visible = std::min(first_visible, rows.size() - visible_rows);
    }
    for (std::size_t i = first_visible; i < first_visible + visible_rows; ++i) {
        const auto& row = rows[i];
        const QRectF rect(left - 9, y, right - left + 18, RowHeight);
        const bool is_selected = i == selected;
        if (is_selected) {
            DrawBox(painter, rect, Accent, {}, 0, 6);
        }
        const bool is_enabled = !row.is_enabled || row.is_enabled();
        const QColor color = !is_enabled   ? (is_selected ? CardLine : Disabled)
                             : is_selected ? Ink
                                           : Text;
        const qreal text_y = y + (RowHeight - LineHeight(row_font)) / 2;
        const QString value =
            Shorten(row_font, row.value ? row.value() : QString(), (right - left) * 0.6);
        const qreal value_width = TextWidth(row_font, value);
        // At the same place in all rows, whatever their value is
        qreal label_end = row.remove ? right - 44 : right - value_width - 14;
        const auto draw_button = [&](const QString& text, Button button) {
            const qreal width = TextWidth(hint_font, text) + 16;
            const QRectF button_rect(label_end - width, y + 4, width, RowHeight - 8);
            DrawBox(painter, button_rect, Qt::transparent, is_selected ? Ink : CardLine, 1, 5);
            DrawCenteredLine(painter, hint_font, button_rect.center().x(),
                             y + (RowHeight - LineHeight(hint_font)) / 2,
                             is_selected ? Ink : TextSoft, text);
            // Before the row, as the first one that fits is used
            add_target(button_rect, [this, i, button](int) {
                if (selected != i) {
                    confirming = NumButtons;
                    selected = i;
                }
                Press(button);
            });
            label_end -= width + 6;
        };
        if (row.remove) {
            draw_button(tr("Delete"), Y);
        }
        if (row.hide) {
            draw_button(tr("Hide"), X);
        }
        const QString label = !is_selected || confirming == NumButtons ? row.label
                              : confirming == Y ? tr("Press Y to delete: %1").arg(row.label)
                                                : tr("Press A again: %1").arg(row.label);
        DrawLine(painter, row_font, {left, text_y}, color,
                 Shorten(row_font, label, label_end - left));
        DrawLine(painter, row_font, {right - value_width, text_y}, color, value);
        if (is_enabled) {
            add_target(rect, [this, i](int direction) {
                if (selected != i) {
                    confirming = NumButtons;
                    selected = i;
                }
                Press(!rows[i].change ? A : direction < 0 ? Left : Right);
            });
        }
        y += RowHeight;
    }
    if (visible_rows < rows.size()) {
        const QRectF track(panel.right() - 6, rows_top, 3, y - rows_top);
        DrawBox(painter, track, Track, {}, 0, 1.5);
        const qreal bar = track.height() * visible_rows / rows.size();
        const qreal bar_top = track.top() + track.height() * first_visible / rows.size();
        DrawBox(painter, QRectF(track.left(), bar_top, 3, bar), Outline, {}, 0, 1.5);
    }

    y += 5;
    draw_separator(y);
    y += 5;
    const QString back = page == Page::Main ? tr("B: Resume") : tr("B: Back");
    const QRectF back_rect(right - TextWidth(hint_font, back), y, TextWidth(hint_font, back),
                           LineHeight(hint_font));
    DrawLine(painter, hint_font, back_rect.topLeft(), TextSoft, back);
    add_target(back_rect.adjusted(-6, -6, 6, 6), [this](int) { Press(B); });
    DrawLine(painter, hint_font, {left, y}, TextSoft,
             Shorten(hint_font, hint, back_rect.left() - left - 12));
}
