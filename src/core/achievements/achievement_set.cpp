// Copyright 2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <array>
#include <bit>
#include <charconv>
#include <initializer_list>
#include <limits>
#include <stdexcept>
#include <unordered_set>
#include <utility>
#include <fmt/format.h>
#include <json.hpp>
#include "core/achievements/achievement_set.h"

namespace Achievements {

namespace {

using Json = nlohmann::json;

constexpr u32 FormatVersion = 1;
constexpr u32 DefaultHold = 3;
constexpr std::size_t MaxRangeSize = 0x10000;
constexpr int MaxDepth = 32;

template <typename... Args>
[[noreturn]] void Fail(fmt::format_string<Args...> format, Args&&... args) {
    throw std::runtime_error(fmt::format(format, std::forward<Args>(args)...));
}

u32 LoadLittleEndian(std::span<const u8> bytes) {
    u32 result = 0;
    for (std::size_t i = 0; i < bytes.size(); ++i) {
        result |= static_cast<u32>(bytes[i]) << (8 * i);
    }
    return result;
}

/// A guest address, optionally reached by following pointers.
struct Location {
    u32 address = 0;
    std::vector<u32> pointer_offsets;

    std::optional<u32> Resolve(const EvalContext& context) const {
        u32 result = address + context.addr_shift;
        for (const u32 offset : pointer_offsets) {
            std::array<u8, sizeof(u32)> pointer;
            if (!context.read(result, pointer)) {
                return std::nullopt;
            }
            result = LoadLittleEndian(pointer) + offset;
        }
        return result;
    }

    bool Read(const EvalContext& context, std::span<u8> output) const {
        const auto resolved = Resolve(context);
        return resolved && context.read(*resolved, output);
    }
};

class ConstantValue final : public Value {
public:
    explicit ConstantValue(s64 value_) : value{value_} {}

    std::optional<s64> Get(const EvalContext&) const override {
        return value;
    }

private:
    s64 value;
};

class MemoryValue final : public Value {
public:
    MemoryValue(Location location_, std::size_t size_, u32 mask_)
        : location{std::move(location_)}, size{size_}, mask{mask_} {}

    std::optional<s64> Get(const EvalContext& context) const override {
        std::array<u8, sizeof(u32)> buffer;
        const auto bytes = std::span{buffer}.first(size);
        if (!location.Read(context, bytes)) {
            return std::nullopt;
        }
        return LoadLittleEndian(bytes) & mask;
    }

private:
    Location location;
    std::size_t size;
    u32 mask;
};

/// Counts the bits set in a range. Several ranges are combined with OR first.
class BitCountValue final : public Value {
public:
    BitCountValue(std::vector<Location> locations_, std::size_t length_, std::vector<u8> mask_)
        : locations{std::move(locations_)}, length{length_}, mask{std::move(mask_)} {}

    std::optional<s64> Get(const EvalContext& context) const override {
        std::vector<u8> combined(length);
        std::vector<u8> bytes(length);
        for (const auto& location : locations) {
            if (!location.Read(context, bytes)) {
                return std::nullopt;
            }
            for (std::size_t i = 0; i < length; ++i) {
                combined[i] |= bytes[i];
            }
        }
        s64 count = 0;
        for (std::size_t i = 0; i < length; ++i) {
            const u8 byte = mask.empty() ? combined[i] : static_cast<u8>(combined[i] & mask[i]);
            count += std::popcount(byte);
        }
        return count;
    }

private:
    std::vector<Location> locations;
    std::size_t length;
    std::vector<u8> mask;
};

/// Counts the used entries in a list of (u16 item, u16 quantity) pairs.
class SlotCountValue final : public Value {
public:
    static constexpr std::size_t SlotSize = 4;

    SlotCountValue(Location location_, std::size_t slots_)
        : location{std::move(location_)}, slots{slots_} {}

    std::optional<s64> Get(const EvalContext& context) const override {
        std::vector<u8> bytes(slots * SlotSize);
        if (!location.Read(context, bytes)) {
            return std::nullopt;
        }
        s64 count = 0;
        for (std::size_t i = 0; i < bytes.size(); i += SlotSize) {
            const bool has_item = (bytes[i] | bytes[i + 1]) != 0;
            const bool has_quantity = (bytes[i + 2] | bytes[i + 3]) != 0;
            count += has_item && has_quantity;
        }
        return count;
    }

private:
    Location location;
    std::size_t slots;
};

class SumValue final : public Value {
public:
    explicit SumValue(std::vector<std::shared_ptr<const Value>> values_)
        : values{std::move(values_)} {}

