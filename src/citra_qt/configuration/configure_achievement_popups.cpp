// Copyright 2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QSpinBox>
#include <QTabWidget>
#include <QVBoxLayout>
#include "citra_qt/achievement_popup.h"
#include "citra_qt/achievement_sound.h"
#include "citra_qt/configuration/configure_achievement_popups.h"
#include "citra_qt/uisettings.h"
#include "citra_qt/util/dialog_fit.h"

ConfigureAchievementPopups::ConfigureAchievementPopups(AchievementPopup& popup,
                                                       bool has_games_button, QWidget* parent)
    : QDialog(parent) {
    setWindowTitle(has_games_button ? tr("Achievement Settings") : tr("Achievement Popups"));

    auto* tabs = new QTabWidget(this);
    // Makes the window wide enough for all tabs
    tabs->setUsesScrollButtons(false);
    tabs->addTab(CreateUnlockTab(popup), tr("Achievement Unlocked"));
    tabs->addTab(CreateSetTab(popup), tr("Set Completed"));
    tabs->addTab(CreateTrackerTab(), tr("Trackers and Messages"));

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::close);

    if (has_games_button) {
        auto* games_button =
            buttons->addButton(tr("Game Achievements..."), QDialogButtonBox::ActionRole);
        connect(games_button, &QPushButton::clicked, this, [this] {
            emit GamesRequested();
            close();
        });
    }

    auto* layout = new QVBoxLayout(this);
    layout->addWidget(tabs);
    layout->addWidget(buttons);
    DialogFit::ScrollContents(this);
    DialogFit::KeepOnScreen(this);
}

QWidget* ConfigureAchievementPopups::CreateUnlockTab(AchievementPopup& popup) {
    using UISettings::AchievementPopupPosition;
    auto& values = UISettings::values;

    auto* position = new QComboBox(this);
    for (const auto& [text, value] : {
             std::pair{tr("Top left"), AchievementPopupPosition::TopLeft},
             {tr("Top center"), AchievementPopupPosition::TopCenter},
             {tr("Top right"), AchievementPopupPosition::TopRight},
             {tr("Bottom left"), AchievementPopupPosition::BottomLeft},
             {tr("Bottom center"), AchievementPopupPosition::BottomCenter},
             {tr("Bottom right"), AchievementPopupPosition::BottomRight},
         }) {
        position->addItem(text, static_cast<int>(value));
    }
    position->setCurrentIndex(
        position->findData(values.achievement_unlock_popup_position.GetValue()));
    connect(position, &QComboBox::currentIndexChanged, this, [position, &values] {
        values.achievement_unlock_popup_position = position->currentData().toInt();
    });

    auto* form = new QFormLayout;
    form->addRow(CreateCheckBox(tr("Show the popup"), values.achievement_unlock_popup));
    form->addRow(tr("Position:"), position);
    form->addRow(tr("Size:"), CreateSpinBox(50, 200, 5, QStringLiteral(" %"),
                                            values.achievement_unlock_popup_size));
    form->addRow(tr("Opacity, also of the trackers:"),
                 CreateSpinBox(0, 100, 5, QStringLiteral(" %"), values.achievement_popup_opacity));
    form->addRow(tr("Duration:"),
                 CreateSpinBox(2, 15, 1, tr(" s"), values.achievement_unlock_popup_duration));
    form->addRow(tr("Color, also of the trackers:"),
                 CreateColorButton(values.achievement_unlock_popup_color));

    auto* preview = new QPushButton(tr("Show Preview"), this);
    preview->setAutoDefault(false);
    connect(preview, &QPushButton::clicked, this,
            &ConfigureAchievementPopups::PreviewUnlockRequested);

    auto* tab = new QWidget(this);
    auto* layout = new QVBoxLayout(tab);
    layout->addLayout(form);
    layout->addWidget(
        CreateSoundGroup(values.achievement_unlock_sound, values.achievement_unlock_sound_path,
                         values.achievement_unlock_sound_volume, popup.UnlockSound()));
    layout->addWidget(preview);
    layout->addStretch(1);
    return tab;
}

QWidget* ConfigureAchievementPopups::CreateSetTab(AchievementPopup& popup) {
    auto& values = UISettings::values;
    auto* form = new QFormLayout;
    form->addRow(CreateCheckBox(tr("Show the popup"), values.achievement_set_popup));
    form->addRow(tr("Size:"), CreateSpinBox(50, 150, 5, QStringLiteral(" %"),
                                            values.achievement_set_popup_size));
    form->addRow(tr("Opacity:"), CreateSpinBox(0, 100, 5, QStringLiteral(" %"),
                                               values.achievement_set_popup_opacity));
    form->addRow(tr("Duration:"),
                 CreateSpinBox(3, 30, 1, tr(" s"), values.achievement_set_popup_duration));
    form->addRow(tr("Color:"), CreateColorButton(values.achievement_set_popup_color));

    auto* preview = new QPushButton(tr("Show Preview"), this);
    preview->setAutoDefault(false);
    connect(preview, &QPushButton::clicked, this,
            &ConfigureAchievementPopups::PreviewSetCompletedRequested);

    auto* tab = new QWidget(this);
    auto* layout = new QVBoxLayout(tab);
    layout->addLayout(form);
    layout->addWidget(
        CreateSoundGroup(values.achievement_set_sound, values.achievement_set_sound_path,
                         values.achievement_set_sound_volume, popup.SetCompletedSound()));
    layout->addWidget(preview);
    layout->addStretch(1);
    return tab;
}

