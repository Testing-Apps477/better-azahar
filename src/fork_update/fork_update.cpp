// Copyright 2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <chrono>
#include <compare>
#include <filesystem>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QRegularExpression>
#include <QSslSocket>
#include <QStringList>
#include "fork_update/fork_update.h"

namespace ForkUpdate {

namespace {

const QString PACKAGE_SUFFIX = QStringLiteral("-windows-x64.zip");
const QString EXECUTABLE = QStringLiteral("azahar.exe");
// Names every file of a package, one per line. It is part of the package, so that the next update
// knows which files are no longer needed.
const QString FILE_LIST = QStringLiteral("installed-files.txt");
const QString UPDATE_DIR = QStringLiteral("azahar-update");

// Aborts a request when nothing was received for this long.
constexpr int REQUEST_TIMEOUT_MS = 30 * 1000;
constexpr int UNPACK_TIMEOUT_MS = 5 * 60 * 1000;

struct Version {
    int major = 0;
    int minor = 0;
    int patch = 0;
    // alpha < beta < rc < release
    int stage = 0;
    int stage_number = 0;

    auto operator<=>(const Version&) const = default;
};

std::optional<Version> ParseVersion(const QString& text) {
    static const QRegularExpression pattern(QStringLiteral(
        "^(\\d{1,6})\\.(\\d{1,6})(?:\\.(\\d{1,6}))?(?:-(alpha|beta|rc)(\\d{0,6}))?$"));
    const auto match = pattern.match(text);
    if (!match.hasMatch()) {
        return std::nullopt;
    }
    const QStringList stages{QStringLiteral("alpha"), QStringLiteral("beta"), QStringLiteral("rc")};
    const auto stage = stages.indexOf(match.captured(4));
    return Version{
        .major = match.captured(1).toInt(),
        .minor = match.captured(2).toInt(),
        .patch = match.captured(3).toInt(),
        .stage = static_cast<int>(stage < 0 ? stages.size() : stage),
        .stage_number = match.captured(5).toInt(),
    };
}

/// Whether a listed file is inside of the install folder and doesn't belong to the user.
bool IsSafePath(const QString& path) {
    if (path.contains(QLatin1Char{':'}) || path.contains(QLatin1Char{'\\'})) {
        return false;
    }
    const QStringList parts = path.split(QLatin1Char{'/'});
    if (std::any_of(parts.begin(), parts.end(), [](const QString& part) {
            return part.isEmpty() || part == QStringLiteral(".") || part == QStringLiteral("..");
        })) {
        return false;
    }
    // "user" holds the settings and saves of a portable install.
    return parts[0].compare(QStringLiteral("user"), Qt::CaseInsensitive) != 0 &&
           parts[0].compare(UPDATE_DIR, Qt::CaseInsensitive) != 0;
}

/// Returns an empty list if there is no valid one.
QStringList ReadFileList(const QString& dir) {
    QFile file(dir + QLatin1Char{'/'} + FILE_LIST);
    if (!file.open(QIODevice::ReadOnly)) {
        return {};
    }
    QStringList files;
    while (!file.atEnd()) {
        const QString name = QString::fromUtf8(file.readLine()).trimmed();
        if (name.isEmpty()) {
            continue;
        }
        if (!IsSafePath(name)) {
            return {};
        }
        files.append(name);
    }
    return files;
}

QString GetNewDir(const QString& install_dir) {
    return GetUpdateDir(install_dir) + QStringLiteral("/new");
}

QString GetOldDir(const QString& install_dir) {
    return GetUpdateDir(install_dir) + QStringLiteral("/old");
}

/// Moves a file without copying it, so that this works for files that are in use.
bool Move(const QString& from, const QString& to) {
    if (!QDir().mkpath(QFileInfo(to).path())) {
        return false;
    }
    const std::filesystem::path from_path{from.toStdU16String()};
    const std::filesystem::path to_path{to.toStdU16String()};
    // Virus scanners can hold on to new files for a moment.
    constexpr int attempts = 15;
    for (int i = 0; i < attempts; ++i) {
        std::error_code error;
        std::filesystem::rename(from_path, to_path, error);
        if (!error) {
            return true;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds{200});
    }
    return false;
}

} // Anonymous namespace

bool IsSupported() {
    return !GetCurrentRelease().isEmpty();
}

QString GetCurrentRelease() {
    return QStringLiteral(FORK_RELEASE);
}

QString GetOfficialVersion() {
    return QStringLiteral(FORK_OFFICIAL_VERSION);
}

QString GetRepository() {
    return QStringLiteral(FORK_REPOSITORY);
}

QNetworkRequest MakeRequest(const QUrl& url) {
#ifdef _WIN32
    // Use what comes with Windows, as OpenSSL is not part of the package.
    [[maybe_unused]] static const bool has_backend =
        QSslSocket::setActiveBackend(QStringLiteral("schannel"));
#endif
    QNetworkRequest request(url);
    // GitHub refuses requests that have no user agent.
    request.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("better-azahar"));
    request.setTransferTimeout(REQUEST_TIMEOUT_MS);
    return request;
}