    std::optional<s64> Get(const EvalContext& context) const override {
        // Clamped instead of wrapping around
        constexpr s64 max = std::numeric_limits<s64>::max();
        constexpr s64 min = std::numeric_limits<s64>::min();
        s64 sum = 0;
        for (const auto& value : values) {
            const auto term = value->Get(context);
            if (!term) {
                return std::nullopt;
            }
            if (*term > 0 && sum > max - *term) {
                sum = max;
            } else if (*term < 0 && sum < min - *term) {
                sum = min;
            } else {
                sum += *term;
            }
        }
        return sum;
    }

private:
    std::vector<std::shared_ptr<const Value>> values;
};

enum class CompareOp { Equal, NotEqual, Less, LessEqual, Greater, GreaterEqual };

class CompareCondition final : public Condition {
public:
    CompareCondition(std::shared_ptr<const Value> left_, CompareOp op_,
                     std::shared_ptr<const Value> right_)
        : left{std::move(left_)}, op{op_}, right{std::move(right_)} {}

    std::optional<bool> Test(const EvalContext& context) const override {
        const auto lhs = left->Get(context);
        if (!lhs) {
            return std::nullopt;
        }
        const auto rhs = right->Get(context);
        if (!rhs) {
            return std::nullopt;
        }
        switch (op) {
        case CompareOp::Equal:
            return *lhs == *rhs;
        case CompareOp::NotEqual:
            return *lhs != *rhs;
        case CompareOp::Less:
            return *lhs < *rhs;
        case CompareOp::LessEqual:
            return *lhs <= *rhs;
        case CompareOp::Greater:
            return *lhs > *rhs;
        case CompareOp::GreaterEqual:
            return *lhs >= *rhs;
        }
        return std::nullopt;
    }

private:
    std::shared_ptr<const Value> left;
    CompareOp op;
    std::shared_ptr<const Value> right;
};

class AllCondition final : public Condition {
public:
    explicit AllCondition(std::vector<std::shared_ptr<const Condition>> conditions_)
        : conditions{std::move(conditions_)} {}

    std::optional<bool> Test(const EvalContext& context) const override {
        for (const auto& condition : conditions) {
            const auto result = condition->Test(context);
            if (!result || !*result) {
                return result;
            }
        }
        return true;
    }

private:
    std::vector<std::shared_ptr<const Condition>> conditions;
};

class AnyCondition final : public Condition {
public:
    explicit AnyCondition(std::vector<std::shared_ptr<const Condition>> conditions_)
        : conditions{std::move(conditions_)} {}

    std::optional<bool> Test(const EvalContext& context) const override {
        std::optional<bool> combined = false;
        for (const auto& condition : conditions) {
            const auto result = condition->Test(context);
            if (!result) {
                combined.reset();
            } else if (*result) {
                return true;
            }
        }
        return combined;
    }

private:
    std::vector<std::shared_ptr<const Condition>> conditions;
};

class NotCondition final : public Condition {
public:
    explicit NotCondition(std::shared_ptr<const Condition> condition_)
        : condition{std::move(condition_)} {}

