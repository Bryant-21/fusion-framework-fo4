#pragma once
// Pure rules of the condition engine (Condition.h): health clamps, wear and repair-on-hit, which worn stack a hand
// holds, and the attack/enemy bookkeeping. No RE types; tested by fusionframework_condition_tests.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace fusionframework::condition {

// Which of the `matches` worn stacks that fit an equipped weapon belongs to hand `equipIndex` (0 right, 1 left). One
// match is the answer. Two weapons split from one stack share object and instance data, so both fit both hands, and the
// engine keeps no record of which stack is in which hand (a stack's slot bits index the weapon's own equip slots,
// BGSEquipType::GetEquipSlot, not the hand).
// shortcut: stack order, so twins' conditions can swap hands when a stack is put away or reordered; upgrade if
// lefthand::Equip ever records the stack it equipped.
inline std::optional<std::size_t> WornStack(std::size_t matches, std::uint32_t equipIndex)
{
    if (matches == 1) return 0;
    return matches == 2 && equipIndex < 2 ? std::optional<std::size_t>{equipIndex} : std::nullopt;
}

// 0 broken, 1 full, up to 2 overrepaired.
inline float Health(float value)
{
    return std::isfinite(value) ? std::clamp(value, 0.0F, 2.0F) : 1.0F;
}

inline float Wear(float health, float loss)
{
    return std::isfinite(loss) && loss > 0 ? std::max(0.0F, Health(health) - loss) : Health(health);
}

inline float ApplyConditionLoss(float health, float loss)
{
    if (!std::isfinite(loss)) return Health(health);
    if (loss >= 0) return Wear(health, loss);
    // Repair-on-hit perks may restore normal condition but must not erase an overrepair bonus.
    return std::max(Health(health), std::min(1.0F, Health(health) - loss));
}

struct WearResult {
    float health;
    bool broke;
};

inline WearResult ApplyUse(float health, float loss, bool usedByPlayer)
{
    const auto before = Health(health);
    const auto after = usedByPlayer ? ApplyConditionLoss(before, loss) : before;
    return {after, before > 0.0F && after == 0.0F};
}

inline bool CanEquip(float health)
{
    return Health(health) > 0.0F;
}

// The engine's own power armor wear (health lost on a limb hit) becomes `loss * multiplier + offset`. A positive
// result (wear, not repair) is then scaled by `wearScale`.
struct PowerArmorLoss {
    float multiplier{1.0F};
    float offset{};
    float wearScale{1.0F};
};

inline float ScalePowerArmorLoss(float loss, const PowerArmorLoss& rule)
{
    const float result = loss * rule.multiplier + rule.offset;
    return result > 0 ? result * rule.wearScale : result;
}

// The piece's condition after a hit the engine would take from `health` to `requested`; `hitLoss` is what the hit costs
// before the engine caps it at the condition left. A rule that shrinks the capped loss could never reach 0.
inline float PowerArmorHealth(float health, float requested, float hitLoss, const PowerArmorLoss& rule)
{
    return ApplyConditionLoss(health, ScalePowerArmorLoss(std::max(health - requested, hitLoss), rule));
}

// The engine's fPowerArmorLimb... game settings, at their shipped values.
struct LimbDamageSettings {
    float damageFactor{0.25F};
    float damageBase{};
    float armorFactor{1.0F};
    float armorBase{};
    float reductionExponent{0.5F};
    float minimumReduction{0.01F};
    float maximumReduction{0.85F};
};

// Durability points a hit takes off the armor piece it lands on, by the engine's power armor formula. `damage` is the hit
// before resistance; `resistance` the piece's rating and matching typed resistances plus the wearer's own.
inline float LimbArmorDamage(float damage, float resistance, const LimbDamageSettings& settings = {})
{
    if (!(resistance > 0)) return damage;
    const float armor = settings.armorFactor * resistance + settings.armorBase;
    const float reduction = 1.0F - std::pow((settings.damageFactor * damage + settings.damageBase) / (armor == 0 ? 1.0F : armor),
        settings.reductionExponent);
    return damage * (1.0F - std::max(settings.minimumReduction, std::min(reduction, settings.maximumReduction)));
}