std::optional<Package> ParseRelease(const QByteArray& json, const QString& repository) {
    const QJsonObject root = QJsonDocument::fromJson(json).object();
    Package package;
    package.release = root[QStringLiteral("tag_name")].toString();
    if (package.release.isEmpty()) {
        return std::nullopt;
    }

    const QString url_prefix =
        QStringLiteral("https://github.com/%1/releases/download/").arg(repository);
    const QString digest_prefix = QStringLiteral("sha256:");
    const QJsonArray assets = root[QStringLiteral("assets")].toArray();
    for (const auto& value : assets) {
        const QJsonObject asset = value.toObject();
        if (!asset[QStringLiteral("name")].toString().endsWith(PACKAGE_SUFFIX)) {
            continue;
        }
        package.url = asset[QStringLiteral("browser_download_url")].toString();
        const QString digest = asset[QStringLiteral("digest")].toString();
        // GitHub doesn't always keep the case of the names.
        if (!package.url.startsWith(url_prefix, Qt::CaseInsensitive) ||
            !digest.startsWith(digest_prefix)) {
            return std::nullopt;
        }
        package.sha256 = digest.mid(digest_prefix.size()).toLatin1().toLower();
        return package;
    }
    return std::nullopt;
}

std::optional<QString> ParseOfficialVersion(const QByteArray& json) {
    const QString version =
        QJsonDocument::fromJson(json).object()[QStringLiteral("tag_name")].toString();
    if (!ParseVersion(version)) {
        return std::nullopt;
    }
    return version;
}

bool IsNewerVersion(const QString& version, const QString& than) {
    const auto left = ParseVersion(version);
    const auto right = ParseVersion(than);
    return left && right && *left > *right;
}

QString GetUpdateDir(const QString& install_dir) {
    return install_dir + QLatin1Char{'/'} + UPDATE_DIR;
}

QString GetLockPath(const QString& install_dir) {
    return GetUpdateDir(install_dir) + QStringLiteral("/lock");
}

QString GetPackagePath(const QString& install_dir) {
    return GetUpdateDir(install_dir) + QStringLiteral("/package.zip");
}

QString Unpack(const QString& install_dir) {
    const QString new_dir = GetNewDir(install_dir);
    if (!QDir(new_dir).removeRecursively() || !QDir().mkpath(new_dir)) {
        return QStringLiteral("can't create the folder");
    }

    // Every Windows version that Qt 6 supports comes with a tar that reads zip files.
#ifdef _WIN32
    const QString tar = qEnvironmentVariable("SystemRoot", QStringLiteral("C:\\Windows")) +
                        QStringLiteral("\\System32\\tar.exe");
#else
    const QString tar = QStringLiteral("bsdtar");
#endif
    // Only relative paths are passed, as tar may not support all characters of the full path.
    QProcess process;
    process.setWorkingDirectory(new_dir);
    process.setProcessChannelMode(QProcess::MergedChannels);
    process.start(tar, {QStringLiteral("-xf"), QStringLiteral("../package.zip"),
                        QStringLiteral("--strip-components"), QStringLiteral("1")});
    if (!process.waitForFinished(UNPACK_TIMEOUT_MS)) {
        return QStringLiteral("tar didn't run: ") + process.errorString();
    }
    if (process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0) {
        return QStringLiteral("tar failed with %1: %2")
            .arg(process.exitCode())
            .arg(QString::fromLocal8Bit(process.readAll()).trimmed());
    }
    QFile::remove(GetPackagePath(install_dir));

    const QStringList files = ReadFileList(new_dir);
    for (const QString& required : {EXECUTABLE, FILE_LIST}) {
        if (!files.contains(required)) {
            return required + QStringLiteral(" is not listed");
        }
    }
    for (const QString& file : files) {
        if (!QFileInfo(new_dir + QLatin1Char{'/'} + file).isFile()) {
            return file + QStringLiteral(" is missing");
        }
    }
    return {};
}

bool Install(const QString& install_dir) {
    const QString new_dir = GetNewDir(install_dir);
    const QString old_dir = GetOldDir(install_dir);
    const QStringList old_files = ReadFileList(install_dir);
    QStringList new_files = ReadFileList(new_dir);
    if (new_files.isEmpty() || !QDir(old_dir).removeRecursively()) {
        return false;
    }
    // The executable knows which version it is. It goes last, so that an interrupted update is
    // offered again.
    std::stable_partition(new_files.begin(), new_files.end(),
                          [](const QString& file) { return file != EXECUTABLE; });

    std::vector<std::pair<QString, QString>> moved;
    const auto move = [&moved](const QString& from, const QString& to) {
        if (!Move(from, to)) {
            return false;
        }
        moved.emplace_back(from, to);
        return true;
    };
    const auto retire = [&](const QString& file) {
        const QString installed = install_dir + QLatin1Char{'/'} + file;
        return !QFileInfo::exists(installed) || move(installed, old_dir + QLatin1Char{'/'} + file);
    };

    const bool success =
        std::all_of(new_files.begin(), new_files.end(),
                    [&](const QString& file) {
                        return retire(file) && move(new_dir + QLatin1Char{'/'} + file,
                                                    install_dir + QLatin1Char{'/'} + file);
                    }) &&
        std::all_of(old_files.begin(), old_files.end(), [&](const QString& file) {
            return new_files.contains(file, Qt::CaseInsensitive) || retire(file);
        });
    if (!success) {
        for (auto it = moved.rbegin(); it != moved.rend(); ++it) {
            Move(it->second, it->first);
        }
    }
    return success;
}

void CleanUp(const QString& install_dir) {
    QDir(GetUpdateDir(install_dir)).removeRecursively();
}

} // namespace ForkUpdate
