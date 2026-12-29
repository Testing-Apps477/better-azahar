// Copyright 2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <set>
#include <QDir>
#include <QRegularExpression>
#include "citra_qt/util/achievement_games.h"
#include "common/file_util.h"
#include "core/achievements/achievements.h"

std::vector<AchievementGame> FindAchievementGames(Achievements::AchievementEngine& engine) {
    static const QRegularExpression pattern{QStringLiteral("^([0-9A-Fa-f]{16})\\.json$")};
    const QString user_directory =
        QString::fromStdString(FileUtil::GetUserPath(FileUtil::UserPath::AchievementsDir));
    std::set<quint64> title_ids;
    for (const QString& directory : {QStringLiteral(":/achievements"), user_directory}) {
        for (const QString& file : QDir(directory).entryList(QDir::Files)) {
            if (const auto match = pattern.match(file); match.hasMatch()) {
                title_ids.insert(match.captured(1).toULongLong(nullptr, 16));
            }
        }
    }

    std::vector<AchievementGame> games;
    for (const quint64 title_id : title_ids) {
        engine.Load(title_id);
        const auto overview = engine.GetOverview();
        AchievementGame game{
            .title_id = title_id,
            .name = QString::fromStdString(overview.game),
            .total = static_cast<int>(overview.achievements.size()),
        };
        if (game.name.isEmpty()) {
            // The file could not be read. The reason is shown once it is selected.
            game.name = QStringLiteral("%1").arg(title_id, 16, 16, QLatin1Char('0')).toUpper();
        }
        game.unlocked = static_cast<int>(std::ranges::count_if(
            overview.achievements, [](const auto& info) { return info.unlock_time.has_value(); }));
        games.push_back(std::move(game));
    }
    std::ranges::stable_sort(games, [](const auto& left, const auto& right) {
        return left.name.localeAwareCompare(right.name) < 0;
    });
    return games;
}