    std::optional<bool> Test(const EvalContext& context) const override {
        const auto result = condition->Test(context);
        return result ? std::optional{!*result} : std::nullopt;
    }

private:
    std::shared_ptr<const Condition> condition;
};

const Json& Require(const Json& object, const char* key) {
    if (!object.is_object()) {
        Fail("expected an object with \"{}\"", key);
    }
    const auto it = object.find(key);
    if (it == object.end()) {
        Fail("\"{}\" is missing", key);
    }
    return *it;
}

/// Typos in a file would otherwise silently change what it means.
void CheckKeys(const Json& object, std::initializer_list<std::string_view> allowed) {
    if (!object.is_object()) {
        Fail("expected an object, found {}", object.type_name());
    }
    for (const auto& item : object.items()) {
        if (std::find(allowed.begin(), allowed.end(), item.key()) == allowed.end()) {
            Fail("unknown entry \"{}\"", item.key());
        }
    }
}

const Json& RequireArray(const Json& json, std::string_view name) {
    if (!json.is_array() || json.empty()) {
        Fail("\"{}\" must be a list with at least one entry", name);
    }
    return json;
}

std::string ParseString(const Json& json, std::string_view name) {
    if (!json.is_string()) {
        Fail("\"{}\" must be text", name);
    }
    return json.get<std::string>();
}

u64 ParseHexDigits(std::string_view digits, std::string_view text) {
    u64 value = 0;
    const auto [end, error] =
        std::from_chars(digits.data(), digits.data() + digits.size(), value, 16);
    if (digits.empty() || error != std::errc{} || end != digits.data() + digits.size()) {
        Fail("\"{}\" is not a valid hexadecimal number", text);
    }
    return value;
}

s64 ParseNumber(const Json& json) {
    constexpr u64 max = static_cast<u64>(std::numeric_limits<s64>::max());
    if (json.is_number_unsigned()) {
        if (json.get<u64>() > max) {
            Fail("{} is too large", json.get<u64>());
        }
        return json.get<s64>();
    }
    if (json.is_number_integer()) {
        return json.get<s64>();
    }
    if (json.is_string()) {
        const auto text = json.get<std::string>();
        if (text.starts_with("0x")) {
            const u64 value = ParseHexDigits(std::string_view{text}.substr(2), text);
            if (value > max) {
                Fail("{} is too large", text);
            }
            return static_cast<s64>(value);
        }
    }
    Fail("{} is not a whole number or a \"0x\" string", json.dump());
}

u32 ParseU32(const Json& json, std::string_view name) {
    const s64 value = ParseNumber(json);
    if (value < 0 || value > std::numeric_limits<u32>::max()) {
        Fail("\"{}\" is out of range", name);
    }
    return static_cast<u32>(value);
}

std::size_t ParseLength(const Json& json, std::string_view name, std::size_t max) {
    const u32 length = ParseU32(json, name);
    if (length == 0 || length > max) {
        Fail("\"{}\" must be between 1 and {}", name, max);
    }
    return length;
}

Location ParseLocation(const Json& object, const Json& address) {
    Location location{.address = ParseU32(address, "addr")};
    if (const auto it = object.find("pointer"); it != object.end()) {
        for (const auto& offset : RequireArray(*it, "pointer")) {
            location.pointer_offsets.push_back(ParseU32(offset, "pointer"));
        }
    }
    return location;
}

/// Parses the values and conditions of one achievement, and collects its previous values.
class ExpressionParser {
public:
    std::shared_ptr<const Condition> ParseCondition(const Json& json, int depth = 0) {
        CheckDepth(depth);
        if (json.contains("all")) {
            CheckKeys(json, {"all"});
            return std::make_shared<AllCondition>(ParseConditions(json["all"], "all", depth));
        }
        if (json.contains("any")) {
            CheckKeys(json, {"any"});
            return std::make_shared<AnyCondition>(ParseConditions(json["any"], "any", depth));
        }
        if (json.contains("not")) {
            CheckKeys(json, {"not"});
            return std::make_shared<NotCondition>(ParseCondition(json["not"], depth + 1));
        }
        CheckKeys(json, {"left", "op", "right"});
        auto left = ParseValue(Require(json, "left"), depth + 1);
        const CompareOp op = ParseOp(Require(json, "op"));
        auto right = ParseValue(Require(json, "right"), depth + 1);
        return std::make_shared<CompareCondition>(std::move(left), op, std::move(right));
    }

    std::shared_ptr<const Value> ParseValue(const Json& json, int depth = 0) {
        CheckDepth(depth);
        if (!json.is_object()) {
            return std::make_shared<ConstantValue>(ParseNumber(json));
        }
        if (json.contains("read")) {
            return ParseMemoryValue(json);
        }
        if (json.contains("count_bits")) {
            CheckKeys(json, {"count_bits"});
            return ParseBitCount(json["count_bits"]);
        }
        if (json.contains("count_slots")) {
            CheckKeys(json, {"count_slots"});
            const Json& range = json["count_slots"];
            CheckKeys(range, {"addr", "slots", "pointer"});
            const std::size_t slots = ParseLength(Require(range, "slots"), "slots",
                                                  MaxRangeSize / SlotCountValue::SlotSize);
            return std::make_shared<SlotCountValue>(ParseLocation(range, Require(range, "addr")),
                                                    slots);
        }
        if (json.contains("sum")) {
            CheckKeys(json, {"sum"});
            std::vector<std::shared_ptr<const Value>> values;
            for (const auto& value : RequireArray(json["sum"], "sum")) {
                values.push_back(ParseValue(value, depth + 1));
            }
            return std::make_shared<SumValue>(std::move(values));
        }
        if (json.contains("prev")) {
            CheckKeys(json, {"prev"});
            auto value = std::make_shared<PreviousValue>(ParseValue(json["prev"], depth + 1));
            previous_values.push_back(value);
            return value;
        }
        Fail("unknown value {}", json.dump());
    }

    std::vector<std::shared_ptr<PreviousValue>> previous_values;

private:
    static void CheckDepth(int depth) {
        if (depth > MaxDepth) {
            Fail("conditions are nested too deeply");
        }
    }

