// Copyright 2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <QAbstractSpinBox>
#include <QComboBox>
#include <QDialog>
#include <QEvent>
#include <QScreen>
#include <QScrollBar>
#include <QSlider>
#include <QStyle>
#include <QTimer>
#include <QVBoxLayout>
#include "citra_qt/util/dialog_fit.h"

namespace {

constexpr int MinimumPageWidth = 320;
constexpr int MinimumPageHeight = 160;
/// Part of the screen that a dialog may use, in percent.
constexpr int MaximumScreenPart = 92;
/// Used until the window system reports the real size of the title bar and the borders.
constexpr QSize EstimatedFrame{16, 40};

class ScreenFitter final : public QObject {
public:
    explicit ScreenFitter(QDialog* dialog_) : QObject(dialog_), dialog{dialog_} {
        dialog->installEventFilter(this);
    }

    void Fit(const QSize& wanted) {
        const QRect available = dialog->screen()->availableGeometry();
        const QSize frame =
            (dialog->frameGeometry().size() - dialog->size()).expandedTo(EstimatedFrame);
        const QSize limit = available.size() * MaximumScreenPart / 100 - frame;
        // A minimum size that doesn't fit would win over the new size
        dialog->setMinimumSize(dialog->minimumSize().boundedTo(limit));
        dialog->resize(wanted.boundedTo(limit));
    }

private:
    bool eventFilter(QObject* object, QEvent* event) override {
        if (event->type() == QEvent::Show && !event->spontaneous()) {
            // Now that it is on its final screen
            Fit(dialog->size());
            MoveInside();
            // The borders may only be known once the window is there
            QTimer::singleShot(0, this, [this] {
                Fit(dialog->size());
                MoveInside();
            });
        }
        return QObject::eventFilter(object, event);
    }

    void MoveInside() {
        const QRect available = dialog->screen()->availableGeometry();
        const QRect frame = dialog->frameGeometry();
        const int x = std::max(available.left(),
                               std::min(frame.left(), available.right() + 1 - frame.width()));
        const int y = std::max(available.top(),
                               std::min(frame.top(), available.bottom() + 1 - frame.height()));
        if (QPoint(x, y) != frame.topLeft()) {
            dialog->move(x, y);
        }
    }

    QDialog* dialog;
};

} // namespace

PageScrollArea::PageScrollArea(QWidget* page, QWidget* parent) : QScrollArea(parent) {
    setFrameShape(QFrame::NoFrame);
    setWidgetResizable(true);
    setWidget(page);
    // The background of the tab around it
    viewport()->setAutoFillBackground(false);
    page->setAutoFillBackground(false);

    // Scrolling over one of these would change its value
    const auto ignore_wheel = [this](QWidget* widget) {
        widget->setFocusPolicy(Qt::StrongFocus);
        widget->installEventFilter(this);
    };
    std::ranges::for_each(page->findChildren<QComboBox*>(), ignore_wheel);
    std::ranges::for_each(page->findChildren<QAbstractSpinBox*>(), ignore_wheel);
    std::ranges::for_each(page->findChildren<QSlider*>(), ignore_wheel);
}

QSize PageScrollArea::sizeHint() const {
    const QSize size = widget() ? widget()->sizeHint().expandedTo(widget()->minimumSizeHint())
                                : QScrollArea::sizeHint();
    return size + QSize(verticalScrollBar()->sizeHint().width(), 0);
}

QSize PageScrollArea::minimumSizeHint() const {
    return sizeHint().boundedTo(QSize(MinimumPageWidth, MinimumPageHeight));
}

bool PageScrollArea::eventFilter(QObject* object, QEvent* event) {
    // The base class also filters its scroll bars and the page, which have to get the wheel
    if (event->type() == QEvent::Wheel && object != widget() &&
        !qobject_cast<QScrollBar*>(object)) {
        // Not accepted, so that it goes on to the page
        event->ignore();
        return true;
    }
    return QScrollArea::eventFilter(object, event);
}

void DialogFit::ScrollContents(QDialog* dialog) {
    auto* contents_layout = dialog->layout();
    QWidget* buttons = contents_layout->itemAt(contents_layout->count() - 1)->widget();
    Q_ASSERT(buttons);
    contents_layout->removeWidget(buttons);

    // This takes the layout and its widgets from the dialog
    auto* contents = new QWidget;
    contents->setLayout(contents_layout);

    auto* layout = new QVBoxLayout(dialog);
    const QMargins margins = contents_layout->contentsMargins();
    layout->setContentsMargins(0, 0, 0, margins.bottom());
    layout->addWidget(new PageScrollArea(contents, dialog), 1);
    auto* button_layout = new QVBoxLayout;
    button_layout->setContentsMargins(margins.left(), 0, margins.right(), 0);
    button_layout->addWidget(buttons);
    layout->addLayout(button_layout);
}

void DialogFit::KeepOnScreen(QDialog* dialog) {
    auto* fitter = new ScreenFitter(dialog);
    dialog->ensurePolished();
    fitter->Fit(dialog->sizeHint());
}
