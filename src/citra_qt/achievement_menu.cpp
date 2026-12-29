// Copyright 2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <iterator>
#include <utility>
#include <QApplication>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QKeyEvent>
#include <QLocale>
#include <QMouseEvent>
#include <QPainter>
#include <QWheelEvent>
#include "citra_qt/achievement_menu.h"
#include "citra_qt/achievement_sound.h"
#include "citra_qt/achievement_theme.h"
#include "citra_qt/uisettings.h"
#include "common/file_util.h"
#include "input_common/keyboard.h"
#include "input_common/main.h"

using namespace AchievementTheme;

namespace {

constexpr int PollIntervalMs = 16;
constexpr int RepeatDelayMs = 380;
constexpr int RepeatIntervalMs = 85;
constexpr int MaxClosingMs = 1500;
constexpr float StickThreshold = 0.55f;

constexpr qreal PanelWidth = 600;
constexpr qreal Margin = 14;
constexpr qreal IconSize = 40;
constexpr qreal HeaderIconSize = 56;
constexpr qreal RowGap = 6;
constexpr qreal SectionGap = 10;
constexpr qreal SettingHeight = 29;
constexpr int SectionSize = 13;
constexpr int TitleSize = 15;
constexpr int DescriptionSize = 13;
constexpr int SmallSize = 12;
constexpr int SettingSize = 16;

const QStringList SoundFilters{QStringLiteral("*.mp3"), QStringLiteral("*.wav"),
                               QStringLiteral("*.ogg"), QStringLiteral("*.flac"),
                               QStringLiteral("*.m4a")};

bool HasProgress(const Achievements::AchievementInfo& info) {
    return !info.unlock_time && !info.waiting_after_reset && !info.hidden &&
           info.progress.value_or(0) > 0;
}

qreal GetProgressPart(const Achievements::AchievementInfo& info) {
    return HasProgress(info) ? static_cast<qreal>(*info.progress) / info.progress_target : 0;
}

QString GetProgressText(const Achievements::AchievementInfo& info) {
    const QLocale locale;
    return QStringLiteral("%1/%2")
        .arg(locale.toString(std::min<qlonglong>(*info.progress, info.progress_target)))
        .arg(locale.toString(static_cast<qlonglong>(info.progress_target)));
}

qreal GetPointsWidth(u32 points) {
    return TextWidth(TitleFont(SmallSize), QString::number(points)) + 14;
}

qreal GetDateWidth(const QString& date) {
    return date.isEmpty() ? 0 : TextWidth(TitleFont(SmallSize), date) + 21;
}

} // namespace

AchievementMenu::AchievementMenu(Achievements::AchievementEngine& engine_,
                                 IconProvider icon_provider_, PreviewDismisser dismiss_preview_,
                                 AchievementSound& unlock_sound_,
                                 AchievementSound& set_completed_sound_, QWidget* parent)
    : AchievementOverlay(parent, true), engine{engine_}, icon_provider{std::move(icon_provider_)},
      dismiss_preview{std::move(dismiss_preview_)}, unlock_sound{unlock_sound_},
      set_completed_sound{set_completed_sound_} {
    input_timer.setInterval(PollIntervalMs);
    connect(&input_timer, &QTimer::timeout, this, &AchievementMenu::PollButtons);
    for (auto* sound : {&unlock_sound, &set_completed_sound}) {
        connect(sound, &AchievementSound::CustomFileFailed, this, [this] {
            notice = tr("This file can not be played. The built-in sound is used instead.");
            update();
        });
    }
}

AchievementMenu::~AchievementMenu() = default;

void AchievementMenu::Open(QWidget* target, const QPixmap& game_icon_) {
    has_running_game = true;
    games.clear();
    game_icon = game_icon_;
    current_set = 0;
    LoadAchievements();
    ShowPage(Page::Achievements);
    Show(target);
}

void AchievementMenu::OpenWithoutGame(QWidget* target, GameProvider game_provider_,
                                      GameLoader game_loader_, quint64 title_id) {
    has_running_game = false;
    game_provider = std::move(game_provider_);
    game_loader = std::move(game_loader_);
    FindGames(title_id);
    settings_origin = Page::Settings;
    ShowPage(Page::Settings);
    Show(target);
}

void AchievementMenu::Show(QWidget* target) {
    is_open = true;
    closing_time.invalidate();
    ReloadButtons();
    input_timer.start();
    qApp->installEventFilter(this);
    ShowOver(target);
    raise();
}

void AchievementMenu::ReloadButtons() {
    if (!is_open) {
        return;
    }
    CreateDevices();
    // Buttons that are still pressed from opening the menu do not count
    held = ReadButtons();
    repeated = NumButtons;
}

void AchievementMenu::Close() {
    if (!is_open) {
        return;
    }
    Hide();
    closing_time.start();
}

void AchievementMenu::Dismiss() {
    Hide();
    input_timer.stop();
}

void AchievementMenu::Hide() {
    if (is_open && !has_running_game) {
        // The keys are only passed on while the menu is open, so their release would be missed
        InputCommon::GetKeyboard()->ReleaseAllKeys();
    }
    is_open = false;
    qApp->removeEventFilter(this);
    HideOverlay();
}

QRect AchievementMenu::GetArea(const QSize& size) const {
    return QRect(QPoint(0, 0), size);
}

// Input

void AchievementMenu::CreateDevices() {
    using namespace Settings::NativeButton;
    constexpr std::array sources{Values::A,  Values::B,    Values::X,    Values::Y,
                                 Values::Up, Values::Down, Values::Left, Values::Right};
    const auto& profile = Settings::values.current_input_profile;
    for (std::size_t i = 0; i < buttons.size(); ++i) {
        buttons[i] = Input::CreateDevice<Input::ButtonDevice>(profile.buttons[sources[i]]);
    }
    circle_pad = Input::CreateDevice<Input::AnalogDevice>(
        profile.analogs[Settings::NativeAnalog::CirclePad]);
}