    std::vector<std::shared_ptr<const Condition>> ParseConditions(const Json& json,
                                                                  std::string_view name,
                                                                  int depth) {
        std::vector<std::shared_ptr<const Condition>> conditions;
        for (const auto& condition : RequireArray(json, name)) {
            conditions.push_back(ParseCondition(condition, depth + 1));
        }
        return conditions;
    }

    static CompareOp ParseOp(const Json& json) {
        static constexpr std::array<std::pair<std::string_view, CompareOp>, 6> ops{{
            {"==", CompareOp::Equal},
            {"!=", CompareOp::NotEqual},
            {"<", CompareOp::Less},
            {"<=", CompareOp::LessEqual},
            {">", CompareOp::Greater},
            {">=", CompareOp::GreaterEqual},
        }};
        const auto text = ParseString(json, "op");
        for (const auto& [name, op] : ops) {
            if (name == text) {
                return op;
            }
        }
        Fail("unknown comparison \"{}\"", text);
    }

    static std::shared_ptr<const Value> ParseMemoryValue(const Json& json) {
        CheckKeys(json, {"read", "addr", "mask", "pointer"});
        const auto type = ParseString(json["read"], "read");
        std::size_t size;
        if (type == "u8") {
            size = 1;
        } else if (type == "u16") {
            size = 2;
        } else if (type == "u32") {
            size = 4;
        } else {
            Fail("unknown type \"{}\"", type);
        }
        const auto mask = json.find("mask");
        return std::make_shared<MemoryValue>(ParseLocation(json, Require(json, "addr")), size,
                                             mask == json.end() ? std::numeric_limits<u32>::max()
                                                                : ParseU32(*mask, "mask"));
    }