QWidget* ConfigureAchievementPopups::CreateTrackerTab() {
    auto& values = UISettings::values;
    auto* form = new QFormLayout;
    form->addRow(CreateCheckBox(tr("Show active challenges at the bottom right"),
                                values.achievement_challenge_trackers));
    form->addRow(CreateCheckBox(tr("Show progress at the bottom right"),
                                values.achievement_progress_trackers));
    form->addRow(tr("Size:"),
                 CreateSpinBox(50, 200, 5, QStringLiteral(" %"), values.achievement_tracker_size));
    form->addRow(CreateCheckBox(tr("Show a message when achievements are being tracked"),
                                values.achievement_game_messages));

    auto* preview = new QPushButton(tr("Show Preview"), this);
    preview->setAutoDefault(false);
    connect(preview, &QPushButton::clicked, this,
            &ConfigureAchievementPopups::PreviewTrackersRequested);

    auto* tab = new QWidget(this);
    auto* layout = new QVBoxLayout(tab);
    layout->addLayout(form);
    layout->addWidget(preview);
    layout->addStretch(1);
    return tab;
}

QCheckBox* ConfigureAchievementPopups::CreateCheckBox(const QString& text,
                                                      Settings::Setting<bool>& setting) {
    auto* box = new QCheckBox(text, this);
    box->setChecked(setting.GetValue());
    connect(box, &QCheckBox::toggled, this, [&setting](bool checked) { setting = checked; });
    return box;
}

QSpinBox* ConfigureAchievementPopups::CreateSpinBox(int minimum, int maximum, int step,
                                                    const QString& suffix,
                                                    Settings::Setting<int>& setting) {
    auto* box = new QSpinBox(this);
    box->setRange(minimum, maximum);
    box->setSingleStep(step);
    box->setSuffix(suffix);
    box->setValue(setting.GetValue());
    connect(box, &QSpinBox::valueChanged, this, [&setting](int value) { setting = value; });
    return box;
}

QPushButton* ConfigureAchievementPopups::CreateColorButton(Settings::Setting<int>& setting) {
    auto* button = new QPushButton(this);
    button->setAutoDefault(false);
    const auto update_color = [button, &setting] {
        const QColor color = QColor::fromRgb(setting.GetValue());
        button->setText(color.name().toUpper());
        QPixmap pixmap(32, 16);
        pixmap.fill(color);
        button->setIcon(pixmap);
    };
    update_color();
    connect(button, &QPushButton::clicked, this, [this, update_color, &setting] {
        const QColor color = QColorDialog::getColor(QColor::fromRgb(setting.GetValue()), this);
        if (color.isValid()) {
            setting = static_cast<int>(color.rgb() & 0xFFFFFF);
            update_color();
        }
    });
    return button;
}

QGroupBox* ConfigureAchievementPopups::CreateSoundGroup(Settings::Setting<bool>& enabled,
                                                        Settings::Setting<std::string>& path,
                                                        Settings::Setting<int>& volume,
                                                        AchievementSound& sound) {
    auto* group = new QGroupBox(tr("Play a sound"), this);
    group->setCheckable(true);
    group->setChecked(enabled.GetValue());
    connect(group, &QGroupBox::toggled, this, [&enabled](bool checked) { enabled = checked; });

    auto* file_label = new QLabel(group);
    file_label->setTextFormat(Qt::PlainText);
    auto* choose_button = new QPushButton(tr("Choose File..."), group);
    auto* builtin_button = new QPushButton(tr("Use Built-in"), group);
    auto* test_button = new QPushButton(tr("Test"), group);
    for (auto* button : {choose_button, builtin_button, test_button}) {
        button->setAutoDefault(false);
    }

    const auto update_file = [this, file_label, builtin_button, &path] {
        const QString file = QString::fromStdString(path.GetValue());
        const QString name = file.isEmpty() ? tr("Built-in sound") : QFileInfo(file).fileName();
        file_label->setText(file_label->fontMetrics().elidedText(name, Qt::ElideMiddle, 260));
        file_label->setToolTip(file);
        builtin_button->setEnabled(!file.isEmpty());
    };
    update_file();

    connect(choose_button, &QPushButton::clicked, this, [this, update_file, &path] {
        const QString file = QFileDialog::getOpenFileName(
            this, tr("Choose Sound"), QString::fromStdString(path.GetValue()),
            tr("Sound files (*.wav *.mp3 *.ogg *.flac *.m4a *.aac *.wma);;All files (*)"));
        if (!file.isEmpty()) {
            path = file.toStdString();
            update_file();
        }
    });
    connect(builtin_button, &QPushButton::clicked, this, [update_file, &path] {
        path = std::string{};
        update_file();
    });
    connect(test_button, &QPushButton::clicked, this, [&sound, &path, &volume] {
        sound.Play(QString::fromStdString(path.GetValue()), volume.GetValue());
    });
    connect(&sound, &AchievementSound::CustomFileFailed, file_label, [file_label] {
        file_label->setText(tr("This file can not be played, using the built-in sound"));
    });

    auto* file_layout = new QHBoxLayout;
    file_layout->addWidget(file_label, 1);
    file_layout->addWidget(choose_button);
    file_layout->addWidget(builtin_button);

    auto* volume_layout = new QHBoxLayout;
    volume_layout->addWidget(new QLabel(tr("Volume, compared to the game:"), group));
    volume_layout->addWidget(CreateSpinBox(0, 100, 5, QStringLiteral(" %"), volume));
    volume_layout->addStretch(1);
    volume_layout->addWidget(test_button);

    auto* layout = new QVBoxLayout(group);
    layout->addLayout(file_layout);
    layout->addLayout(volume_layout);
    return group;
}
