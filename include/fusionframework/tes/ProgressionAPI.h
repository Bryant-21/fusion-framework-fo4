#pragma once

#include <cstdint>
#include <Windows.h>

namespace RE {
class Actor;
class ActorValueInfo;
class TESForm;
}

// Shared Elder Scrolls character progression: skill use -> skill experience -> skill level-ups ->
// character progress -> character level-ups. FusionFramework detects the uses and keeps the state (co-save);
// each game mod registers its rules once. Only the first registered ruleset whose active() is true runs.
namespace fusionframework::tes {
inline constexpr std::uint32_t kProgressionAbi = 1;
inline constexpr std::uint32_t kNoSkill = 0xFFFFFFFF;

enum class SkillUseKind : std::uint32_t {
    // The engine's own skill usage (PlayerCharacter::UseSkill: magic, sneak, sneak attacks) and
    // Game.AdvanceSkill. magnitude = the usage points the engine passed; source = its advance object.
    kNative = 0,
    // The player hit an actor. source = weapon (TESObjectWEAP), magnitude = hit damage, other = target.
    kWeaponHit,
    // The player was hit and did not block. source = attacker's weapon, magnitude = hit damage, other = attacker.
    kArmorHit,
    // The player blocked a hit. Fields as kArmorHit.
    kBlock,
    // A lock was picked. magnitude = the lock's numeric level (REFR_LOCK::baseLevel), source = locked ref's base.
    kLockpick,
    // An item was taken from a living non-teammate actor in the container menu. source = item, magnitude = its
    // value x count, other = victim.
    kPickpocket,
    // Barter menu: the player received (buy) or gave (sell) an item. source = item, magnitude = value x count.
    kBarterBuy,
    kBarterSell,
    // ItemCrafted. source = BGSConstructibleObject, aux = the workbench (TESFurniture), magnitude = the created
    // item's value x count.
    kCraft,
};

struct SkillUse {
    std::uint32_t size = sizeof(SkillUse);
    SkillUseKind kind{};
    // Index into the owner's SkillDef table when the engine knows it (kNative), else kNoSkill.
    std::uint32_t skill = kNoSkill;
    float magnitude{};
    const RE::TESForm* source{};
    const RE::TESForm* aux{};
    RE::Actor* other{};
};

struct SkillDef {
    std::uint32_t size = sizeof(SkillDef);
    RE::ActorValueInfo* value{};
};

// All callbacks run on the main thread. Required: active, useExperience, experienceToAdvance,
// onSkillIncrease, levelThreshold, onLevelUp. Optional (null): onLegendary.
struct ProgressionRules {
    std::uint32_t size = sizeof(ProgressionRules);
    const void* context{};
    // This ruleset governs the current character (e.g. its alternate start was chosen).
    bool (*active)(const void* context){};
    // Skill experience earned by a use; 0 ignores it. `skill` arrives as SkillUse::skill and may be set to the
    // skill index this use trains.
    float (*useExperience)(const void* context, const SkillUse& use, std::uint32_t& skill){};
    // Experience needed to raise `skill` from `level` to level + 1; <= 0 means the skill cannot advance (cap).
    float (*experienceToAdvance)(const void* context, std::uint32_t skill, float level){};
    // After the engine raised the skill's base value to newLevel (from use, incrementSkill or Game.IncrementSkill).
    // Returns the character progress it earns (Skyrim: XP; Oblivion: 1 for a major skill).
    float (*onSkillIncrease)(const void* context, std::uint32_t skill, float newLevel){};
    // Character progress needed to go from `level` to level + 1; <= 0: the engine never levels automatically
    // (the rules call advanceLevel). Progress keeps accumulating either way; the rules may read it.
    float (*levelThreshold)(const void* context, std::int32_t level){};
    // After the engine set the player's level to newLevel (perk points, attribute choices, ...).
    void (*onLevelUp)(const void* context, std::int32_t newLevel){};
    // makeLegendary(skill): returns the base value to reset the skill to, or < 0 to refuse.
    float (*onLegendary)(const void* context, std::uint32_t skill, float level){};
};

struct SkillProgress {
    std::uint32_t size = sizeof(SkillProgress);
    float level{};       // base value
    float experience{};  // towards the next level
    float threshold{};   // experienceToAdvance(level); <= 0 at the cap
    std::uint32_t legendary{};
};

struct CharacterProgress {
    std::uint32_t size = sizeof(CharacterProgress);
    std::int32_t level{};
    float progress{};
    float threshold{};
};

struct SkillIncrease {
    std::uint32_t skill{};
    float newLevel{};
};

struct ProgressionAPI {
    std::uint32_t size;
    std::uint32_t version;
    // GameDataReady only. Skills are copied; rules.context and the callbacks must outlive the process.
    bool (*registerRules)(const char* owner, const SkillDef* skills, std::uint32_t count, const ProgressionRules* rules);
    // Main thread. The rest act on the active ruleset and return false/0 when none is active or the skill is not
    // one of its skills.
    // Adds skill experience directly (no useExperience call) and runs any level-ups it causes.
    bool (*addExperience)(const RE::ActorValueInfo* skill, float experience);
    // Raises the skill by whole levels (Game.IncrementSkill); each level calls onSkillIncrease.
    bool (*incrementSkill)(const RE::ActorValueInfo* skill, std::uint32_t count);
    // Reports a use the engine does not detect itself (goes through useExperience).
    bool (*reportUse)(const SkillUse* use);
    bool (*makeLegendary)(const RE::ActorValueInfo* skill);
    // Raises the player's level by one now, subtracts `consumedProgress` from the character progress and calls
    // onLevelUp. For rules whose level-ups wait for something (Oblivion: sleep) and whose levelThreshold returns <= 0.
    bool (*advanceLevel)(float consumedProgress);
    // Any thread (UI). Indexes are the active owner's SkillDef order.
    std::uint32_t (*skillCount)();
    bool (*skillProgress)(std::uint32_t skill, SkillProgress* out);
    bool (*characterProgress)(CharacterProgress* out);
    // Increases by one per skill level-up; increase(sequence) returns it while it is among the last 16.
    std::uint64_t (*increaseSequence)();
    bool (*increase)(std::uint64_t sequence, SkillIncrease* out);
    // Increases by one per character level-up.
    std::uint64_t (*levelSequence)();
    // The owner name of the active ruleset, or null.
    const char* (*activeOwner)();
};

inline const ProgressionAPI* FindProgression()
{
    auto module = GetModuleHandleW(L"FusionFramework.dll");
    auto get = module ? reinterpret_cast<const ProgressionAPI* (*)()>(GetProcAddress(module, "FusionFramework_GetProgressionAPI")) : nullptr;
    const auto* api = get ? get() : nullptr;
    return api && api->version == kProgressionAbi && api->size >= sizeof(ProgressionAPI) ? api : nullptr;
}
}
