// Copyright 2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <optional>
#include <QByteArray>
#include <QNetworkRequest>
#include <QString>
#include <QUrl>

/**
 * Updates for this modified version of Azahar, which come from the releases of its own GitHub
 * repository. Official Azahar releases are only looked up, never installed, because installing one
 * would replace this version.
 *
 * An update is unpacked into a folder inside the install folder, and swapped in while the emulator
 * exits. Windows allows files that are in use to be renamed, so no separate updater is needed.
 */
namespace ForkUpdate {

struct Package {
    /// Release tag, for example better-azahar-2128.0-alpha1-303e6673
    QString release;
    QString url;
    /// Lowercase hex
    QByteArray sha256;
};

/// False for builds that were not made as a release, as those don't know what they are.
bool IsSupported();
/// The release that this build was published as.
QString GetCurrentRelease();
/// The official Azahar version that this build is based on.
QString GetOfficialVersion();
QString GetRepository();

/// Prepares a request to GitHub.
QNetworkRequest MakeRequest(const QUrl& url);

/// Parses GitHub's description of a release. Only accepts downloads from the given repository.
std::optional<Package> ParseRelease(const QByteArray& json, const QString& repository);
/// Returns the tag of the release if it looks like an official Azahar version.
std::optional<QString> ParseOfficialVersion(const QByteArray& json);
/// Compares official versions, for example 2127.1 or 2128.0-alpha1.
bool IsNewerVersion(const QString& version, const QString& than);

/// The folder that updates are downloaded and unpacked to.
QString GetUpdateDir(const QString& install_dir);
/// Must be locked with a QLockFile while the update folder is used. Other running copies clean up
/// the folder otherwise.
QString GetLockPath(const QString& install_dir);
/// Where Unpack expects the downloaded package.
QString GetPackagePath(const QString& install_dir);

/// Unpacks and checks the downloaded package. Doesn't change the installed files. Returns what went
/// wrong for the log, or nothing if it worked.
QString Unpack(const QString& install_dir);
/// Swaps in the unpacked files. Puts everything back if any file can't be replaced.
bool Install(const QString& install_dir);
/// Deletes what is left of an update. Files that are still in use stay until the next time.
void CleanUp(const QString& install_dir);

} // namespace ForkUpdate