struct EnemyConditionState {
    bool initialized{};
    std::unordered_set<std::uint32_t> protectedObjects;
};

class EnemyConditionLedger {
public:
    bool Begin(std::uint32_t actor, bool teammate)
    {
        if (!actor || teammate) return false;
        auto& state = actors[actor];
        if (state.initialized) return false;
        state.initialized = true;
        return true;
    }

    void ProtectTransfer(std::uint32_t actor, std::uint32_t object)
    {
        if (actor && object) actors[actor].protectedObjects.insert(object);
    }

    bool Protected(std::uint32_t actor, std::uint32_t object) const
    {
        const auto found = actors.find(actor);
        return found != actors.end() && found->second.protectedObjects.contains(object);
    }

    void ResetInventory(std::uint32_t actor)
    {
        if (const auto found = actors.find(actor); found != actors.end()) found->second.initialized = false;
    }

    void Erase(std::uint32_t actor) { actors.erase(actor); }

    std::vector<std::uint32_t> Encode() const
    {
        std::vector<std::uint32_t> words;
        for (const auto& [actor, state] : actors) {
            words.insert(words.end(), {actor, state.initialized ? 1U : 0U, static_cast<std::uint32_t>(state.protectedObjects.size())});
            words.insert(words.end(), state.protectedObjects.begin(), state.protectedObjects.end());
        }
        return words;
    }

    static std::optional<EnemyConditionLedger> Decode(std::span<const std::uint32_t> words,
        const std::function<std::optional<std::uint32_t>(std::uint32_t)>& resolve)
    {
        EnemyConditionLedger restored;
        std::unordered_set<std::uint32_t> seen;
        for (std::size_t i = 0; i < words.size();) {
            if (words.size() - i < 3 || words[i + 1] > 1 || words[i + 2] > words.size() - i - 3 ||
                !seen.insert(words[i]).second) return std::nullopt;
            const auto actor = resolve(words[i]);
            const auto initialized = words[i + 1] != 0;
            const auto count = words[i + 2];
            i += 3;
            if (actor && *actor) {
                auto& state = restored.actors[*actor];
                state.initialized = initialized;
                for (std::uint32_t j = 0; j < count; ++j)
                    if (const auto object = resolve(words[i + j]); object && *object) state.protectedObjects.insert(*object);
            }
            i += count;
        }
        return restored;
    }
    std::unordered_map<std::uint32_t, EnemyConditionState> actors;
};

struct AttackClaims {
    bool weapon{};
    std::unordered_set<std::uintptr_t> armor;

    bool ClaimWeapon() { return !std::exchange(weapon, true); }
    bool ClaimArmor(std::uintptr_t instance) { return instance && armor.insert(instance).second; }
};

template <class Hit>
class PendingProjectileHits {
public:
    void Add(std::uint32_t projectile, Hit hit) { if (projectile) hits_[projectile].push_back(std::move(hit)); }
    std::vector<Hit> Take(std::uint32_t projectile)
    {
        const auto found = hits_.find(projectile);
        if (found == hits_.end()) return {};
        auto result = std::move(found->second);
        hits_.erase(found);
        return result;
    }
    template <class IsLive>
    void Prune(IsLive live)
    {
        std::erase_if(hits_, [&live](const auto& entry) { return entry.second.empty() || !live(entry.second.front()); });
    }
    void Clear() { hits_.clear(); }
private:
    std::unordered_map<std::uint32_t, std::vector<Hit>> hits_;
};

inline bool ValidConditionHit(bool usesHitData, std::uint32_t flags, float healthDamage, float reflectedDamage)
{
    constexpr auto ignored = (1U << 13) | (1U << 14) | (1U << 19);
    return usesHitData && !(flags & ignored) && std::isfinite(healthDamage) && healthDamage > 0 &&
        std::isfinite(reflectedDamage) && reflectedDamage <= 0;
}

}  // namespace fusionframework::condition
