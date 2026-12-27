// Copyright 2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <memory>
#include <utility>
#include <QAction>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFutureWatcher>
#include <QLockFile>
#include <QMenu>
#include <QMessageBox>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QProcess>
#include <QProgressDialog>
#include <QTimer>
#include <QtConcurrent/QtConcurrentRun>
#include "citra_qt/fork_updater.h"
#include "common/logging/log.h"

namespace {

// Gives the version that was just replaced time to exit, as its files can't be deleted before.
constexpr int CLEAN_UP_DELAY_MS = 10 * 1000;

const QString OFFICIAL_REPOSITORY = QStringLiteral("azahar-emu/azahar");

// These outlive the main window. The lock keeps other running copies away from the update folder.
std::unique_ptr<QLockFile> update_lock;
bool update_ready = false;
bool restart_after_update = false;

QString GetInstallDir() {
    return QCoreApplication::applicationDirPath();
}

QString GetReleasesPage() {
    return QStringLiteral("https://github.com/%1/releases").arg(ForkUpdate::GetRepository());
}

QLockFile::LockError LockUpdateDir() {
    const QString dir = ForkUpdate::GetUpdateDir(GetInstallDir());
    if (!QDir().mkpath(dir)) {
        return QLockFile::PermissionError;
    }
    auto lock = std::make_unique<QLockFile>(dir + QStringLiteral("/lock"));
    lock->setStaleLockTime(0);
    if (!lock->tryLock()) {
        return lock->error();
    }
    update_lock = std::move(lock);
    return QLockFile::NoError;
}

void CleanUpAndUnlock() {
    // Windows can't delete the lock while it is held.
    update_lock.reset();
    ForkUpdate::CleanUp(GetInstallDir());
}

} // Anonymous namespace

void ForkUpdater::AddToMenu(QMenu* menu, QAction* before, QWidget* window,
                            std::function<bool()> is_game_running) {
    if (!ForkUpdate::IsSupported()) {
        return;
    }
    auto* const updater = new ForkUpdater(window, std::move(is_game_running));

    menu->insertSeparator(before);
    const auto add = [&](const QString& text, void (ForkUpdater::*slot)()) {
        auto* const action = new QAction(text, menu);
        action->setMenuRole(QAction::NoRole);
        menu->insertAction(before, action);
        connect(action, &QAction::triggered, updater, slot);
    };
    add(tr("Check for Updates..."), &ForkUpdater::CheckForUpdate);
    add(tr("Check for Official Azahar Release..."), &ForkUpdater::CheckForOfficialRelease);
    menu->insertSeparator(before);

    QTimer::singleShot(CLEAN_UP_DELAY_MS, updater, [] {
        const bool has_leftovers = QDir(ForkUpdate::GetUpdateDir(GetInstallDir())).exists();
        if (!update_lock && has_leftovers && LockUpdateDir() == QLockFile::NoError) {
            CleanUpAndUnlock();
        }
    });
}

void ForkUpdater::InstallPendingUpdate() {
    if (!update_ready) {
        return;
    }
    update_ready = false;

    const bool success = ForkUpdate::Install(GetInstallDir());
    if (success) {
        // The files that were just replaced are still in use. The next start deletes them.
        update_lock.reset();
    } else {
        LOG_ERROR(Frontend, "Could not replace the installed files");
        CleanUpAndUnlock();
        QMessageBox::critical(
            nullptr, tr("Check for Updates"),
            tr("The update couldn't be installed, so your version was not changed. Close all "
               "other copies of Azahar and try again, or download the update here:"
               "<br><a href=\"%1\">%1</a>")
                .arg(GetReleasesPage()));
    }
    if (restart_after_update) {
        QProcess::startDetached(QCoreApplication::applicationFilePath(), {}, GetInstallDir());
    }
}

ForkUpdater::ForkUpdater(QWidget* window_, std::function<bool()> is_game_running_)
    : QObject(window_), window(window_), is_game_running(std::move(is_game_running_)) {}

