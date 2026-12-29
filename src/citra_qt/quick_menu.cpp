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
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QWheelEvent>
#include "citra_qt/achievement_theme.h"
#include "citra_qt/quick_menu.h"
#include "common/settings.h"
#include "core/cheats/cheat_base.h"
#include "core/cheats/cheats.h"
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

QString OnOff(bool value) {
    return value ? QuickMenu::tr("On") : QuickMenu::tr("Off");
}

QString Percent(int value) {
    return QStringLiteral("%1 %").arg(value);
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
    default:
        // Keys that are set as buttons of the console go through the devices
        return AchievementOverlay::eventFilter(object, event);
    }
    event->accept();
    // Accepting the override turns off shortcuts such as leaving fullscreen, the press follows
    if (event->type() == QEvent::KeyPress && (!key_event->isAutoRepeat() || button >= Up)) {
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
    const bool was_confirming = std::exchange(is_confirming, false);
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
        is_confirming = was_confirming;
        Confirm();
        break;
    case B:
        if (!was_confirming) {
            GoBack();
        }
        break;
    case X:
    case Y:
    case NumButtons:
        break;
    }
    update();
}

void QuickMenu::Confirm() {
    if (selected >= rows.size()) {
        return;
    }
    // Copied, as the action can replace the rows
    const Row row = rows[selected];
    if (row.is_enabled && !row.is_enabled()) {
        return;
    }
    if (row.ask_first && !is_confirming) {
        is_confirming = true;
        return;
    }
    is_confirming = false;
    if (row.confirm) {
        row.confirm();
    }
}

void QuickMenu::GoBack() {
    if (page == Page::Main) {
        Close();
    } else {
        ShowPage(Page::Main);
    }
}

// Pages

void QuickMenu::ShowPage(Page page_) {
    if (page == Page::Main) {
        main_selected = selected;
    }
    page = page_;
    selected = 0;
    first_visible = 0;
    is_confirming = false;
    switch (page) {
    case Page::Main:
        rows = MakeMainRows();
        selected = std::min(main_selected, rows.size() - 1);
        break;
    case Page::Graphics:
        rows = MakeGraphicsRows();
        break;
    case Page::Cheats:
        rows = MakeCheatRows();
        break;
    case Page::SoundAndSpeed:
        rows = MakeSoundRows();
        break;
    }
    SelectEnabledRow();
    update();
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
    const auto cheats = cheat_engine->GetCheats();
    for (const auto& cheat : cheats) {
        const auto toggle = [this, cheat] {
            cheat->SetEnabled(!cheat->IsEnabled());
            has_changed_cheats = true;
        };
        result.push_back({
            .label = QString::fromStdString(cheat->GetName()),
            .value = [cheat] { return OnOff(cheat->IsEnabled()); },
            .change = [toggle](int) { toggle(); },
            .confirm = toggle,
        });
    }
    return result;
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
        hint = rows.empty() ? tr("Add cheats in the properties of the game.") : QString();
        break;
    case Page::SoundAndSpeed:
        title = tr("Sound and Speed");
        break;
    }
    if (hint.isEmpty() && selected < rows.size()) {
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
        const QString label =
            is_selected && is_confirming ? tr("Press A again: %1").arg(row.label) : row.label;
        DrawLine(painter, row_font, {left, text_y}, color,
                 Shorten(row_font, label, right - left - value_width - 14));
        DrawLine(painter, row_font, {right - value_width, text_y}, color, value);
        if (is_enabled) {
            add_target(rect, [this, i](int direction) {
                if (selected != i) {
                    is_confirming = false;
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