std::array<bool, AchievementMenu::NumButtons> AchievementMenu::ReadButtons() const {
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

void AchievementMenu::PollButtons() {
    const auto state = ReadButtons();
    if (!is_open) {
        if (std::ranges::none_of(state, std::identity{}) ||
            closing_time.elapsed() >= MaxClosingMs) {
            input_timer.stop();
            emit Closed();
        }
        return;
    }
    const auto previous = std::exchange(held, state);
    if (is_choosing_file) {
        repeated = NumButtons;
        return;
    }
    for (int i = 0; i < NumButtons && is_open; ++i) {
        const auto button = static_cast<Button>(i);
        if (state[i] && !previous[i]) {
            repeated = i >= Up ? button : NumButtons;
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

bool AchievementMenu::eventFilter(QObject* object, QEvent* event) {
    const bool is_key_event = event->type() == QEvent::KeyPress ||
                              event->type() == QEvent::ShortcutOverride ||
                              (event->type() == QEvent::KeyRelease && !has_running_game);
    if (!is_open || !is_key_event || !Target() || QApplication::activeModalWidget() ||
        QApplication::activePopupWidget() || QApplication::activeWindow() != Target()->window()) {
        return AchievementOverlay::eventFilter(object, event);
    }

    const auto* key_event = static_cast<QKeyEvent*>(event);
    if (event->type() == QEvent::KeyRelease) {
        // The game list reacts to releases
        if (!key_event->isAutoRepeat()) {
            InputCommon::GetKeyboard()->ReleaseKey(key_event->key());
        }
        event->accept();
        return true;
    }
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
        // Keys that are set as buttons of the console go through the devices. The emulated screens
        // pass them on, but only while a game is running.
        if (!has_running_game && event->type() == QEvent::KeyPress) {
            if (!key_event->isAutoRepeat()) {
                InputCommon::GetKeyboard()->PressKey(key_event->key());
            }
            event->accept();
            return true;
        }
        return AchievementOverlay::eventFilter(object, event);
    }
    event->accept();
    // Accepting the override turns off shortcuts such as leaving fullscreen, the press follows
    if (event->type() == QEvent::KeyPress && (!key_event->isAutoRepeat() || button >= Up)) {
        Press(button);
    }
    return true;
}

void AchievementMenu::mousePressEvent(QMouseEvent* event) {
    // Copied, as the action can replace the targets
    const auto it = std::ranges::find_if(
        targets, [&](const ClickTarget& entry) { return entry.rect.contains(event->position()); });
    if (it != targets.end()) {
        const auto action = it->action;
        action(event->button() == Qt::RightButton ? -1 : 1);
    }
    event->accept();
}

void AchievementMenu::wheelEvent(QWheelEvent* event) {
    if (event->angleDelta().y() != 0) {
        const std::size_t count = GetRowCount();
        if (event->angleDelta().y() > 0 && selected > 0) {
            Press(Up);
        } else if (event->angleDelta().y() < 0 && selected + 1 < count) {
            Press(Down);
        }
    }
    event->accept();
}

void AchievementMenu::Press(Button button) {
    if (dismiss_preview()) {
        return;
    }
    notice.clear();
    const bool was_confirming = std::exchange(is_confirming, false);
    const std::size_t count = GetRowCount();
    switch (button) {
    case Up:
        selected = count == 0 ? 0 : (selected + count - 1) % count;
        break;
    case Down:
        selected = count == 0 ? 0 : (selected + 1) % count;
        break;
    case Left:
    case Right: {
        const int direction = button == Left ? -1 : 1;
        if (page != Page::Achievements) {
            if (selected < rows.size() && rows[selected].is_enabled && rows[selected].change) {
                rows[selected].change(direction);
            }
        } else if (sets.size() > 1) {
            ShowSet((current_set + sets.size() + direction) % sets.size());
        } else if (count > 0) {
            // Skip some if there is only one set
            constexpr std::size_t SkippedRows = 5;
            selected = direction < 0 ? selected - std::min(selected, SkippedRows)
                                     : std::min(selected + SkippedRows, count - 1);
        }
        break;
    }
    case A:
        is_confirming = was_confirming;
        Confirm();
        break;
    case B:
        GoBack();
        break;
    case X:
        if (page == Page::Achievements) {
            settings_origin = page;
            selected_entry = selected;
            ShowPage(Page::Settings);
        }
        break;
    case Y:
        if (page == Page::Achievements) {
            ShowNextSection();
        }
        break;
    case NumButtons:
        break;
    }
    update();
}

void AchievementMenu::Confirm() {
    if (page == Page::Achievements) {
        if (!sets.empty() && opened_entries.erase(selected) == 0) {
            opened_entries.insert(selected);
        }
        return;
    }
    if (selected >= rows.size() || !rows[selected].is_enabled) {
        return;
    }
    if (rows[selected].ask_first && !is_confirming) {
        is_confirming = true;
        return;
    }
    is_confirming = false;
    // Copied, as the action can replace the rows
    const Row row = rows[selected];
    if (row.confirm) {
        row.confirm();
    } else if (row.change) {
        row.change(1);
    }
}

void AchievementMenu::GoBack() {
    const auto find_row = [this](const QString& label) {
        const auto it = std::ranges::find(rows, label, &Row::label);
        return it == rows.end() ? 0 : static_cast<std::size_t>(it - rows.begin());
    };
    switch (page) {
    case Page::Games:
        settings_origin = Page::Settings;
        ShowPage(Page::Settings);
        break;
    case Page::Achievements:
        if (has_running_game || games.empty()) {
            Close();
        } else {
            // Resets change what is shown there
            FindGames(games[current_game].title_id);
            ShowPage(Page::Games, current_game);
        }
        break;
    case Page::Settings:
        if (settings_origin == Page::Settings) {
            Close();
        } else {
            ShowPage(settings_origin, selected_entry);
        }
        break;
    case Page::UnlockPopup:
        ShowPage(Page::Settings);
        selected = find_row(tr("Achievement Unlocked"));
        break;
    case Page::SetPopup:
        ShowPage(Page::Settings);
        selected = find_row(tr("Set Completed"));
        break;
    case Page::Trackers:
        ShowPage(Page::Settings);
        selected = find_row(tr("Trackers"));
        break;
    case Page::SoundFiles:
        ShowPage(is_set_sound ? Page::SetPopup : Page::UnlockPopup);
        selected = find_row(tr("Sound"));
        break;
    }
}

// Pages

void AchievementMenu::FindGames(quint64 title_id) {
    games = game_provider();
    const auto it = std::ranges::find(games, title_id, &AchievementGame::title_id);
    current_game = it == games.end() ? 0 : it - games.begin();
    if (!games.empty()) {
        // The previews show it
        game_icon = game_loader(games[current_game].title_id);
    }
    sets.clear();
    patches.clear();
    list_rows.clear();
}

void AchievementMenu::ShowGame(std::size_t index) {
    current_game = index;
    current_set = 0;
    scroll = 0;
    game_icon = game_loader(games[index].title_id);
    LoadAchievements();
    ShowPage(Page::Achievements);
}

void AchievementMenu::LoadAchievements() {
    const auto overview = engine.GetOverview();
    game = QString::fromStdString(overview.game);
    is_tracking = overview.is_tracking;
    patches = overview.patches;
    message.clear();
    sets.clear();
    list_rows.clear();
    if (overview.achievements.empty()) {
        message = overview.error.empty()
                      ? tr("There are no achievements for this game yet.")
                      : tr("The achievements for this game could not be loaded: %1")
                            .arg(QString::fromStdString(overview.error));
        return;
    }

    const auto challenges = engine.GetActiveChallenges();
    const auto is_active = [&](const std::string& id) {
        return std::ranges::find(challenges, id, &Achievements::AchievementInfo::id) !=
               challenges.end();
    };
    const auto add_set = [&](const std::string& id, const QString& title) {
        Set set{.title = title};
        // Almost there, locked and unlocked
        std::array<std::vector<Entry>, 3> sorted;
        for (const auto& info : overview.achievements) {
            if (info.subset != id) {
                continue;
            }
            const bool is_secret = info.hidden && !info.unlock_time;
            Entry entry{
                .info = info,
                .title = is_secret ? tr("Hidden achievement") : QString::fromStdString(info.title),
                .description = is_secret ? tr("Keep playing to find out what this is.")
                                         : QString::fromStdString(info.description),
                .date = {},
                .icon = icon_provider(overview.title_id, info),
            };
            set.points += info.points;
            if (info.unlock_time) {
                ++set.unlocked;
                set.unlocked_points += info.points;
                entry.date = QLocale().toString(
                    QDateTime::fromSecsSinceEpoch(*info.unlock_time).date(), QLocale::ShortFormat);
            } else if (info.waiting_after_reset) {
                entry.description +=
                    tr(" (Reset. This is still done in the current save, so it can only be earned "
                       "again in a new game or an earlier save.)");
            }
            const std::size_t group = info.unlock_time                          ? 2
                                      : HasProgress(info) || is_active(info.id) ? 0
                                                                                : 1;
            sorted[group].push_back(std::move(entry));
        }
        std::ranges::stable_sort(sorted[0], std::ranges::greater{}, [&](const Entry& entry) {
            return std::pair(is_active(entry.info.id), GetProgressPart(entry.info));
        });
        // The newest first
        std::ranges::stable_sort(sorted[2], std::ranges::greater{},
                                 [](const Entry& entry) { return *entry.info.unlock_time; });

        const std::array names{tr("Almost there"), tr("Locked"), tr("Unlocked")};
        for (std::size_t i = 0; i < names.size(); ++i) {
            if (!sorted[i].empty()) {
                set.sections.push_back({names[i], set.entries.size()});
                std::ranges::move(sorted[i], std::back_inserter(set.entries));
            }
        }
        if (!set.entries.empty()) {
            sets.push_back(std::move(set));
        }
    };
    add_set("", tr("Main set"));
    for (const auto& subset : overview.subsets) {
        add_set(subset.id, QString::fromStdString(subset.title));
    }
    current_set = std::min(current_set, sets.size() - 1);
}

std::size_t AchievementMenu::GetRowCount() const {
    if (page == Page::Achievements) {
        return sets.empty() ? 0 : sets[current_set].entries.size();
    }
    return rows.size();
}

void AchievementMenu::ShowPage(Page page_, std::size_t selected_) {
    page = page_;
    if (page == Page::Achievements) {
        opened_entries.clear();
        list_rows.clear();
    }
    row_scroll = 0;
    is_confirming = false;
    UpdateRows();
    const std::size_t count = GetRowCount();
    selected = count == 0 ? 0 : std::min(selected_, count - 1);
    update();
}

void AchievementMenu::UpdateRows() {
    switch (page) {
    case Page::Games:
        rows = MakeGameRows();
        break;
    case Page::Achievements:
        rows.clear();
        break;
    case Page::Settings:
        rows = MakeSettingsRows();
        break;
    case Page::UnlockPopup:
        rows = MakeUnlockRows();
        break;
    case Page::SetPopup:
        rows = MakeSetRows();
        break;
    case Page::Trackers:
        rows = MakeTrackerRows();
        break;
    case Page::SoundFiles:
        rows = MakeSoundFileRows();
        break;
    }
}

void AchievementMenu::ShowSet(std::size_t index) {
    current_set = index;
    selected = 0;
    scroll = 0;
    opened_entries.clear();
    list_rows.clear();
}

void AchievementMenu::ShowNextSection() {
    if (sets.empty()) {
        return;
    }
    const auto& sections = sets[current_set].sections;
    const auto next = std::ranges::find_if(
        sections, [this](const Section& section) { return section.first_entry > selected; });
    selected = next == sections.end() ? 0 : next->first_entry;
}

namespace {

QString OnOff(bool value) {
    return value ? AchievementMenu::tr("On") : AchievementMenu::tr("Off");
}

} // namespace

// The settings are kept in memory and written with all others when the program is closed
static auto MakeToggle(Settings::Setting<bool>& setting) {
    return [&setting](int) { setting = !setting.GetValue(); };
}

static auto MakeNumber(Settings::Setting<int>& setting, int minimum, int maximum, int step) {
    return [&setting, minimum, maximum, step](int direction) {
        setting = std::clamp(setting.GetValue() + direction * step, minimum, maximum);
    };
}

static auto MakeChoice(Settings::Setting<int>& setting,
                       std::vector<std::pair<QString, int>> choices) {
    // Goes on with the first one if the current value is none of them
    return [&setting, choices = std::move(choices)](int direction) {
        const auto it =
            std::ranges::find(choices, setting.GetValue(), &std::pair<QString, int>::second);
        const int count = static_cast<int>(choices.size());
        const int index =
            it == choices.end()
                ? 0
                : (static_cast<int>(it - choices.begin()) + count + direction) % count;
        setting = choices[index].second;
    };
}

static auto MakeChoiceName(Settings::Setting<int>& setting,
                           std::vector<std::pair<QString, int>> choices) {
    return [&setting, choices = std::move(choices)] {
        const auto it =
            std::ranges::find(choices, setting.GetValue(), &std::pair<QString, int>::second);
        return it == choices.end() ? AchievementMenu::tr("Custom") : it->first;
    };
}

static std::vector<std::pair<QString, int>> GetColors() {
    const auto rgb = [](const QColor& color) { return static_cast<int>(color.rgb() & 0xFFFFFF); };
    return {
        {AchievementMenu::tr("Lemon"), rgb(Accent)},
        {AchievementMenu::tr("Blossom"), rgb(Outline)},
        {AchievementMenu::tr("Leaf Green"), rgb(AccentDeep)},
        {AchievementMenu::tr("Mint"), 0x7DF0C0},
        {AchievementMenu::tr("Light Blue"), 0x5ADAFF},
        {AchievementMenu::tr("Blue"), 0x4D9BFF},
        {AchievementMenu::tr("Gold"), 0xF3C234},
        {AchievementMenu::tr("Orange"), 0xF29A4A},
        {AchievementMenu::tr("Coral"), rgb(Coral)},
        {AchievementMenu::tr("Pink"), 0xF25C8A},
        {AchievementMenu::tr("Purple"), 0xB79CF5},
    };
}

static auto Percent(const Settings::Setting<int>& setting) {
    return [&setting] { return QStringLiteral("%1 %").arg(setting.GetValue()); };
}

static auto Seconds(const Settings::Setting<int>& setting) {
    return [&setting] { return AchievementMenu::tr("%1 s").arg(setting.GetValue()); };
}

static auto Enabled(const Settings::Setting<bool>& setting) {
    return [&setting] { return OnOff(setting.GetValue()); };
}

static QString Arrow() {
    return QStringLiteral(">");
}

std::vector<AchievementMenu::Row> AchievementMenu::MakeGameRows() {
    std::vector<Row> result;
    for (std::size_t i = 0; i < games.size(); ++i) {
        result.push_back({
            .label = games[i].name,
            .value = [this, i]() -> QString {
                return QStringLiteral("%1 / %2").arg(games[i].unlocked).arg(games[i].total);
            },
            .confirm = [this, i] { ShowGame(i); },
        });
    }
    return result;
}

std::vector<AchievementMenu::Row> AchievementMenu::MakeSettingsRows() {
    auto& values = UISettings::values;
    const bool is_first_page = settings_origin == Page::Settings;
    std::vector<Row> result;
    if (is_first_page) {
        result.push_back({
            .label = tr("Game Achievements"),
            .value = [this]() -> QString {
                return QStringLiteral("%1  >").arg(
                    games.size() == 1 ? tr("1 game") : tr("%1 games").arg(games.size()));
            },
            .confirm = [this] { ShowPage(Page::Games, current_game); },
            .is_enabled = !games.empty(),
        });
    }
    result.push_back({.label = tr("Achievement Unlocked"), .value = Arrow, .confirm = [this] {
                          ShowPage(Page::UnlockPopup);
                      }});
    result.push_back({.label = tr("Set Completed"), .value = Arrow, .confirm = [this] {
                          ShowPage(Page::SetPopup);
                      }});
    result.push_back(
        {.label = tr("Trackers"), .value = Arrow, .confirm = [this] { ShowPage(Page::Trackers); }});
    result.push_back({.label = tr("Tracking and Game Messages"),
                      .value = Enabled(values.achievement_game_messages),
                      .change = MakeToggle(values.achievement_game_messages)});

    for (std::size_t i = 0; i < patches.size(); ++i) {
        const bool is_compatible = patches[i].status != Achievements::PatchStatus::Incompatible;
        result.push_back({
            .label = QString::fromStdString(patches[i].name),
            .value =
                [this, i, is_compatible] {
                    return is_compatible ? OnOff(patches[i].enabled) : tr("Not for this version");
                },
            .change =
                [this, i](int) {
                    patches[i].enabled = !patches[i].enabled;
                    engine.SetPatchEnabled(patches[i].id, patches[i].enabled);
                    notice = has_running_game ? tr("This changes once the game continues.")
                                              : tr("This changes the next time you play.");
                },
            .is_enabled = is_compatible,
        });
    }

    const auto reset = [this](std::vector<std::string> ids) {
        engine.ResetAchievements(ids);
        LoadAchievements();
        selected_entry = 0;
        ShowPage(Page::Settings, selected);
        notice = tr("Done. Your save was not changed.");
    };
    std::vector<std::string> unlocked;
    for (const auto& set : sets) {
        for (const auto& entry : set.entries) {
            if (entry.info.unlock_time) {
                unlocked.push_back(entry.info.id);
            }
        }
    }
    if (!sets.empty()) {
        const auto& entries = sets[current_set].entries;
        const auto& entry = entries[std::min(selected_entry, entries.size() - 1)];
        result.push_back({
            .label = tr("Reset \"%1\"").arg(entry.title),
            .confirm = [reset, id = entry.info.id] { reset({id}); },
            .is_enabled = entry.info.unlock_time.has_value(),
            .ask_first = true,
        });
    }
    if (is_first_page) {
        return result;
    }
    const bool has_unlocked = !unlocked.empty();
    result.push_back({
        .label = tr("Reset All Achievements"),
        .value = [count = unlocked.size()] { return QString::number(count); },
        .confirm = [reset, unlocked = std::move(unlocked)] { reset(unlocked); },
        .is_enabled = has_unlocked,
        .ask_first = true,
    });
    return result;
}

Settings::Setting<std::string>& AchievementMenu::GetSoundPath() const {
    return is_set_sound ? UISettings::values.achievement_set_sound_path
                        : UISettings::values.achievement_unlock_sound_path;
}

void AchievementMenu::TestSound(bool is_set) {
    const auto& values = UISettings::values;
    if (is_set) {
        set_completed_sound.Play(
            QString::fromStdString(values.achievement_set_sound_path.GetValue()),
            values.achievement_set_sound_volume.GetValue());
    } else {
        unlock_sound.Play(QString::fromStdString(values.achievement_unlock_sound_path.GetValue()),
                          values.achievement_unlock_sound_volume.GetValue());
    }
}

void AchievementMenu::ChooseSoundFile() {
    if (!is_open || is_choosing_file) {
        return;
    }
    is_choosing_file = true;
    if (!has_running_game) {
        // The dialog gets their release
        InputCommon::GetKeyboard()->ReleaseAllKeys();
    }
    // It would cover the dialog
    hide();
    const QString file = AchievementSound::ChooseFile(
        Target()->window(), QString::fromStdString(GetSoundPath().GetValue()));
    is_choosing_file = false;
    if (!file.isEmpty()) {
        GetSoundPath() = file.toStdString();
    }
    if (!is_open) {
        return;
    }
    ShowOver(Target());
    if (!file.isEmpty()) {
        ShowPage(is_set_sound ? Page::SetPopup : Page::UnlockPopup);
        const auto it = std::ranges::find(rows, tr("Sound"), &Row::label);
        selected = it == rows.end() ? 0 : it - rows.begin();
        TestSound(is_set_sound);
    }
}

void AchievementMenu::AddSoundRows(std::vector<Row>& result, bool is_set,
                                   Settings::Setting<bool>& enabled,
                                   Settings::Setting<int>& volume) {
    is_set_sound = is_set;
    result.push_back(
        {.label = tr("Play Sound"), .value = Enabled(enabled), .change = MakeToggle(enabled)});
    result.push_back({
        .label = tr("Sound"),
        .value = [this]() -> QString {
            const auto path = QString::fromStdString(GetSoundPath().GetValue());
            return (path.isEmpty() ? tr("Built-in") : QFileInfo(path).fileName()) +
                   QStringLiteral("  >");
        },
        .confirm = [this] { ShowPage(Page::SoundFiles); },
    });
    result.push_back({
        .label = tr("Volume"),
        .value = Percent(volume),
        .change =
            [this, is_set, change = MakeNumber(volume, 0, 100, 5)](int direction) {
                change(direction);
                TestSound(is_set);
            },
    });
    result.push_back({.label = tr("Test Sound"), .confirm = [this, is_set] { TestSound(is_set); }});
}

std::vector<AchievementMenu::Row> AchievementMenu::MakeUnlockRows() {
    auto& values = UISettings::values;
    using UISettings::AchievementPopupPosition;
    const std::vector<std::pair<QString, int>> positions{
        {tr("Top Left"), static_cast<int>(AchievementPopupPosition::TopLeft)},
        {tr("Top Center"), static_cast<int>(AchievementPopupPosition::TopCenter)},
        {tr("Top Right"), static_cast<int>(AchievementPopupPosition::TopRight)},
        {tr("Bottom Left"), static_cast<int>(AchievementPopupPosition::BottomLeft)},
        {tr("Bottom Center"), static_cast<int>(AchievementPopupPosition::BottomCenter)},
        {tr("Bottom Right"), static_cast<int>(AchievementPopupPosition::BottomRight)},
    };
    std::vector<Row> result;
    result.push_back({.label = tr("Show Popup"),
                      .value = Enabled(values.achievement_unlock_popup),
                      .change = MakeToggle(values.achievement_unlock_popup)});
    result.push_back({.label = tr("Position"),
                      .value = MakeChoiceName(values.achievement_unlock_popup_position, positions),
                      .change = MakeChoice(values.achievement_unlock_popup_position, positions)});
    result.push_back({.label = tr("Size"),
                      .value = Percent(values.achievement_unlock_popup_size),
                      .change = MakeNumber(values.achievement_unlock_popup_size, 50, 200, 5)});
    result.push_back({.label = tr("Opacity"),
                      .value = Percent(values.achievement_popup_opacity),
                      .change = MakeNumber(values.achievement_popup_opacity, 0, 100, 5)});
    result.push_back({.label = tr("Duration"),
                      .value = Seconds(values.achievement_unlock_popup_duration),
                      .change = MakeNumber(values.achievement_unlock_popup_duration, 2, 15, 1)});
    result.push_back({.label = tr("Color"),
                      .value = MakeChoiceName(values.achievement_unlock_popup_color, GetColors()),
                      .change = MakeChoice(values.achievement_unlock_popup_color, GetColors())});
    AddSoundRows(result, false, values.achievement_unlock_sound,
                 values.achievement_unlock_sound_volume);
    result.push_back(
        {.label = tr("Show Preview"), .confirm = [this] { emit PreviewUnlockRequested(); }});
    return result;
}

std::vector<AchievementMenu::Row> AchievementMenu::MakeSetRows() {
    auto& values = UISettings::values;
    std::vector<Row> result;
    result.push_back({.label = tr("Show Popup"),
                      .value = Enabled(values.achievement_set_popup),
                      .change = MakeToggle(values.achievement_set_popup)});
    result.push_back({.label = tr("Size"),
                      .value = Percent(values.achievement_set_popup_size),
                      .change = MakeNumber(values.achievement_set_popup_size, 50, 150, 5)});
    result.push_back({.label = tr("Opacity"),
                      .value = Percent(values.achievement_set_popup_opacity),
                      .change = MakeNumber(values.achievement_set_popup_opacity, 0, 100, 5)});
    result.push_back({.label = tr("Duration"),
                      .value = Seconds(values.achievement_set_popup_duration),
                      .change = MakeNumber(values.achievement_set_popup_duration, 3, 30, 1)});
    result.push_back({.label = tr("Color"),
                      .value = MakeChoiceName(values.achievement_set_popup_color, GetColors()),
                      .change = MakeChoice(values.achievement_set_popup_color, GetColors())});
    AddSoundRows(result, true, values.achievement_set_sound, values.achievement_set_sound_volume);
    result.push_back(
        {.label = tr("Show Preview"), .confirm = [this] { emit PreviewSetCompletedRequested(); }});
    return result;
}

std::vector<AchievementMenu::Row> AchievementMenu::MakeTrackerRows() {
    auto& values = UISettings::values;
    std::vector<Row> result;
    result.push_back({.label = tr("Show Active Challenges"),
                      .value = Enabled(values.achievement_challenge_trackers),
                      .change = MakeToggle(values.achievement_challenge_trackers)});
    result.push_back({.label = tr("Show Progress"),
                      .value = Enabled(values.achievement_progress_trackers),
                      .change = MakeToggle(values.achievement_progress_trackers)});
    result.push_back({.label = tr("Size"),
                      .value = Percent(values.achievement_tracker_size),
                      .change = MakeNumber(values.achievement_tracker_size, 50, 200, 5)});
    result.push_back(
        {.label = tr("Show Preview"), .confirm = [this] { emit PreviewTrackersRequested(); }});
    return result;
}

std::vector<AchievementMenu::Row> AchievementMenu::MakeSoundFileRows() {
    const std::string directory =
        FileUtil::GetUserPath(FileUtil::UserPath::AchievementsDir) + "sounds/";

    std::vector<Row> result;
    // Later, as the dialog runs its own event loop, and replaces the rows
    result.push_back({.label = tr("Choose File..."), .confirm = [this] {
                          QMetaObject::invokeMethod(this, &AchievementMenu::ChooseSoundFile,
                                                    Qt::QueuedConnection);
                      }});
    const auto add_file = [&](const QString& label, const QString& path) {
        result.push_back({
            .label = label,
            .value =
                [this, path] {
                    return GetSoundPath().GetValue() == path.toStdString() ? tr("In use")
                                                                           : QString();
                },
            .confirm =
                [this, path] {
                    GetSoundPath() = path.toStdString();
                    TestSound(is_set_sound);
                },
        });
    };
    add_file(tr("Built-in"), {});
    const auto files = QDir(QString::fromStdString(directory))
                           .entryInfoList(SoundFilters, QDir::Files, QDir::Name | QDir::IgnoreCase);
    // It can be in any folder
    const auto current = QString::fromStdString(GetSoundPath().GetValue());
    if (!current.isEmpty() && std::ranges::none_of(files, [&](const QFileInfo& file) {
            return file.absoluteFilePath() == current;
        })) {
        add_file(QFileInfo(current).fileName(), current);
    }
    for (const auto& file : files) {
        add_file(file.fileName(), file.absoluteFilePath());
    }
    return result;
}

// Painting

qreal AchievementMenu::GetScale() const {
    return std::min(std::max(height() / 720.0 * 1.3, 0.8), width() / (PanelWidth + 24));
}

void AchievementMenu::AddTarget(const QPainter& painter, const QRectF& rect,
                                std::function<void(int direction)> action) {
    targets.push_back({painter.transform().mapRect(rect), std::move(action)});
}

qreal AchievementMenu::PaintHint(QPainter& painter, QPointF position, const QString& text,
                                 Button button) {
    const QFont font = TextFont(SmallSize);
    const qreal width = TextWidth(font, text);
    DrawLine(painter, font, position, TextSoft, text);
    AddTarget(painter, QRectF(position, QSizeF(width, LineHeight(font))).adjusted(-6, -6, 6, 6),
              [this, button](int) { Press(button); });
    return position.x() + width;
}

void AchievementMenu::paintEvent(QPaintEvent*) {
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.fillRect(rect(), QColor(0, 0, 0, 110));
    const qreal scale = GetScale();
    painter.scale(scale, scale);
    targets.clear();
    const QRectF screen(QPointF(0, 0), QSizeF(size()) / scale);
    if (page == Page::Achievements) {
        PaintAchievements(painter, screen);
    } else {
        PaintRows(painter, screen);
    }
}

void AchievementMenu::UpdateListLayout(qreal width) {
    const auto& set = sets[current_set];
    list_rows.clear();
    qreal y = 0;
    auto section = set.sections.begin();
    for (std::size_t i = 0; i < set.entries.size(); ++i) {
        const auto& entry = set.entries[i];
        if (section != set.sections.end() && section->first_entry == i) {
            y += (i == 0 ? 0 : SectionGap) + LineHeight(TitleFont(SectionSize)) + 2;
            ++section;
        }
        y += RowGap;

        const bool is_opened = opened_entries.contains(i);
        const qreal text_width =
            width - 38 - IconSize - GetDateWidth(entry.date) - GetPointsWidth(entry.info.points);
        const QFont title_font = TitleFont(TitleSize);
        const QFont description_font = TextFont(DescriptionSize);
        ListRow row{
            .title = Wrap(title_font, entry.title, text_width, is_opened ? 10 : 1),
            .description =
                Wrap(description_font, entry.description, text_width, is_opened ? 20 : 2),
            .top = y,
        };
        row.text_height = LineHeight(title_font) * row.title.size() +
                          LineHeight(description_font) * row.description.size();
        if (HasProgress(entry.info)) {
            row.text_height += LineHeight(TextFont(SmallSize)) + 3;
        }
        row.height = std::max(row.text_height, IconSize) + 14;
        y += row.height;
        list_rows.push_back(std::move(row));
    }
    list_height = y;
}

// Moves the list no further than needed to show the selected row
void AchievementMenu::UpdateScroll(qreal visible_height) {
    const auto& set = sets[current_set];
    const auto& row = list_rows[selected];
    qreal top = row.top - RowGap;
    qreal bottom = row.top + row.height;
    // The heading belongs to the first row below it
    if (std::ranges::find(set.sections, selected, &Section::first_entry) != set.sections.end()) {
        top -= LineHeight(TitleFont(SectionSize)) + 2 + SectionGap;
    }
    // The rows next to it are shown as well, if there is room for them
    const auto& previous = list_rows[selected == 0 ? 0 : selected - 1];
    const auto& next = list_rows[std::min(selected + 1, list_rows.size() - 1)];
    if (next.top + next.height - std::min(top, previous.top) <= visible_height) {
        top = std::min(top, previous.top);
        bottom = next.top + next.height;
    }
    scroll = std::max(scroll, bottom - visible_height);
    scroll = std::min(scroll, top);
    scroll = std::clamp(scroll, 0.0, std::max(list_height - visible_height, 0.0));
}

void AchievementMenu::PaintAchievements(QPainter& painter, const QRectF& screen) {
    const QRectF panel(screen.center().x() - PanelWidth / 2, 14, PanelWidth, screen.height() - 28);
    DrawPanel(painter, panel, Outline, 0.97, 1.5, 16);
    const qreal left = panel.left() + Margin;
    const qreal right = panel.right() - Margin;
    qreal y = panel.top() + Margin;

    // Header
    DrawPicture(painter, game_icon, QRectF(left, y, HeaderIconSize, HeaderIconSize), 9);
    const qreal text_x = left + HeaderIconSize + 13;
    const QFont label_font = TitleFont(SmallSize);
    const QFont game_font = TitleFont(18);
    const QFont small_font = TextFont(SmallSize);
    const QString label = sets.empty()       ? tr("Achievements")
                          : is_tracking      ? tr("Achievements are being tracked")
                          : has_running_game ? tr("Not tracked until a save is loaded")
                                             : tr("Tracked while you play the game");
    qreal label_x = text_x;
    if (!sets.empty()) {
        painter.setPen(Qt::NoPen);
        painter.setBrush(is_tracking || !has_running_game ? Mint : Coral);
        painter.drawEllipse(QPointF(label_x + 4, y + LineHeight(label_font) / 2), 4, 4);
        label_x += 14;
    }
    DrawLine(painter, label_font, {label_x, y}, Accent, label);
    DrawLine(painter, game_font, {text_x, y + 16}, Text, Shorten(game_font, game, right - text_x));
    const Set* set = sets.empty() ? nullptr : &sets[current_set];
    if (set) {
        const QString count = tr("%1 / %2    %3 / %4 pts")
                                  .arg(set->unlocked)
                                  .arg(set->entries.size())
                                  .arg(set->unlocked_points)
                                  .arg(set->points);
        const qreal count_width = TextWidth(small_font, count);
        DrawLine(painter, small_font, {right - count_width, y + 41}, Text, count);
        DrawProgressBar(painter, QRectF(text_x, y + 44, right - text_x - count_width - 8, 10),
                        static_cast<qreal>(set->unlocked) / set->entries.size());
    }
    y += HeaderIconSize + 12;

    if (sets.size() > 1) {
        PaintTabs(painter, QRectF(left, y, right - left, 41));
        y += 41 + 8;
    }

    const qreal hint_y = panel.bottom() - Margin - LineHeight(small_font);
    const QRectF list_area(left, y, right - left, hint_y - 10 - y);
    if (set && list_area.height() > 0) {
        const qreal row_width = list_area.width() - 7;
        UpdateListLayout(row_width);
        UpdateScroll(list_area.height());

        painter.save();
        painter.setClipRect(list_area);
        auto section = set->sections.begin();
        for (std::size_t i = 0; i < list_rows.size(); ++i) {
            const auto& row = list_rows[i];
            const qreal top = list_area.top() + row.top - scroll;
            if (section != set->sections.end() && section->first_entry == i) {
                const QFont section_font = TitleFont(SectionSize);
                DrawLine(painter, section_font, {left, top - RowGap - 2 - LineHeight(section_font)},
                         TextSoft, section->name);
                ++section;
            }
            const QRectF rect(left, top, row_width, row.height);
            if (!rect.intersects(list_area)) {
                continue;
            }
            PaintEntry(painter, set->entries[i], row, rect, i == selected);
            AddTarget(painter, rect & list_area, [this, i](int) {
                selected = i;
                Press(A);
            });
        }
        painter.restore();

        if (list_height > list_area.height()) {
            const qreal bar_height =
                std::max(list_area.height() * list_area.height() / list_height, 20.0);
            const qreal position = scroll / (list_height - list_area.height());
            const qreal bar_x = right - 3;
            DrawBox(painter, QRectF(bar_x, list_area.top(), 3, list_area.height()), Track, {}, 0,
                    1.5);
            DrawBox(painter,
                    QRectF(bar_x, list_area.top() + position * (list_area.height() - bar_height), 3,
                           bar_height),
                    Outline, {}, 0, 1.5);
        }
    } else if (!set) {
        const QFont message_font = TextFont(TitleSize);
        for (const auto& line : Wrap(message_font, message, right - left, 8)) {
            DrawLine(painter, message_font, {left, y + 6}, TextSoft, line);
            y += LineHeight(message_font);
        }
    }

    if (set) {
        qreal x = left;
        if (sets.size() > 1) {
            x = PaintHint(painter, {x, hint_y}, tr("Left / Right: Set"), Right) + 12;
        }
        PaintHint(painter, {x, hint_y}, tr("Y: Next section"), Y);
    }
    qreal x = right - TextWidth(small_font, tr("B: Back"));
    PaintHint(painter, {x, hint_y}, tr("B: Back"), B);
    x -= 12 + TextWidth(small_font, tr("X: Settings"));
    PaintHint(painter, {x, hint_y}, tr("X: Settings"), X);
    if (set) {
        x -= 12 + TextWidth(small_font, tr("A: More"));
        PaintHint(painter, {x, hint_y}, tr("A: More"), A);
    }
}

void AchievementMenu::PaintTabs(QPainter& painter, const QRectF& area) {
    // With many sets, only the ones next to the selected one are shown
    constexpr std::size_t MaxTabs = 4;
    constexpr qreal TabGap = 6;
    const std::size_t count = std::min(sets.size(), MaxTabs);
    const std::size_t first =
        std::min(current_set - std::min(current_set, count / 2), sets.size() - count);
    const qreal width = (area.width() - TabGap * (count - 1)) / count;
    const QFont title_font = TitleFont(SmallSize);
    const QFont count_font = TextFont(DescriptionSize);
    for (std::size_t i = 0; i < count; ++i) {
        const std::size_t index = first + i;
        const auto& set = sets[index];
        const bool is_selected = index == current_set;
        const bool is_complete = set.unlocked == static_cast<int>(set.entries.size());
        const QRectF tab(area.left() + i * (width + TabGap), area.top(), width, area.height());
        DrawBox(painter, tab, is_selected ? Accent : Card, is_selected ? Text : CardLine,
                is_selected ? 1.5 : 1, 9);

        const QColor name_color = is_selected ? Ink : is_complete ? Mint : TextSoft;
        const QString name = index == 0 ? tr("Main set") : tr("Subset");
        DrawCenteredLine(painter, title_font, tab.center().x(), tab.top() + 5, name_color, name);
        if (is_complete) {
            DrawCheck(painter,
                      {tab.center().x() + TextWidth(title_font, name) / 2 + 9,
                       tab.top() + 5 + LineHeight(title_font) / 2},
                      8, name_color);
        }
        QString text = QStringLiteral("%1/%2").arg(set.unlocked).arg(set.entries.size());
        if (index != 0) {
            const qreal room = width - 12 - TextWidth(count_font, QStringLiteral(" ") + text);
            text = Shorten(count_font, set.title, room) + QStringLiteral(" ") + text;
        }
        DrawCenteredLine(painter, count_font, tab.center().x(),
                         tab.top() + 5 + LineHeight(title_font), is_selected ? Ink : TextSoft,
                         text);
        AddTarget(painter, tab, [this, index](int) {
            ShowSet(index);
            update();
        });
    }
}

void AchievementMenu::PaintEntry(QPainter& painter, const Entry& entry, const ListRow& row,
                                 const QRectF& rect, bool is_selected) const {
    DrawBox(painter, rect, is_selected ? Accent : Card, is_selected ? Text : CardLine,
            is_selected ? 1.5 : 1, 9);
    const bool is_unlocked = entry.info.unlock_time.has_value();
    // On the light color of the selected row, everything is dark
    const auto ink = [is_selected](const QColor& color) { return is_selected ? Ink : color; };
    const qreal center = rect.center().y();

    DrawPicture(painter, entry.icon,
                QRectF(rect.left() + 10, center - IconSize / 2, IconSize, IconSize), 6.5);

    const QFont small_title = TitleFont(SmallSize);
    const qreal points_width = GetPointsWidth(entry.info.points);
    const qreal points_height = LineHeight(small_title) + 4;
    const QRectF points(rect.right() - 10 - points_width, center - points_height / 2, points_width,
                        points_height);
    DrawBox(painter, points, ink(is_unlocked ? Accent : Track), {}, 0, points_height / 2);
    DrawLine(painter, small_title, points.topLeft() + QPointF(7, 2),
             is_unlocked && !is_selected ? Ink : Text, QString::number(entry.info.points));
    if (!entry.date.isEmpty()) {
        const qreal x = points.left() - 8 - TextWidth(small_title, entry.date);
        DrawLine(painter, small_title, {x, center - LineHeight(small_title) / 2}, ink(Mint),
                 entry.date);
        DrawCheck(painter, {x - 8, center}, 8, ink(Mint));
    }

    const qreal x = rect.left() + 10 + IconSize + 10;
    qreal y = center - row.text_height / 2;
    const auto draw_lines = [&](const QFont& font, const QColor& color, const QStringList& lines) {
        for (const auto& line : lines) {
            DrawLine(painter, font, {x, y}, ink(color), line);
            y += LineHeight(font);
        }
    };
    draw_lines(TitleFont(TitleSize), Text, row.title);
    draw_lines(TextFont(DescriptionSize), TextSoft, row.description);
    if (HasProgress(entry.info)) {
        const QFont font = TextFont(SmallSize);
        y += 3;
        DrawProgressBar(painter, QRectF(x, y + LineHeight(font) / 2 - 4, 110, 8),
                        GetProgressPart(entry.info), is_selected);
        DrawLine(painter, font, {x + 116, y}, ink(Text), GetProgressText(entry.info));
    }
}

void AchievementMenu::PaintRows(QPainter& painter, const QRectF& screen) {
    QString title;
    const bool can_change = selected < rows.size() && rows[selected].change;
    QString hint = can_change ? tr("Left / Right: Change") : tr("A: Select");
    switch (page) {
    case Page::Games:
        title = tr("Game Achievements");
        break;
    case Page::Achievements:
        break;
    case Page::Settings:
        title = tr("Achievement Settings");
        break;
    case Page::UnlockPopup:
        title = tr("Achievement Unlocked");
        break;
    case Page::SetPopup:
        title = tr("Set Completed");
        break;
    case Page::Trackers:
        title = tr("Trackers");
        break;
    case Page::SoundFiles:
        title = tr("Choose a Sound");
        break;
    }
    if (!notice.isEmpty()) {
        hint = notice;
    }

    constexpr qreal Edge = 18;
    const QFont title_font = TitleFont(20);
    const QFont row_font = TextFont(SettingSize);
    const QFont hint_font = TextFont(DescriptionSize);
    const qreal frame_height = 2 * Edge + LineHeight(title_font) + 10 + 10 + LineHeight(hint_font);
    const qreal wanted = rows.size() * SettingHeight;
    // Whole rows only
    const qreal visible_rows =
        std::max(std::min<qreal>(std::floor((screen.height() - 28 - frame_height) / SettingHeight),
                                 static_cast<qreal>(rows.size())),
                 1.0);
    const qreal visible = visible_rows * SettingHeight;
    QRectF panel(0, 0, PanelWidth, frame_height + visible);
    panel.moveCenter(screen.center());
    DrawPanel(painter, panel, Outline, 0.97, 1.5, 16);

    const qreal left = panel.left() + Edge;
    const qreal right = panel.right() - Edge;
    const auto draw_separator = [&](qreal position) {
        painter.setPen(QPen(CardLine, 1));
        painter.drawLine(QPointF(left, position), QPointF(right, position));
    };
    qreal y = panel.top() + Edge;
    DrawLine(painter, title_font, {left, y}, Text, title);
    y += LineHeight(title_font) + 5;
    draw_separator(y);
    y += 5;

    const qreal selected_top = selected * SettingHeight;
    row_scroll = std::clamp(row_scroll, selected_top + SettingHeight - visible, selected_top);
    row_scroll = std::clamp(row_scroll, 0.0, wanted - visible);
    const auto first = static_cast<std::size_t>(std::lround(row_scroll / SettingHeight));
    for (std::size_t i = first;
         i < std::min(rows.size(), first + static_cast<std::size_t>(visible_rows)); ++i) {
        const auto& row = rows[i];
        const QRectF rect(left - 9, y, right - left + 18, SettingHeight);
        const bool is_selected = i == selected;
        if (is_selected) {
            DrawBox(painter, rect, Accent, {}, 0, 6);
        }
        const QColor color = !row.is_enabled ? (is_selected ? CardLine : Disabled)
                             : is_selected   ? Ink
                                             : Text;
        const QString value = row.value ? row.value() : QString();
        const qreal text_y = y + (SettingHeight - LineHeight(row_font)) / 2;
        const QString shown_value = Shorten(row_font, value, (right - left) * 0.55);
        const qreal value_width = TextWidth(row_font, shown_value);
        const QString text =
            is_selected && is_confirming ? tr("Press A again: %1").arg(row.label) : row.label;
        DrawLine(painter, row_font, {left, text_y}, color,
                 Shorten(row_font, text, right - left - value_width - 14));
        DrawLine(painter, row_font, {right - value_width, text_y}, color, shown_value);
        AddTarget(painter, rect, [this, i](int direction) {
            if (selected != i) {
                is_confirming = false;
                selected = i;
            }
            const bool is_changed = i < rows.size() && rows[i].change && !rows[i].confirm;
            Press(!is_changed ? A : direction < 0 ? Left : Right);
        });
        y += SettingHeight;
    }
    if (wanted > visible) {
        const QRectF track(panel.right() - 6, y - visible, 3, visible);
        DrawBox(painter, track, Track, {}, 0, 1.5);
        const qreal bar = visible * visible / wanted;
        DrawBox(painter,
                QRectF(track.left(),
                       track.top() + row_scroll / (wanted - visible) * (visible - bar), 3, bar),
                Outline, {}, 0, 1.5);
    }

    y += 5;
    draw_separator(y);
    y += 5;
    const qreal back_x = right - TextWidth(TextFont(SmallSize), tr("B: Back"));
    PaintHint(painter, {back_x, y}, tr("B: Back"), B);
    DrawLine(painter, hint_font, {left, y}, TextSoft, Shorten(hint_font, hint, back_x - left - 12));
}
