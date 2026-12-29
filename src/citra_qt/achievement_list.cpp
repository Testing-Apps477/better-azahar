// Copyright 2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <utility>
#include <QCheckBox>
#include <QComboBox>
#include <QDateTime>
#include <QDialogButtonBox>
#include <QLabel>
#include <QListWidget>
#include <QLocale>
#include <QMenu>
#include <QMessageBox>
#include <QPainter>
#include <QProgressBar>
#include <QPushButton>
#include <QStyledItemDelegate>
#include <QVBoxLayout>
#include "citra_qt/achievement_list.h"
#include "core/achievements/achievements.h"

namespace {

constexpr int RefreshIntervalMs = 1000;
constexpr int IconSize = 48;
constexpr int Margin = 10;
constexpr int DetailWidth = 130;

enum Role {
    TitleRole = Qt::UserRole,
    DescriptionRole,
    DetailRole,
    PointsRole,
    UnlockedRole,
    IconRole,
    /// What the icon was made for, to only make it again if needed.
    IconKeyRole,
    IdRole,
};

/// Draws the icon, the title above the description, and the points above the unlock date.
class AchievementDelegate : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const override {
        const int text_width = TextWidth(option.widget ? option.widget->width() : 0);
        const QRect description =
            option.fontMetrics.boundingRect(QRect(0, 0, text_width, 1000), Qt::TextWordWrap,
                                            index.data(DescriptionRole).toString());
        const int text_height = QFontMetrics(TitleFont(option)).height() + description.height();
        return {0, std::max(IconSize, text_height) + 2 * Margin};
    }

    void paint(QPainter* painter, const QStyleOptionViewItem& option,
               const QModelIndex& index) const override {
        const bool unlocked = index.data(UnlockedRole).toBool();
        const QRect area = option.rect.adjusted(Margin, Margin, -Margin, -Margin);

        painter->save();
        if (option.state & QStyle::State_Selected) {
            QColor highlight = option.palette.color(QPalette::Highlight);
            highlight.setAlpha(60);
            painter->fillRect(option.rect, highlight);
        }
        painter->setRenderHint(QPainter::SmoothPixmapTransform);
        painter->drawPixmap(QRect(area.topLeft(), QSize(IconSize, IconSize)),
                            index.data(IconRole).value<QPixmap>());

        const QFont title_font = TitleFont(option);
        const int title_height = QFontMetrics(title_font).height();
        const QRect text(area.left() + IconSize + Margin, area.top(),
                         TextWidth(option.rect.width()), area.height());
        const QRect detail(area.right() - DetailWidth, area.top(), DetailWidth, area.height());

        painter->setPen(option.palette.color(QPalette::Text));
        painter->setOpacity(unlocked ? 1.0 : 0.7);
        painter->setFont(title_font);
        painter->drawText(text, Qt::AlignLeft | Qt::AlignTop, index.data(TitleRole).toString());
        painter->setFont(option.font);
        painter->drawText(text.adjusted(0, title_height, 0, 0), Qt::TextWordWrap,
                          index.data(DescriptionRole).toString());
        painter->drawText(detail, Qt::AlignRight | Qt::AlignTop, index.data(PointsRole).toString());
        painter->drawText(detail.adjusted(0, title_height, 0, 0), Qt::AlignRight | Qt::AlignTop,
                          index.data(DetailRole).toString());

        painter->setOpacity(0.2);
        painter->drawLine(option.rect.bottomLeft(), option.rect.bottomRight());
        painter->restore();
    }

private:
    static int TextWidth(int row_width) {
        return std::max(100, row_width - IconSize - DetailWidth - 5 * Margin);
    }

    static QFont TitleFont(const QStyleOptionViewItem& option) {
        QFont font = option.font;
        font.setBold(true);
        return font;
    }
};

} // namespace

