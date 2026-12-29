// Copyright 2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <QObject>
#include <QSoundEffect>
#include <QString>
#include <QTimer>
#include <QUrl>

class QAudioOutput;
class QMediaPlayer;
class QWidget;

/// Plays a built-in sound, or a sound file of the user's choice instead.
class AchievementSound : public QObject {
    Q_OBJECT

public:
    AchievementSound(const QUrl& builtin, QObject* parent);

    /**
     * Plays the sound from the start.
     * @param custom_path Sound file, or empty to play the built-in sound. The built-in sound is
     * also played if the file can not be used.
     * @param volume_percent Volume in relation to the volume of the emulator.
     */
    void Play(const QString& custom_path, int volume_percent);
    void Stop();

    /// Asks for a sound file. Returns an empty string if none was chosen.
    static QString ChooseFile(QWidget* parent, const QString& current_path);

signals:
    /// The chosen file can not be played.
    void CustomFileFailed();

private:
    void CreatePlayer();

    QSoundEffect builtin_effect;
    /// Only created once a file is played, as that loads the media libraries of the system.
    QAudioOutput* audio_output = nullptr;
    QMediaPlayer* player = nullptr;
    QTimer stop_timer;
};
