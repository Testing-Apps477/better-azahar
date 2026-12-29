// Copyright 2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <QDialogButtonBox>
#include <QLabel>
#include <QPushButton>
#include <QTimer>
#include <QVBoxLayout>
#include "citra_qt/hotkeys.h"
#include "citra_qt/util/sequence_dialog/controller_sequence_dialog.h"
#include "common/param_package.h"
#include "core/frontend/input.h"

ControllerSequenceDialog::ControllerSequenceDialog(QWidget* parent)
    : QDialog(parent), poll_timer(std::make_unique<QTimer>()) {
    setWindowTitle(tr("Set Controller Hotkey"));

    auto* const buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    ok_button = buttons->button(QDialogButtonBox::Ok);
    auto* const start_over = buttons->addButton(tr("Start Over"), QDialogButtonBox::ResetRole);
    start_over->setAutoDefault(false);
    ok_button->setDefault(true);

    auto* const help = new QLabel(
        tr("Press a button on the controller, or hold one and press a second one. Then click OK."),
        this);
    textBox = new QLabel(this);
    textBox->setAlignment(Qt::AlignCenter);
    QFont font = textBox->font();
    font.setBold(true);
    font.setPointSizeF(font.pointSizeF() * 1.4);
    textBox->setFont(font);
    textBox->setMinimumHeight(textBox->fontMetrics().height() * 3);

    auto* const layout = new QVBoxLayout(this);
    layout->addWidget(help);
    layout->addWidget(textBox);
    layout->addWidget(buttons);

    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(start_over, &QPushButton::clicked, this, &ControllerSequenceDialog::StartOver);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(this, &QDialog::finished, this, [this](int) { StopPolling(); });

    StartOver();
    LaunchPollers();
}

ControllerSequenceDialog::~ControllerSequenceDialog() = default;

QString ControllerSequenceDialog::GetSequence() {
    return captured.join(QStringLiteral("||"));
}

void ControllerSequenceDialog::closeEvent(QCloseEvent*) {
    reject();
}

bool ControllerSequenceDialog::focusNextPrevChild(bool next) {
    return false;
}

void ControllerSequenceDialog::LaunchPollers() {
    device_pollers = InputCommon::Polling::GetPollers(InputCommon::Polling::DeviceType::Button);

    for (auto& poller : device_pollers) {
        poller->Start();
    }

    connect(poll_timer.get(), &QTimer::timeout, this, [this] {
        for (auto& poller : device_pollers) {
            for (auto params = poller->GetNextInput(); params.Has("engine");
                 params = poller->GetNextInput()) {
                HandleInput(std::move(params));
            }
        }
    });
    poll_timer->start(20);
}

void ControllerSequenceDialog::HandleInput(Common::ParamPackage params) {
    if (!params.Has("down")) {
        return;
    }
    params.Erase("down");

    // The events don't always tell when something was released, such as a trigger
    std::erase_if(held, [](const auto& button) { return !button->GetStatus(); });
    if (held.empty()) {
        captured.clear();
    }
    // A second button only counts while the first one is held
    const std::string input = params.Serialize();
    if (captured.size() < 2 && !captured.contains(QString::fromStdString(input))) {
        captured << QString::fromStdString(input);
        held.push_back(Input::CreateDevice<Input::ButtonDevice>(input));
    }
    UpdateText();
}

void ControllerSequenceDialog::StartOver() {
    captured.clear();
    held.clear();
    UpdateText();
}

void ControllerSequenceDialog::UpdateText() {
    textBox->setText(captured.isEmpty() ? tr("Waiting for a button...")
                                        : HotkeyRegistry::SequenceToString(GetSequence()));
    ok_button->setEnabled(!captured.isEmpty());
}

void ControllerSequenceDialog::StopPolling() {
    poll_timer->stop();
    for (auto& poller : device_pollers) {
        poller->Stop();
    }
}