// Copyright 2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>
#include "common/common_types.h"

namespace Achievements {

/// Fills the span with guest memory. Returns false if any part of the range is not mapped.
using MemoryReader = std::function<bool(VAddr address, std::span<u8> output)>;

struct EvalContext {
    const MemoryReader& read;
    /// Added to every base address, see Variant.
    u32 addr_shift = 0;
};

/// A number that is a constant, comes from guest memory or is computed from other values.
class Value {
public:
    virtual ~Value() = default;

    /// Returns nullopt if the value depends on memory that is not mapped.
    virtual std::optional<s64> Get(const EvalContext& context) const = 0;
};

/// A test that is true, false, or unknown (nullopt) if it depends on memory that is not mapped.
class Condition {
public:
    virtual ~Condition() = default;

    virtual std::optional<bool> Test(const EvalContext& context) const = 0;
};

/// Remembers what a value was at the previous check.
class PreviousValue final : public Value {
public:
    explicit PreviousValue(std::shared_ptr<const Value> source_) : source{std::move(source_)} {}

    std::optional<s64> Get(const EvalContext&) const override {
        return previous;
    }

    void Update(const EvalContext& context) {
        previous = source->Get(context);
    }

    void Reset() {
        previous.reset();
    }

private:
    std::shared_ptr<const Value> source;
    std::optional<s64> previous;
};

struct Progress {
    std::shared_ptr<const Value> value;
    s64 target = 0;
};

struct Achievement {
    std::string id;
    std::string title;
    std::string description;
    u32 points = 0;
    /// The title and description are kept secret until the achievement is unlocked.
    bool hidden = false;
    /// Number of consecutive checks the condition has to be true for.
    u32 hold = 0;
    /// ID of the subset that the achievement belongs to, or empty for the main set.
    std::string subset;
    std::shared_ptr<const Condition> condition;
    /// True while an attempt is going on. Only used to show it, not for unlocking.
    std::shared_ptr<const Condition> challenge;
    std::optional<Progress> progress;
    std::vector<std::shared_ptr<PreviousValue>> previous_values;
};

/// A version of the game that has the same data layout at different addresses.
struct Variant {
    std::string name;
    u32 addr_shift = 0;
};

/// An optional change to an instruction of the game, for achievements that need too much luck.
struct Patch {
    std::string id;
    std::string name;
    VAddr address = 0;
    /// The patch is only applied if this is what is in memory.
    u32 original = 0;
    u32 value = 0;
};

/// Extra achievements that are counted and completed separately from the main set.
struct Subset {
    std::string id;
    std::string title;
};

/// The achievements of one game. The file format is documented in dist/achievements/README.md.
struct AchievementSet {
    std::string game;
    std::vector<u64> title_ids;
    std::shared_ptr<const Condition> guard;
    /// Whether a save is loaded, as opposed to empty data that already passes the guard.
    std::shared_ptr<const Condition> save_loaded;
    std::vector<Variant> variants;
    std::vector<Patch> patches;
    std::vector<Subset> subsets;
    std::vector<Achievement> achievements;

    /// Parses the JSON text. Throws std::runtime_error with a readable message if it is not valid.
    static AchievementSet Parse(std::string_view json_text);
};

} // namespace Achievements