bool ForkUpdater::ShowProgress(const QString& text) {
    if (progress) {
        return false;
    }
    progress = new QProgressDialog(text, tr("Cancel"), 0, 0, window);
    progress->setWindowTitle(tr("Check for Updates"));
    progress->setWindowModality(Qt::WindowModal);
    progress->setAttribute(Qt::WA_DeleteOnClose);
    progress->setAutoClose(false);
    progress->setAutoReset(false);
    progress->setMinimumDuration(0);
    progress->show();
    return true;
}

void ForkUpdater::HideProgress() {
    if (progress) {
        // Closing it would count as canceling.
        progress->disconnect();
        progress->hide();
        progress->deleteLater();
        progress.clear();
    }
}

void ForkUpdater::GetLatestRelease(const QString& repository,
                                   std::function<void(const QByteArray&)> on_done) {
    if (!ShowProgress(tr("Checking for updates..."))) {
        return;
    }
    QNetworkRequest request = ForkUpdate::MakeRequest(
        QUrl(QStringLiteral("https://api.github.com/repos/%1/releases/latest").arg(repository)));
    request.setRawHeader("Accept", "application/vnd.github+json");
    auto* const reply = network.get(request);
    connect(progress, &QProgressDialog::canceled, reply, &QNetworkReply::abort);
    connect(reply, &QNetworkReply::finished, this, [this, reply, on_done = std::move(on_done)] {
        reply->deleteLater();
        const bool canceled = !progress || progress->wasCanceled();
        HideProgress();
        if (canceled) {
            return;
        }
        if (reply->error() != QNetworkReply::NoError) {
            LOG_ERROR(Frontend, "Could not check for updates: {}",
                      reply->errorString().toStdString());
            ShowCheckFailed();
            return;
        }
        on_done(reply->readAll());
    });
}

void ForkUpdater::CheckForUpdate() {
    if (update_ready) {
        QMessageBox::information(window, tr("Check for Updates"),
                                 tr("An update will be installed when you close Azahar."));
        return;
    }
    GetLatestRelease(ForkUpdate::GetRepository(), [this](const QByteArray& json) {
        const auto package = ForkUpdate::ParseRelease(json, ForkUpdate::GetRepository());
        if (!package) {
            LOG_ERROR(Frontend, "Could not make sense of the latest release");
            ShowCheckFailed();
        } else if (package->release == ForkUpdate::GetCurrentRelease()) {
            QMessageBox::information(window, tr("Check for Updates"),
                                     tr("You have the newest version (%1).").arg(package->release));
        } else {
            Download(*package);
        }
    });
}

void ForkUpdater::CheckForOfficialRelease() {
    GetLatestRelease(OFFICIAL_REPOSITORY, [this](const QByteArray& json) {
        const QString title = tr("Official Azahar Release");
        const QString current = ForkUpdate::GetOfficialVersion();
        const auto newest = ForkUpdate::ParseOfficialVersion(json);
        if (!newest) {
            LOG_ERROR(Frontend, "Could not make sense of the latest official release");
            ShowCheckFailed();
        } else if (ForkUpdate::IsNewerVersion(*newest, current)) {
            QMessageBox::information(
                window, title,
                tr("<h3>Azahar %1 is out</h3>Your version is based on Azahar %2.<br><br>Nothing "
                   "was downloaded or changed. Ask Claude to add Azahar %1 to your version, then "
                   "use <b>Check for Updates</b> to install it.<br><br>"
                   "<a href=\"https://github.com/%3/releases/tag/%1\">See what's new in Azahar</a>")
                    .arg(*newest, current, OFFICIAL_REPOSITORY));
        } else {
            QMessageBox::information(window, title,
                                     tr("There is nothing newer to add. The newest official "
                                        "release is Azahar %1, and your version is based on "
                                        "Azahar %2.")
                                         .arg(*newest, current));
        }
    });
}

