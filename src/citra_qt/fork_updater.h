// Copyright 2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <functional>
#include <QCoreApplication>
#include <QNetworkAccessManager>
#include <QObject>
#include <QPointer>
#include "fork_update/fork_update.h"

class QAction;
class QMenu;
class QNetworkReply;
class QProgressDialog;
class QWidget;

/// The update buttons of this modified version of Azahar. See fork_update/fork_update.h.
class ForkUpdater : public QObject {
    Q_OBJECT

public:
    /// Adds the buttons to a menu, unless this build was not made as a release.
    static void AddToMenu(QMenu* menu, QAction* before, QWidget* window,
                          std::function<bool()> is_game_running);

    /// Installs a downloaded update. Call this after the main window is gone.
    static void InstallPendingUpdate();

private:
    ForkUpdater(QWidget* window, std::function<bool()> is_game_running);

    /// Looks for a new build of this version, then downloads and installs it.
    void CheckForUpdate();
    /// Only tells the user whether there is a new official Azahar release.
    void CheckForOfficialRelease();

    /// Shows a small window while something runs. Returns false if one is already shown.
    bool ShowProgress(const QString& text);
    void HideProgress();
    /// Gets a release from GitHub's API, and passes it to on_done unless the user cancels.
    void GetLatestRelease(const QString& repository,
                          std::function<void(const QByteArray&)> on_done);
    void Download(const ForkUpdate::Package& package);
    void Unpack(const ForkUpdate::Package& package);
    void OnUpdateReady(const ForkUpdate::Package& package);
    void ShowCheckFailed();
    void ShowUpdateFailed(const QString& reason);

    QWidget* window;
    std::function<bool()> is_game_running;
    QNetworkAccessManager network;
    QPointer<QProgressDialog> progress;
};
