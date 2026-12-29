// Copyright 2018-2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <string>
#include "common/common_types.h"

namespace Core {
class System;
}

namespace Cheats {
class CheatBase {
public:
    virtual ~CheatBase();
    virtual void Execute(Core::System& system, u32 process_id) const = 0;

    virtual bool IsEnabled() const = 0;
    virtual void SetEnabled(bool enabled) = 0;

    /// Whether the user does not want to see it in the quick menu. It can be enabled regardless.
    virtual bool IsHidden() const = 0;
    virtual void SetHidden(bool hidden) = 0;

    virtual std::string GetComments() const = 0;
    virtual std::string GetName() const = 0;
    virtual std::string GetType() const = 0;
    virtual std::string GetCode() const = 0;

    virtual std::string ToString() const = 0;
};
} // namespace Cheats