AchievementListDialog::AchievementListDialog(Achievements::AchievementEngine& engine_,
                                             IconProvider icon_provider_, QWidget* parent)
    : QDialog(parent), engine{engine_}, icon_provider{std::move(icon_provider_)} {
    setWindowTitle(tr("Achievements"));
    resize(620, 640);

    game_box = new QComboBox(this);
    connect(game_box, &QComboBox::activated, this, [this](int index) {
        emit GameSelected(games[index].title_id);
        list->clearSelection();
        Refresh();
    });

    game_label = new QLabel(this);
    game_label->setTextFormat(Qt::PlainText);
    QFont game_font = game_label->font();
    game_font.setPointSizeF(game_font.pointSizeF() * 1.4);
    game_font.setBold(true);
    game_label->setFont(game_font);

    summary_label = new QLabel(this);
    summary_label->setTextFormat(Qt::PlainText);
    summary_label->setWordWrap(true);

    progress_bar = new QProgressBar(this);

    list = new QListWidget(this);
    list->setItemDelegate(new AchievementDelegate(list));
    list->setSelectionMode(QAbstractItemView::ExtendedSelection);
    list->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(list, &QListWidget::customContextMenuRequested, this,
            [this](const QPoint& position) { ShowResetMenu(list->mapToGlobal(position)); });
    list->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    list->setResizeMode(QListView::Adjust);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::close);

    auto* popups_button = buttons->addButton(tr("Popups..."), QDialogButtonBox::ActionRole);
    connect(popups_button, &QPushButton::clicked, this,
            &AchievementListDialog::PopupSettingsRequested);
    auto* reset_button = buttons->addButton(tr("Reset..."), QDialogButtonBox::ActionRole);
    connect(reset_button, &QPushButton::clicked, this, [this, reset_button] {
        ShowResetMenu(reset_button->mapToGlobal(QPoint(0, reset_button->height())));
    });

    auto* layout = new QVBoxLayout(this);
    layout->addWidget(game_box);
    layout->addWidget(game_label);
    layout->addWidget(summary_label);
    layout->addWidget(progress_bar);
    layout->addWidget(list, 1);
    patch_layout = new QVBoxLayout;
    layout->addLayout(patch_layout);
    layout->addWidget(buttons);

    connect(&refresh_timer, &QTimer::timeout, this, &AchievementListDialog::Refresh);
    refresh_timer.start(RefreshIntervalMs);
    Refresh();
}

void AchievementListDialog::SetGames(std::vector<AchievementGame> games_) {
    games = std::move(games_);
    game_box->clear();
    for (const auto& game : games) {
        game_box->addItem(game.name);
    }
    Refresh();
}

void AchievementListDialog::Refresh() {
    const auto overview = engine.GetOverview();
    // It can also be changed in the list over the game list
    const auto shown = std::ranges::find(games, overview.title_id, &AchievementGame::title_id);
    game_box->setVisible(games.size() > 1);
    game_box->setCurrentIndex(shown == games.end() ? -1 : static_cast<int>(shown - games.begin()));
    const int count = static_cast<int>(overview.achievements.size());
    RefreshPatches(overview);

    game_label->setVisible(count > 0);
    progress_bar->setVisible(count > 0);
    list->setVisible(count > 0);
    if (count == 0) {
        summary_label->setText(overview.error.empty()
                                   ? tr("There are no achievements for this game.")
                                   : tr("The achievements for this game could not be loaded: %1")
                                         .arg(QString::fromStdString(overview.error)));
        return;
    }

    // Items are updated in place to keep the scroll position
    while (list->count() > count) {
        delete list->takeItem(list->count() - 1);
    }
    while (list->count() < count) {
        list->addItem(new QListWidgetItem);
    }

    int unlocked_count = 0;
    u64 unlocked_points = 0;
    u64 total_points = 0;
    for (int i = 0; i < count; ++i) {
        const auto& info = overview.achievements[i];
        const bool unlocked = info.unlock_time.has_value();
        const bool secret = info.hidden && !unlocked;

        total_points += info.points;
        QString detail;
        if (unlocked) {
            ++unlocked_count;
            unlocked_points += info.points;
            detail = QLocale().toString(QDateTime::fromSecsSinceEpoch(*info.unlock_time).date(),
                                        QLocale::ShortFormat);
        } else if (info.waiting_after_reset) {
            detail = tr("Reset");
        } else if (info.progress && !secret) {
            detail = QStringLiteral("%1 / %2")
                         .arg(std::clamp<s64>(*info.progress, 0, info.progress_target))
                         .arg(info.progress_target);
        }

        auto* item = list->item(i);
        item->setData(TitleRole,
                      secret ? tr("Hidden achievement") : QString::fromStdString(info.title));
        item->setData(DescriptionRole, secret ? tr("Keep playing to find out what this is.")
                                              : QString::fromStdString(info.description));
        item->setData(DetailRole, detail);
        item->setData(PointsRole, tr("%1 points").arg(info.points));
        item->setData(UnlockedRole, unlocked);
        item->setData(IdRole, QString::fromStdString(info.id));
        item->setToolTip(info.waiting_after_reset
                             ? tr("This is still done in the current save. It can be earned again "
                                  "in a new game or an earlier save.")
                             : QString());
        const QString icon_key = QStringLiteral("%1/%2/%3")
                                     .arg(overview.title_id)
                                     .arg(QString::fromStdString(info.id))
                                     .arg(unlocked);
        if (item->data(IconKeyRole).toString() != icon_key) {
            item->setData(IconKeyRole, icon_key);
            item->setData(IconRole, icon_provider(overview.title_id, info));
        }
    }

    game_label->setText(QString::fromStdString(overview.game));
    summary_label->setText(tr("%1 of %2 unlocked · %3 of %4 points")
                               .arg(unlocked_count)
                               .arg(count)
                               .arg(unlocked_points)
                               .arg(total_points));
    if (overview.completion_time && unlocked_count == count) {
        const auto date = QDateTime::fromSecsSinceEpoch(*overview.completion_time).date();
        summary_label->setText(
            tr("Set complete! You unlocked all %1 achievements and earned %2 points on %3.")
                .arg(count)
                .arg(total_points)
                .arg(QLocale().toString(date, QLocale::ShortFormat)));
    }
    progress_bar->setRange(0, count);
    progress_bar->setValue(unlocked_count);
}

