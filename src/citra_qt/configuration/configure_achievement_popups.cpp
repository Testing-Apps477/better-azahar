// Copyright 2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <QComboBox>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>
#include "citra_qt/achievement_popup.h"
#include "citra_qt/achievement_sound.h"
#include "citra_qt/configuration/configure_achievement_popups.h"
#include "citra_qt/uisettings.h"

ConfigureAchievementPopups::ConfigureAchievementPopups(AchievementPopup& popup, QWidget* parent)
    : QDialog(parent) {
    setWindowTitle(tr("Achievement Popups"));

    using UISettings::AchievementPopupSize;
    auto& values = UISettings::values;

    auto* look_group = new QGroupBox(tr("Look"), this);
    auto* look_layout = new QFormLayout(look_group);
    look_layout->addRow(
        tr("Size:"),
        CreateComboBox({{tr("Small"), static_cast<int>(AchievementPopupSize::Small)},
                        {tr("Normal"), static_cast<int>(AchievementPopupSize::Normal)},
                        {tr("Large"), static_cast<int>(AchievementPopupSize::Large)},
                        {tr("Extra large"), static_cast<int>(AchievementPopupSize::ExtraLarge)}},
                       values.achievement_popup_size));
    look_layout->addRow(tr("Opacity:"), CreateComboBox({{QStringLiteral("50%"), 50},
                                                        {QStringLiteral("70%"), 70},
                                                        {QStringLiteral("85%"), 85},
                                                        {QStringLiteral("100%"), 100}},
                                                       values.achievement_popup_opacity));

    auto* preview_layout = new QHBoxLayout;
    auto* preview_unlock = new QPushButton(tr("Preview Unlock"), this);
    auto* preview_set_completed = new QPushButton(tr("Preview Set Complete"), this);
    preview_unlock->setAutoDefault(false);
    preview_set_completed->setAutoDefault(false);
    connect(preview_unlock, &QPushButton::clicked, this,
            &ConfigureAchievementPopups::PreviewUnlockRequested);
    connect(preview_set_completed, &QPushButton::clicked, this,
            &ConfigureAchievementPopups::PreviewSetCompletedRequested);
    preview_layout->addWidget(preview_unlock);
    preview_layout->addWidget(preview_set_completed);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::close);

    auto* layout = new QVBoxLayout(this);
    layout->addWidget(look_group);
    layout->addWidget(CreateSoundGroup(
        tr("Unlock sound"), values.achievement_unlock_sound, values.achievement_unlock_sound_path,
        values.achievement_unlock_sound_volume, popup.UnlockSound()));
    layout->addWidget(CreateSoundGroup(
        tr("Set complete sound"), values.achievement_set_sound, values.achievement_set_sound_path,
        values.achievement_set_sound_volume, popup.SetCompletedSound()));
    layout->addLayout(preview_layout);
    layout->addWidget(buttons);
}

QComboBox* ConfigureAchievementPopups::CreateComboBox(const QList<std::pair<QString, int>>& choices,
                                                      Settings::Setting<int>& setting) {
    auto* box = new QComboBox(this);
    for (const auto& [text, value] : choices) {
        box->addItem(text, value);
    }
    box->setCurrentIndex(box->findData(setting.GetValue()));
    connect(box, &QComboBox::currentIndexChanged, this,
            [box, &setting] { setting = box->currentData().toInt(); });
    return box;
}

QGroupBox* ConfigureAchievementPopups::CreateSoundGroup(const QString& title,
                                                        Settings::Setting<bool>& enabled,
                                                        Settings::Setting<std::string>& path,
                                                        Settings::Setting<int>& volume,
                                                        AchievementSound& sound) {
    auto* group = new QGroupBox(title, this);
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
    volume_layout->addWidget(CreateComboBox({{QStringLiteral("10%"), 10},
                                             {QStringLiteral("25%"), 25},
                                             {QStringLiteral("50%"), 50},
                                             {QStringLiteral("75%"), 75},
                                             {QStringLiteral("100%"), 100}},
                                            volume));
    volume_layout->addStretch(1);
    volume_layout->addWidget(test_button);

    auto* layout = new QVBoxLayout(group);
    layout->addLayout(file_layout);
    layout->addLayout(volume_layout);
    return group;
}
