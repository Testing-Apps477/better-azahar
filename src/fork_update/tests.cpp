// Copyright 2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <initializer_list>
#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QLockFile>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QProcess>
#include <QStandardPaths>
#include <QStringList>
#include <QTemporaryDir>
#include <catch2/catch_test_macros.hpp>
#include "fork_update/fork_update.h"

namespace {

const QString REPOSITORY = QStringLiteral("owner/fork");

QByteArray MakeRelease(const char* url, const char* digest) {
    return QByteArray(R"({"tag_name":"better-azahar-2","assets":[
        {"name":"source.tar.xz","browser_download_url":"https://github.com/x","digest":null},
        {"name":"better-azahar-2-windows-x64.zip","browser_download_url":")") +
           url + R"(","digest":")" + digest + R"("}]})";
}

void Write(const QString& path, const QByteArray& contents) {
    REQUIRE(QDir().mkpath(QFileInfo(path).path()));
    QFile file(path);
    REQUIRE(file.open(QIODevice::WriteOnly));
    REQUIRE(file.write(contents) == contents.size());
}

QByteArray Read(const QString& path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray("missing");
}

/// An install folder with an unpacked update next to it.
struct Fixture {
    QTemporaryDir temp;
    QString dir = temp.path() + QStringLiteral("/My Azahár");
    QString new_dir = ForkUpdate::GetUpdateDir(dir) + QStringLiteral("/new");

    Fixture() {
        Write(dir + QStringLiteral("/azahar.exe"), "old");
        Write(dir + QStringLiteral("/plugins/a.dll"), "old");
        Write(dir + QStringLiteral("/plugins/removed.dll"), "old");
        Write(dir + QStringLiteral("/user/config/qt-config.ini"), "settings");
        Write(dir + QStringLiteral("/notes.txt"), "mine");
        Write(dir + QStringLiteral("/installed-files.txt"),
              "azahar.exe\ninstalled-files.txt\nplugins/a.dll\nplugins/removed.dll\n");

        Write(new_dir + QStringLiteral("/azahar.exe"), "new");
        Write(new_dir + QStringLiteral("/plugins/a.dll"), "new");
        Write(new_dir + QStringLiteral("/plugins/sub/added.dll"), "new");
        WriteNewList("azahar.exe\ninstalled-files.txt\nplugins/a.dll\nplugins/sub/added.dll\n");
    }

    void WriteNewList(const QByteArray& list) const {
        Write(new_dir + QStringLiteral("/installed-files.txt"), list);
    }

    QByteArray Installed(const char* file) const {
        return Read(dir + QLatin1Char{'/'} + QString::fromUtf8(file));
    }

    void CheckUnchanged() const {
        CHECK(Installed("azahar.exe") == "old");
        CHECK(Installed("plugins/a.dll") == "old");
        CHECK(Installed("plugins/removed.dll") == "old");
        CHECK(Installed("plugins/sub/added.dll") == "missing");
        CHECK(Installed("user/config/qt-config.ini") == "settings");
    }
};

} // Anonymous namespace

TEST_CASE("ForkUpdate reads releases", "[fork_update]") {
    const char* const url = "https://github.com/Owner/fork/releases/download/better-azahar-2/a.zip";

    const auto package = ForkUpdate::ParseRelease(MakeRelease(url, "sha256:00FF"), REPOSITORY);
    REQUIRE(package);
    CHECK(package->release == QStringLiteral("better-azahar-2"));
    CHECK(package->url == QString::fromUtf8(url));
    CHECK(package->sha256 == "00ff");

    CHECK_FALSE(ForkUpdate::ParseRelease(MakeRelease(url, ""), REPOSITORY));
    CHECK_FALSE(ForkUpdate::ParseRelease(
        MakeRelease("https://github.com/other/fork/releases/download/a.zip", "sha256:00"),
        REPOSITORY));
    CHECK_FALSE(ForkUpdate::ParseRelease(R"({"tag_name":"a","assets":[]})", REPOSITORY));
    CHECK_FALSE(ForkUpdate::ParseRelease(R"({"message":"rate limit exceeded"})", REPOSITORY));
    CHECK_FALSE(ForkUpdate::ParseRelease("<html>", REPOSITORY));
}