void AchievementListDialog::RefreshPatches(const Achievements::Overview& overview) {
    // The set is replaced if another game is started while the dialog is open
    if (patch_boxes.size() != overview.patches.size()) {
        for (auto* box : patch_boxes) {
            delete box;
        }
        patch_boxes.clear();
        for (std::size_t i = 0; i < overview.patches.size(); ++i) {
            auto* box = new QCheckBox(this);
            connect(box, &QCheckBox::clicked, this, [this, box](bool checked) {
                engine.SetPatchEnabled(box->property("patch_id").toString().toStdString(), checked);
            });
            patch_layout->addWidget(box);
            patch_boxes.push_back(box);
        }
    }

    for (std::size_t i = 0; i < patch_boxes.size(); ++i) {
        const auto& patch = overview.patches[i];
        const bool compatible = patch.status != Achievements::PatchStatus::Incompatible;
        const QString name = QString::fromStdString(patch.name);
        auto* box = patch_boxes[i];
        box->setProperty("patch_id", QString::fromStdString(patch.id));
        box->setText(compatible ? name
                                : tr("%1 (does not work with this version of the game)").arg(name));
        box->setEnabled(compatible);
        box->setChecked(patch.enabled && compatible);
    }
}

void AchievementListDialog::ShowResetMenu(const QPoint& position) {
    QStringList selected;
    QStringList all;
    for (int i = 0; i < list->count(); ++i) {
        const auto* item = list->item(i);
        if (!item->data(UnlockedRole).toBool()) {
            continue;
        }
        all.push_back(item->data(IdRole).toString());
        if (item->isSelected()) {
            selected.push_back(all.back());
        }
    }

    QMenu menu(this);
    auto* reset_selected =
        menu.addAction(selected.isEmpty() ? tr("Reset Selected (select unlocked ones first)")
                                          : tr("Reset Selected (%1)").arg(selected.size()));
    reset_selected->setEnabled(!selected.isEmpty());
    auto* reset_all = menu.addAction(tr("Reset All (%1)").arg(all.size()));
    reset_all->setEnabled(!all.isEmpty());

    const auto* chosen = menu.exec(position);
    if (chosen == reset_selected) {
        ConfirmReset(selected);
    } else if (chosen == reset_all) {
        ConfirmReset(all);
    }
}

void AchievementListDialog::ConfirmReset(const QStringList& ids) {
    const auto answer = QMessageBox::question(
        this, tr("Reset Achievements"),
        tr("Lock achievements again? Selected: %1. Their unlock dates are lost.\n\n"
           "Most of them can only be earned again in a new game or an earlier save, as what they "
           "ask for is already done in the current one. Your save is not changed.")
            .arg(ids.size()),
        QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
    if (answer != QMessageBox::Yes) {
        return;
    }
    std::vector<std::string> list_of_ids;
    for (const auto& id : ids) {
        list_of_ids.push_back(id.toStdString());
    }
    engine.ResetAchievements(list_of_ids);
    list->clearSelection();
    Refresh();
}
