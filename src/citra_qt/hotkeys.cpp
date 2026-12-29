// Copyright 2014-2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <QAction>
#include <QShortcut>
#include <QtGlobal>
#include "citra_qt/hotkeys.h"
#include "citra_qt/uisettings.h"
#include "common/param_package.h"
#include "common/settings.h"
#include "core/frontend/hotkey_filter.h"
#include "input_common/main.h"

HotkeyRegistry::HotkeyRegistry() = default;

HotkeyRegistry::~HotkeyRegistry() = default;

void HotkeyRegistry::SaveHotkeys() {
    UISettings::values.shortcuts.clear();
    for (const auto& group : hotkey_groups) {
        for (const auto& hotkey : group.second) {
            UISettings::values.shortcuts.push_back(
                {hotkey.first, group.first,
                 UISettings::ContextualShortcut({hotkey.second.keyseq.toString(),
                                                 hotkey.second.controller_keyseq,
                                                 hotkey.second.context})});
        }
    }
}

void HotkeyRegistry::UpdateControllerHotkey(const QString& name, Hotkey& hk) {
    const QStringList inputs = hk.controller_keyseq.split(QStringLiteral("||"), Qt::SkipEmptyParts);
    const auto create = [&inputs](qsizetype index) {
        return index < inputs.size()
                   ? Input::CreateDevice<Input::ButtonDevice>(inputs[index].toStdString())
                   : nullptr;
    };
    hk.button_device = create(0);
    hk.button_device2 = create(1);
    if (hk.button_device) {
        buttonMonitor.addButton(name, &hk);
    }
}

void HotkeyRegistry::LoadControllerHotkeys() {
    buttonMonitor.clear();
    const auto& profile = Settings::values.current_input_profile;
    for (auto& [group, hotkeys] : hotkey_groups) {
        for (auto& [name, hk] : hotkeys) {
            const auto it = profile.hotkeys.find(name.toStdString());
            hk.controller_keyseq =
                it == profile.hotkeys.end() ? QString{} : QString::fromStdString(it->second);
            UpdateControllerHotkey(name, hk);
        }
    }
    Input::GetHotkeyFilter().Load(profile);
    buttonMonitor.setHotkeyButton(
        profile.hotkey_button.empty() || profile.hotkey_button == Common::ParamPackage{}.Serialize()
            ? nullptr
            : Input::CreateDevice<Input::ButtonDevice>(profile.hotkey_button));
}

void HotkeyRegistry::LoadHotkeys() {
    // Make sure NOT to use a reference here because it would become invalid once we call
    // beginGroup()
    for (auto shortcut : UISettings::values.shortcuts) {
        Hotkey& hk = hotkey_groups[shortcut.group][shortcut.name];
        hk.keyseq = QKeySequence::fromString(shortcut.shortcut.keyseq, QKeySequence::NativeText);
        hk.context = static_cast<Qt::ShortcutContext>(shortcut.shortcut.context);

        for (auto const& [_, hotkey_shortcut] : hk.shortcuts) {
            if (hotkey_shortcut) {
                hotkey_shortcut->disconnect();
                hotkey_shortcut->setKey(hk.keyseq);
            }
        }
    }
    LoadControllerHotkeys();
}

QShortcut* HotkeyRegistry::GetHotkey(const QString& group, const QString& action, QObject* widget) {
    Hotkey& hk = hotkey_groups[group][action];
    const auto widget_name = widget->objectName();

    if (!hk.shortcuts[widget_name]) {
        hk.shortcuts[widget_name] = new QShortcut(hk.keyseq, widget, nullptr, nullptr, hk.context);
    }

    return hk.shortcuts[widget_name];
}

QKeySequence HotkeyRegistry::GetKeySequence(const QString& group, const QString& action) {
    Hotkey& hk = hotkey_groups[group][action];
    return hk.keyseq;
}

Qt::ShortcutContext HotkeyRegistry::GetShortcutContext(const QString& group,
                                                       const QString& action) {
    Hotkey& hk = hotkey_groups[group][action];
    return hk.context;
}

void HotkeyRegistry::SetAction(const QString& group, const QString& action_name, QAction* action) {
    Hotkey& hk = hotkey_groups[group][action_name];
    hk.action = action;
}

void HotkeyRegistry::SetHoldCallback(const QString& group, const QString& action,
                                     std::function<void(bool)> callback) {
    hotkey_groups[group][action].hold_callback = std::move(callback);
    hold_hotkeys.insert(&hotkey_groups[group][action]);
}

QString HotkeyRegistry::SequenceToString(QString controller_keyseq) {
    if (controller_keyseq.isEmpty())
        return controller_keyseq;
    QStringList keys = controller_keyseq.split(QStringLiteral("||"));
    Common::ParamPackage p1 = Common::ParamPackage(keys.value(0).toStdString());
    QString output = QString::fromStdString(InputCommon::ButtonToText(p1));

    if (keys.length() > 1) {
        output.append(QStringLiteral(" + "));
        p1 = Common::ParamPackage(keys.value(1).toStdString());
        output.append(QString::fromStdString(InputCommon::ButtonToText(p1)));
    }
    return output;
}
