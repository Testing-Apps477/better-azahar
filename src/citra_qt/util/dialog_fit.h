// Copyright 2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <QScrollArea>

class QDialog;

/// Shows a page of settings at its full size if there is room for it, and scrolls it otherwise. It
/// lets the window around it be smaller than the page.
class PageScrollArea final : public QScrollArea {
    Q_OBJECT

public:
    explicit PageScrollArea(QWidget* page, QWidget* parent = nullptr);

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

protected:
    bool eventFilter(QObject* object, QEvent* event) override;
};

namespace DialogFit {

/// Scrolls everything in the dialog except for the last item of its layout, which has the buttons.
void ScrollContents(QDialog* dialog);

/// Opens the dialog at its natural size, but never larger than its screen, so that the buttons at
/// the bottom can always be reached. The contents have to be able to shrink.
void KeepOnScreen(QDialog* dialog);

} // namespace DialogFit