TEST_CASE("ForkUpdate compares official versions", "[fork_update]") {
    CHECK(ForkUpdate::ParseOfficialVersion(R"({"tag_name":"2127.1.1"})") ==
          QStringLiteral("2127.1.1"));
    CHECK_FALSE(ForkUpdate::ParseOfficialVersion(R"({"tag_name":"nightly"})"));
    CHECK_FALSE(ForkUpdate::ParseOfficialVersion("{}"));

    const QStringList ascending{
        QStringLiteral("2127.1"),        QStringLiteral("2127.1.1"),
        QStringLiteral("2127.10"),       QStringLiteral("2128.0-alpha1"),
        QStringLiteral("2128.0-alpha2"), QStringLiteral("2128.0-beta1"),
        QStringLiteral("2128.0-rc1"),    QStringLiteral("2128.0"),
    };
    for (qsizetype i = 0; i < ascending.size(); ++i) {
        for (qsizetype j = 0; j < ascending.size(); ++j) {
            CHECK(ForkUpdate::IsNewerVersion(ascending[i], ascending[j]) == (i > j));
        }
    }
    CHECK_FALSE(ForkUpdate::IsNewerVersion(QStringLiteral("2128.0"), QString{}));
}

TEST_CASE("ForkUpdate installs an unpacked update", "[fork_update]") {
    const Fixture fixture;
    REQUIRE(ForkUpdate::Install(fixture.dir));

    CHECK(fixture.Installed("azahar.exe") == "new");
    CHECK(fixture.Installed("plugins/a.dll") == "new");
    CHECK(fixture.Installed("plugins/sub/added.dll") == "new");
    CHECK(fixture.Installed("plugins/removed.dll") == "missing");
    CHECK(fixture.Installed("user/config/qt-config.ini") == "settings");
    CHECK(fixture.Installed("notes.txt") == "mine");

    ForkUpdate::CleanUp(fixture.dir);
    CHECK_FALSE(QFileInfo::exists(ForkUpdate::GetUpdateDir(fixture.dir)));
}

TEST_CASE("ForkUpdate goes back to the old files if one can't be replaced", "[fork_update]") {
    const Fixture fixture;
    // Listed, but not there. It comes after files that can be replaced.
    fixture.WriteNewList("installed-files.txt\nplugins/a.dll\nplugins/gone.dll\nazahar.exe\n");
    CHECK_FALSE(ForkUpdate::Install(fixture.dir));
    fixture.CheckUnchanged();
}

TEST_CASE("ForkUpdate refuses files outside of its folder", "[fork_update]") {
    for (const char* const path :
         {"../a.dll", "/a.dll", "C:/a.dll", "plugins\\..\\..\\a.dll", "plugins//a.dll",
          "User/config/qt-config.ini", "azahar-update/lock"}) {
        INFO(path);
        const Fixture fixture;
        fixture.WriteNewList(QByteArray("azahar.exe\ninstalled-files.txt\n") + path + "\n");
        CHECK_FALSE(ForkUpdate::Install(fixture.dir));
        fixture.CheckUnchanged();
    }
}

TEST_CASE("ForkUpdate refuses a broken package", "[fork_update]") {
#ifndef _WIN32
    if (QStandardPaths::findExecutable(QStringLiteral("bsdtar")).isEmpty()) {
        SKIP("bsdtar is not installed");
    }
#endif
    const Fixture fixture;
    Write(ForkUpdate::GetPackagePath(fixture.dir), "not a zip");
    CHECK_FALSE(ForkUpdate::Unpack(fixture.dir).isEmpty());
    fixture.CheckUnchanged();
}

