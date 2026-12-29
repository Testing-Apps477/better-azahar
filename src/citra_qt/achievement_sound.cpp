// Copyright 2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <QAudioDevice>
#include <QAudioOutput>
#include <QFileDialog>
#include <QFileInfo>
#include <QMediaDevices>
#include <QMediaPlayer>
#include <QStandardPaths>
#include "citra_qt/achievement_sound.h"
#include "common/settings.h"

namespace {
constexpr int MaxCustomDurationMs = 20000;
} // namespace

AchievementSound::AchievementSound(const QUrl& builtin, QObject* parent) : QObject(parent) {
    builtin_effect.setSource(builtin);

    stop_timer.setSingleShot(true);
    stop_timer.setInterval(MaxCustomDurationMs);
    connect(&stop_timer, &QTimer::timeout, this, &AchievementSound::Stop);
}

void AchievementSound::Play(const QString& custom_path, int volume_percent) {
    Stop();
    // Some media libraries crash if there is nothing to play the sound on
    if (Settings::values.audio_muted || QMediaDevices::defaultAudioOutput().isNull()) {
        return;
    }
    const float volume =
        Settings::values.volume.GetValue() * static_cast<float>(volume_percent) / 100.0f;
    builtin_effect.setVolume(volume);

    if (custom_path.isEmpty()) {
        builtin_effect.play();
    } else if (!QFileInfo::exists(custom_path)) {
        emit CustomFileFailed();
        builtin_effect.play();
    } else {
        CreatePlayer();
        if (!player->isAvailable()) {
            emit CustomFileFailed();
            builtin_effect.play();
            return;
        }
        audio_output->setVolume(volume);
        player->setSource(QUrl::fromLocalFile(custom_path));
        player->play();
        stop_timer.start();
    }
}

void AchievementSound::Stop() {
    stop_timer.stop();
    builtin_effect.stop();
    if (player) {
        player->stop();
        player->setSource({});
    }
}

void AchievementSound::CreatePlayer() {
    if (player) {
        return;
    }
    audio_output = new QAudioOutput(this);
    player = new QMediaPlayer(this);
    player->setAudioOutput(audio_output);
    // Queued, as the player must not be changed while it is still handling the error
    connect(
        player, &QMediaPlayer::errorOccurred, this,
        [this] {
            // The source is empty if the sound was stopped in the meantime
            if (!player->source().isEmpty()) {
                Stop();
                emit CustomFileFailed();
                builtin_effect.play();
            }
        },
        Qt::QueuedConnection);
}

QString AchievementSound::ChooseFile(QWidget* parent, const QString& current_path) {
    const QString start = QFileInfo::exists(current_path)
                              ? current_path
                              : QStandardPaths::writableLocation(QStandardPaths::MusicLocation);
    return QFileDialog::getOpenFileName(
        parent, tr("Choose Sound"), start,
        tr("Sound files (*.mp3 *.wav *.ogg *.flac *.m4a *.aac *.wma);;All files (*)"));
}
