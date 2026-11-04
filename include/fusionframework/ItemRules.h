#pragma once
// Engine-free item rules shared by B21 mods (B21_CND and Tales today): curves, source perk conditions and
// effects, attachment durability operations, workbench repair costs and vendor stock rolls. Header-only, so
// each mod compiles its own copy of one source.
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <span>
#include <type_traits>
#include <utility>
#include <vector>

namespace fusionframework::itemrules {

struct CurvePoint {
    float input;
    float value;
};

inline std::optional<float> SampleCurve(std::span<const CurvePoint> points, float input)
{
    if (points.empty() || !std::isfinite(input)) return std::nullopt;
    for (std::size_t i = 0; i < points.size(); ++i) {
        if (!std::isfinite(points[i].input) || !std::isfinite(points[i].value) ||
            (i && points[i - 1].input >= points[i].input)) return std::nullopt;
    }
    if (input <= points.front().input) return points.front().value;
    for (std::size_t i = 1; i < points.size(); ++i) {
        if (input <= points[i].input) {
            const auto fraction = (input - points[i - 1].input) / (points[i].input - points[i - 1].input);
            return std::lerp(points[i - 1].value, points[i].value, fraction);
        }
    }
    return points.back().value;
}

enum class Operation : std::uint8_t { Set = 1, Add = 2, Multiply = 3, MultiplyOnePlusActorValue = 14 };

inline std::optional<float> ApplyOperation(float value, Operation operation, float operand)
{
    if (!std::isfinite(value) || !std::isfinite(operand)) return std::nullopt;
    switch (operation) {
    case Operation::Set: value = operand; break;
    case Operation::Add: value += operand; break;
    case Operation::Multiply: value *= operand; break;
    default: return std::nullopt;
    }
    return std::isfinite(value) ? std::optional(value) : std::nullopt;
}

struct PerkCondition {
    std::uint8_t flags{};
    std::uint8_t tab{};
    std::uint16_t function{};
    std::uint32_t comparison{};
    std::uint32_t parameter1{};
    std::uint32_t parameter2{};
    std::uint32_t runOn{};
    std::uint32_t reference{};
};

using ConditionValue = std::function<std::optional<float>(const PerkCondition&)>;
using GlobalValue = std::function<std::optional<float>(std::uint32_t)>;

inline std::optional<bool> CompareCondition(const PerkCondition& condition,
    const ConditionValue& evaluate, const GlobalValue& global)
{
    if ((condition.flags & 0x1A) != 0 || condition.runOn != 0) return std::nullopt;
    const auto left = evaluate(condition);
    const auto right = (condition.flags & 4) ? global(condition.comparison) :
        std::optional(std::bit_cast<float>(condition.comparison));
    if (!left || !right || !std::isfinite(*left) || !std::isfinite(*right)) return std::nullopt;
    switch (condition.flags >> 5) {
    case 0: return *left == *right;
    case 1: return *left != *right;
    case 2: return *left > *right;
    case 3: return *left >= *right;
    case 4: return *left < *right;
    case 5: return *left <= *right;
    default: return std::nullopt;
    }
}

inline std::optional<bool> ConditionsMatch(std::span<const PerkCondition> conditions,
    const ConditionValue& evaluate, const GlobalValue& global)
{
    for (std::size_t i = 0; i < conditions.size();) {
        bool group = false;
        bool unknown = false;
        const auto tab = conditions[i].tab;
        do {
            const auto& condition = conditions[i++];
            const auto match = CompareCondition(condition, evaluate, global);
            if (!match) unknown = true;
            else group |= *match;
            if (!(condition.flags & 1) || i == conditions.size() || conditions[i].tab != tab) break;
        } while (true);
        if (!group) return unknown ? std::nullopt : std::optional(false);
    }
    return true;
}

enum class EntryPoint : std::uint8_t { ConditionLoss = 163, RepairCost = 166, RepairCondition = 176 };

struct PerkEffect {
    std::uint32_t perk{};
    EntryPoint entry{};
    Operation operation{};
    std::uint8_t priority{};
    float operand{};
    std::vector<PerkCondition> conditions;
    std::uint32_t actorValue{};
};

// procced receives the perk of each applied effect that needed a random roll (Lucky Break and the like).
// A non-float T needs an ApplyOperation(T, Operation, float) overload found by argument-dependent lookup.
template<class T> inline auto ApplyPerks(T initial, EntryPoint entry, std::span<const PerkEffect> effects,
    const std::function<bool(std::uint32_t)>& hasPerk, const ConditionValue& evaluate,
    const GlobalValue& global, bool allowRandom, const GlobalValue& actorValue = {},
    const std::function<void(std::uint32_t)>& procced = {})
{
    using Value = std::conditional_t<std::is_arithmetic_v<T>, float, T>;
    auto value = static_cast<Value>(initial);
    std::vector<const PerkEffect*> applicable;
    for (const auto& effect : effects) {
        if (effect.entry != entry || !hasPerk(effect.perk)) continue;
        if (!allowRandom && std::any_of(effect.conditions.begin(), effect.conditions.end(),
            [](const auto& condition) { return condition.function == 77; })) continue;
        applicable.push_back(&effect);
    }
    std::stable_sort(applicable.begin(), applicable.end(), [](const auto* left, const auto* right) {
        return left->priority < right->priority;
    });
    for (const auto* effect : applicable) {
        if (ConditionsMatch(effect->conditions, evaluate, global) != std::optional(true)) continue;
        if (effect->operation == Operation::MultiplyOnePlusActorValue) {
            const auto actor = actorValue ? actorValue(effect->actorValue) : std::nullopt;
            if (actor && std::isfinite(*actor)) {
                if (const auto changed = ApplyOperation(value, Operation::Multiply, 1 + *actor * effect->operand)) value = *changed;
            }
        } else if (const auto changed = ApplyOperation(value, effect->operation, effect->operand)) {
            value = *changed;
            if (procced && std::any_of(effect->conditions.begin(), effect->conditions.end(),
                [](const auto& condition) { return condition.function == 77; })) procced(effect->perk);
        }
    }
    return value;
}

enum class AttachmentOperation : std::uint8_t { Set = 0, Multiply = 1, Add = 2 };

struct DurabilityModifier {
    AttachmentOperation operation;
    float value;
};

// The source game's GMST fProportionalRepairModifier; the Fallout 4 engine default is 0.25.
inline constexpr float kProportionalRepairModifier = 0.6F;

struct MaterialEntry {
    std::uint32_t component{};
    std::uint32_t count{};
    std::optional<float> countCurve;  // the entry's curve sampled at its own count
    std::optional<float> levelCurve;  // the component's WEAP/ARMO level curve sampled at the item level
};

inline std::int64_t TruncateCount(float value)
{
    return static_cast<std::int64_t>(std::clamp(value, -1.0e6F, 1.0e6F));
}

inline std::int64_t ProportionalCount(std::int64_t count)
{
    // Float32 like the source game: 10 * 0.6f rounds to 6.0f, so the cost is 6, not 7.
    return TruncateCount(std::ceil(static_cast<float>(count) * kProportionalRepairModifier));
}

inline void AddMaterials(std::map<std::uint32_t, std::int64_t>& totals, std::span<const MaterialEntry> entries, bool proportionalLevel)
{
    for (const auto& entry : entries) {
        totals[entry.component] += entry.countCurve ? TruncateCount(*entry.countCurve) : entry.count;
        if (!entry.levelCurve) continue;
        const auto leveled = TruncateCount(*entry.levelCurve);
        totals[entry.component] += proportionalLevel ? ProportionalCount(leveled) : leveled;
    }
}

// Workbench repair cost of a source recipe (BGSConstructibleObject REPM dispatch). A flat price from any condition.
inline std::vector<std::pair<std::uint32_t, std::uint32_t>> RepairMaterials(std::uint8_t method,
    std::span<const MaterialEntry> repair, std::span<const MaterialEntry> crafting, float perkMultiplier)
{
    std::map<std::uint32_t, std::int64_t> totals;
    switch (method) {
    case 0: return {};
    case 2: AddMaterials(totals, repair, false); break;
    case 5: AddMaterials(totals, repair, true); break;
    case 3:
    case 4: {
        if (method == 4) AddMaterials(totals, repair, false);
        std::map<std::uint32_t, std::int64_t> crafted;
        AddMaterials(crafted, crafting, false);
        for (const auto& [component, total] : crafted) totals[component] += ProportionalCount(total);
        break;
    }
    default: AddMaterials(totals, crafting, false); break;
    }
    std::vector<std::pair<std::uint32_t, std::uint32_t>> result;
    for (auto [component, total] : totals) {
        if (total <= 0) continue;
        if (perkMultiplier != 1.0F) total = std::max<std::int64_t>(1, TruncateCount(static_cast<float>(total) * perkMultiplier));
        if (total > 100000) return {};
        result.emplace_back(component, static_cast<std::uint32_t>(total));
    }
    return result;
}

// A special-stock roll: `percent` chance (0-100) for `sample` in [0, 1), at specialty vendors only when asked.
inline bool StockRoll(float sample, float percent, bool specialtyOnly, bool specialty)
{
    return (!specialtyOnly || specialty) && std::isfinite(sample) && sample >= 0 && sample < 1 &&
        std::isfinite(percent) && sample * 100 < std::clamp(percent, 0.0F, 100.0F);
}

}  // namespace fusionframework::itemrules
