// Copyright 2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <memory>
#include <vector>
#include <QDialog>
#include <QLabel>
#include <QStringList>
#include "common/param_package.h"
#include "core/frontend/input.h"
#include "input_common/main.h"

class QPushButton;

class ControllerSequenceDialog : public QDialog {
    Q_OBJECT

public:
    explicit ControllerSequenceDialog(QWidget* parent = nullptr);
    ~ControllerSequenceDialog();

    QString GetSequence();
    void closeEvent(QCloseEvent*) override;

private:
    void LaunchPollers();
    void StopPolling();
    void HandleInput(Common::ParamPackage params);
    void StartOver();
    void UpdateText();

    QLabel* textBox;
    QPushButton* ok_button;
    QStringList captured;
    /// Those of the captured buttons that are still pressed
    std::vector<std::unique_ptr<Input::ButtonDevice>> held;
    bool focusNextPrevChild(bool next) override;
    std::vector<std::unique_ptr<InputCommon::Polling::DevicePoller>> device_pollers;
    std::unique_ptr<QTimer> poll_timer;
};