void ForkUpdater::Download(const ForkUpdate::Package& package) {
    switch (LockUpdateDir()) {
    case QLockFile::NoError:
        break;
    case QLockFile::LockFailedError:
        ShowUpdateFailed(tr("Another copy of Azahar is already installing an update."));
        return;
    default:
        ShowUpdateFailed(tr("Azahar can't change the files in its own folder. Move it to a folder "
                            "that you can write to, such as Documents."));
        return;
    }

    struct State {
        QFile file;
        QCryptographicHash hash{QCryptographicHash::Sha256};
        bool write_failed = false;
    };
    const auto state = std::make_shared<State>();
    state->file.setFileName(ForkUpdate::GetPackagePath(GetInstallDir()));
    if (!state->file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        CleanUpAndUnlock();
        ShowUpdateFailed(tr("The download couldn't be saved."));
        return;
    }

    ShowProgress(tr("Downloading the update..."));
    auto* const reply = network.get(ForkUpdate::MakeRequest(QUrl(package.url)));
    connect(progress, &QProgressDialog::canceled, reply, &QNetworkReply::abort);
    connect(reply, &QNetworkReply::downloadProgress, progress,
            [dialog = progress.data()](qint64 received, qint64 total) {
                if (total > 0) {
                    dialog->setMaximum(1000);
                    dialog->setValue(static_cast<int>(received * 1000 / total));
                }
            });
    const auto save = [reply, state] {
        const QByteArray data = reply->readAll();
        state->hash.addData(data);
        if (state->file.write(data) != data.size() && !state->write_failed) {
            state->write_failed = true;
            reply->abort();
        }
    };
    connect(reply, &QNetworkReply::readyRead, this, save);
    connect(reply, &QNetworkReply::finished, this, [this, reply, state, package, save] {
        reply->deleteLater();
        if (reply->error() == QNetworkReply::NoError) {
            save();
        }
        state->write_failed |= !state->file.flush();
        state->file.close();
        const bool canceled = !progress || progress->wasCanceled();
        HideProgress();
        if (!canceled && !state->write_failed && reply->error() == QNetworkReply::NoError &&
            state->hash.result().toHex() == package.sha256) {
            Unpack(package);
            return;
        }

        CleanUpAndUnlock();
        if (canceled) {
            return;
        }
        LOG_ERROR(Frontend, "Could not download the update: {}",
                  reply->errorString().toStdString());
        if (state->write_failed) {
            ShowUpdateFailed(tr("The download couldn't be saved. Check that there is enough free "
                                "disk space."));
        } else if (reply->error() != QNetworkReply::NoError) {
            ShowUpdateFailed(tr("The download failed. Make sure you're online, then try again."));
        } else {
            ShowUpdateFailed(tr("The download was damaged. Try again."));
        }
    });
}

void ForkUpdater::Unpack(const ForkUpdate::Package& package) {
    ShowProgress(tr("Unpacking the update..."));
    // This doesn't take long, and can't be interrupted.
    progress->setCancelButton(nullptr);

    auto* const watcher = new QFutureWatcher<QString>(this);
    connect(watcher, &QFutureWatcher<QString>::finished, this, [this, watcher, package] {
        watcher->deleteLater();
        HideProgress();
        if (watcher->result().isEmpty()) {
            OnUpdateReady(package);
            return;
        }
        LOG_ERROR(Frontend, "Could not unpack the update: {}", watcher->result().toStdString());
        CleanUpAndUnlock();
        ShowUpdateFailed(tr("The update couldn't be unpacked. Check that there is enough free "
                            "disk space."));
    });
    watcher->setFuture(QtConcurrent::run(ForkUpdate::Unpack, GetInstallDir()));
}

void ForkUpdater::OnUpdateReady(const ForkUpdate::Package& package) {
    update_ready = true;
    // Never close a running game.
    if (is_game_running()) {
        QMessageBox::information(
            window, tr("Check for Updates"),
            tr("A new version (%1) was downloaded. It will be installed when you close Azahar.")
                .arg(package.release));
        return;
    }
    restart_after_update = true;
    if (!window->close()) {
        restart_after_update = false;
    }
}

void ForkUpdater::ShowCheckFailed() {
    QMessageBox::warning(window, tr("Check for Updates"),
                         tr("Couldn't check for updates. Make sure you're online, then try again "
                            "in a few minutes."));
}

void ForkUpdater::ShowUpdateFailed(const QString& reason) {
    QMessageBox::warning(window, tr("Check for Updates"),
                         tr("%1<br><br>Your version was not changed. You can also download the "
                            "update here:<br><a href=\"%2\">%2</a>")
                             .arg(reason, GetReleasesPage()));
}