    static std::shared_ptr<const Value> ParseBitCount(const Json& range) {
        CheckKeys(range, {"addr", "addrs", "length", "mask", "pointer"});
        if (range.contains("addr") == range.contains("addrs")) {
            Fail("\"count_bits\" needs either \"addr\" or \"addrs\"");
        }
        const std::size_t length = ParseLength(Require(range, "length"), "length", MaxRangeSize);

        std::vector<Location> locations;
        if (range.contains("addr")) {
            locations.push_back(ParseLocation(range, range["addr"]));
        } else {
            for (const auto& address : RequireArray(range["addrs"], "addrs")) {
                locations.push_back(ParseLocation(range, address));
            }
        }

        std::vector<u8> mask;
        if (const auto it = range.find("mask"); it != range.end()) {
            const auto text = ParseString(*it, "mask");
            if (text.size() != length * 2) {
                Fail("\"mask\" must have two digits for each of the {} bytes", length);
            }
            for (std::size_t i = 0; i < text.size(); i += 2) {
                mask.push_back(
                    static_cast<u8>(ParseHexDigits(std::string_view{text}.substr(i, 2), text)));
            }
        }
        return std::make_shared<BitCountValue>(std::move(locations), length, std::move(mask));
    }
};

Achievement ParseAchievement(const Json& json) {
    CheckKeys(json, {"id", "title", "description", "points", "hidden", "subset", "condition",
                     "hold", "challenge", "progress"});
    Achievement achievement;
    achievement.id = ParseString(Require(json, "id"), "id");
    achievement.title = ParseString(Require(json, "title"), "title");
    achievement.description = ParseString(Require(json, "description"), "description");
    achievement.points = ParseU32(Require(json, "points"), "points");
    if (const auto it = json.find("hidden"); it != json.end()) {
        if (!it->is_boolean()) {
            Fail("\"hidden\" must be true or false");
        }
        achievement.hidden = it->get<bool>();
    }
    if (const auto it = json.find("subset"); it != json.end()) {
        achievement.subset = ParseString(*it, "subset");
    }
    const auto hold = json.find("hold");
    achievement.hold = hold == json.end() ? DefaultHold : ParseU32(*hold, "hold");
    if (achievement.hold == 0) {
        Fail("\"hold\" must be at least 1");
    }

    ExpressionParser parser;
    achievement.condition = parser.ParseCondition(Require(json, "condition"));
    if (const auto it = json.find("challenge"); it != json.end()) {
        achievement.challenge = parser.ParseCondition(*it);
    }
    if (const auto it = json.find("progress"); it != json.end()) {
        CheckKeys(*it, {"value", "target"});
        achievement.progress = Progress{
            .value = parser.ParseValue(Require(*it, "value")),
            .target = ParseNumber(Require(*it, "target")),
        };
        if (achievement.progress->target <= 0) {
            Fail("\"target\" must be at least 1");
        }
    }
    achievement.previous_values = std::move(parser.previous_values);
    return achievement;
}

/// Parses an optional condition that applies to the whole set.
std::shared_ptr<const Condition> ParseSetCondition(const Json& json, const char* key) {
    const auto it = json.find(key);
    if (it == json.end()) {
        return nullptr;
    }
    ExpressionParser parser;
    auto condition = parser.ParseCondition(*it);
    if (!parser.previous_values.empty()) {
        Fail("\"prev\" can not be used in \"{}\"", key);
    }
    return condition;
}

AchievementSet ParseSet(const Json& json) {
    // Checked first, as a newer format may have entries that are not known here
    if (ParseNumber(Require(json, "format_version")) != FormatVersion) {
        Fail("this version of the file format is not supported");
    }
    CheckKeys(json, {"format_version", "game", "title_ids", "guard", "save_loaded", "variants",
                     "patches", "subsets", "achievements"});

    AchievementSet set;
    set.game = ParseString(Require(json, "game"), "game");
    for (const auto& title_id : RequireArray(Require(json, "title_ids"), "title_ids")) {
        const auto text = ParseString(title_id, "title_ids");
        if (text.size() != 16) {
            Fail("title ID \"{}\" must have 16 digits", text);
        }
        set.title_ids.push_back(ParseHexDigits(text, text));
    }
    set.guard = ParseSetCondition(json, "guard");
    set.save_loaded = ParseSetCondition(json, "save_loaded");
    if (const auto it = json.find("variants"); it != json.end()) {
        if (!set.guard) {
            Fail("\"variants\" needs a \"guard\" to choose between them");
        }
        for (const auto& variant : RequireArray(*it, "variants")) {
            CheckKeys(variant, {"name", "addr_shift"});
            set.variants.push_back({
                .name = ParseString(Require(variant, "name"), "name"),
                .addr_shift = ParseU32(Require(variant, "addr_shift"), "addr_shift"),
            });
        }
    }

    if (const auto it = json.find("patches"); it != json.end()) {
        if (!set.guard) {
            Fail("\"patches\" needs a \"guard\" to know the version of the game");
        }
        std::unordered_set<std::string> patch_ids;
        for (const auto& entry : RequireArray(*it, "patches")) {
            CheckKeys(entry, {"id", "name", "addr", "original", "value"});
            Patch patch{
                .id = ParseString(Require(entry, "id"), "id"),
                .name = ParseString(Require(entry, "name"), "name"),
                .address = ParseU32(Require(entry, "addr"), "addr"),
                .original = ParseU32(Require(entry, "original"), "original"),
                .value = ParseU32(Require(entry, "value"), "value"),
            };
            if (patch.address % sizeof(u32) != 0) {
                Fail("the address of a patch must be a multiple of 4");
            }
            if (!patch_ids.insert(patch.id).second) {
                Fail("the patch ID \"{}\" is used more than once", patch.id);
            }
            set.patches.push_back(std::move(patch));
        }
    }

    std::unordered_set<std::string> subset_ids;
    if (const auto it = json.find("subsets"); it != json.end()) {
        for (const auto& entry : RequireArray(*it, "subsets")) {
            CheckKeys(entry, {"id", "title"});
            Subset subset{
                .id = ParseString(Require(entry, "id"), "id"),
                .title = ParseString(Require(entry, "title"), "title"),
            };
            if (subset.id.empty() || !subset_ids.insert(subset.id).second) {
                Fail("the subset ID \"{}\" is empty or used more than once", subset.id);
            }
            set.subsets.push_back(std::move(subset));
        }
    }

    std::unordered_set<std::string> ids;
    std::size_t index = 0;
    for (const auto& entry : RequireArray(Require(json, "achievements"), "achievements")) {
        ++index;
        try {
            auto achievement = ParseAchievement(entry);
            if (!ids.insert(achievement.id).second) {
                Fail("the ID \"{}\" is used more than once", achievement.id);
            }
            if (!achievement.subset.empty() && !subset_ids.contains(achievement.subset)) {
                Fail("there is no subset \"{}\"", achievement.subset);
            }
            set.achievements.push_back(std::move(achievement));
        } catch (const std::runtime_error& error) {
            Fail("achievement {}: {}", index, error.what());
        }
    }
    return set;
}

} // namespace

AchievementSet AchievementSet::Parse(std::string_view json_text) {
    try {
        return ParseSet(Json::parse(json_text));
    } catch (const Json::exception& error) {
        throw std::runtime_error(error.what());
    }
}

} // namespace Achievements