// Installs a real package over a copy of the emulator that is running, which can only be tested on
// Windows. The release workflow runs this, see .github/workflows/release.yml.
TEST_CASE("ForkUpdate updates a real install", "[.fork_update_real]") {
    const QString dir = qEnvironmentVariable("FORK_UPDATE_TEST_INSTALL");
    const QString package = qEnvironmentVariable("FORK_UPDATE_TEST_PACKAGE");
    const QString executable = dir + QStringLiteral("/azahar.exe");
    REQUIRE(QFileInfo(executable).isFile());

    const auto start = [&](QProcess& process) {
        process.setWorkingDirectory(dir);
        process.start(executable, QStringList{});
        REQUIRE(process.waitForStarted());
        // Still running after this means that it found all of its files.
        REQUIRE_FALSE(process.waitForFinished(5000));
    };
    const auto stop = [](QProcess& process) {
        process.kill();
        REQUIRE(process.waitForFinished());
    };

    // Make the installed copy differ from the package.
    Write(dir + QStringLiteral("/user/marker.txt"), "mine");
    Write(dir + QStringLiteral("/scripting/removed.txt"), "old");
    const QByteArray list = Read(dir + QStringLiteral("/installed-files.txt"));
    Write(dir + QStringLiteral("/installed-files.txt"), list + "scripting/removed.txt\n");
    const QByteArray expected = Read(executable);
    Write(executable, expected + "old");

    QProcess old_process;
    start(old_process);

    REQUIRE(QDir().mkpath(ForkUpdate::GetUpdateDir(dir)));
    QLockFile lock(ForkUpdate::GetLockPath(dir));
    REQUIRE(lock.tryLock());
    // The running copy cleans up 10 seconds after it started, but has to leave a locked folder
    // alone.
    REQUIRE_FALSE(old_process.waitForFinished(7000));
    REQUIRE(QFile::copy(package, ForkUpdate::GetPackagePath(dir)));
    REQUIRE(ForkUpdate::Unpack(dir).toStdString() == "");
    REQUIRE(ForkUpdate::Install(dir));

    CHECK(Read(executable) == expected);
    CHECK(Read(dir + QStringLiteral("/installed-files.txt")) == list);
    CHECK_FALSE(QFileInfo::exists(dir + QStringLiteral("/scripting/removed.txt")));
    CHECK(Read(dir + QStringLiteral("/user/marker.txt")) == "mine");

    // The new version has to start while the old one is still there, then delete its files.
    lock.unlock();
    QProcess new_process;
    start(new_process);
    stop(old_process);
    QElapsedTimer timer;
    timer.start();
    while (QFileInfo::exists(ForkUpdate::GetUpdateDir(dir)) && timer.elapsed() < 30000) {
        REQUIRE_FALSE(new_process.waitForFinished(500));
    }
    CHECK_FALSE(QFileInfo::exists(ForkUpdate::GetUpdateDir(dir)));
    stop(new_process);
}

// Checks that the package has what it needs for secure connections.
TEST_CASE("ForkUpdate can reach GitHub", "[.fork_update_network]") {
    int argc = 1;
    char name[] = "tests";
    char* argv[] = {name, nullptr};
    const QCoreApplication app(argc, argv);

    QNetworkAccessManager network;
    const auto get = [&](const QString& url) {
        auto* const reply = network.get(ForkUpdate::MakeRequest(QUrl(url)));
        QEventLoop loop;
        QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
        loop.exec();
        INFO(url.toStdString());
        INFO(reply->errorString().toStdString());
        CHECK(reply->error() == QNetworkReply::NoError);
        const QByteArray data = reply->readAll();
        reply->deleteLater();
        return data;
    };

    get(QStringLiteral("https://api.github.com/zen"));
    // Downloads of releases redirect to another host.
    const QString file = qEnvironmentVariable("FORK_UPDATE_TEST_DOWNLOAD");
    if (!file.isEmpty()) {
        CHECK_FALSE(get(file).isEmpty());
    }
}
