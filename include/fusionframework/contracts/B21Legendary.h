#pragma once
// Legendary items and enemies (B21_Legendary) for other B21 mods, through fusionframework::api (Api.h).
// B21_Legendary publishes the table at plugin load; callers find it at kGameDataReady or later and do without it
// when it is missing (no stars, no legendary rolls). Every table here is append-only: read fields added later
// through FUSIONFRAMEWORK_API_HAS. Registered tables must outlive the process (statics).
#include <cstdint>

#include <RE/Fallout.h>

// Another mod's additions to the legendary system. Any field may be null.
struct B21Legendary_Provider
{
    std::uint32_t size;
    // Stars a non-legendary item shows anyway (a legendary mod box), 0 for none. Any thread.
    int (*itemTier)(const RE::TESBoundObject* object);
    // The item carries a unique modifier; item lists add the unique mark. Any thread.
    bool (*uniqueItem)(const RE::TESBoundObject* object, const RE::ExtraDataList* extra);
    // A generated legendary item reached the player's inventory. Game thread.
    void (*itemGranted)(RE::TESBoundObject* object, const RE::ExtraDataList* extra);
    // An actor's rank was applied (stats, abilities, name). Any thread that loads actors.
    void (*rankApplied)(RE::Actor* actor, int rank);
    // The effect pools were (re)built: at kGameDataReady and after each save load or new game. Called at once
    // when the provider is added after the first build. Main thread.
    void (*poolsRebuilt)();
};

// Visits one pooled effect: its OMOD and the star slot (1-5) it holds.
using B21Legendary_EffectVisitor = void (*)(RE::BGSMod::Attachment::Mod* effect, int slot, void* context);

struct B21Legendary_Api
{
    std::uint32_t size;
    // The pools are built and generation works this session.
    bool (*ready)();
    // The actor value holding an enemy's rank (1-5). Set it on a disabled spawn before enabling it to assign a rank.
    RE::ActorValueInfo* (*rankValue)();
    // Occupied legendary slots of an item stack (a featured item counts one). Any thread.
    int (*itemStars)(const RE::TESBoundObject* object, const RE::ExtraDataList* extra);
    // The same for a stack whose attached mods are `instance` (a workbench preview).
    int (*itemStarsOf)(const RE::TESBoundObject* object, const RE::ExtraDataList* extra,
                       const RE::BGSObjectInstanceExtra* instance);
    // The star slot one attached OMOD occupies, 0 when it is not a legendary effect.
    int (*starSlot)(const RE::BGSMod::Attachment::Mod* mod);
    // An actor's stored rank, 0 when not legendary.
    int (*rankOf)(RE::Actor* actor);
    // Gives a living actor this rank (1-5) now, with its stats, abilities and loot. False when refused.
    bool (*forceRank)(RE::Actor* actor, int rank);
    // Adds a complete `stars`-star legendary item to `container`. Game thread.
    bool (*generateItem)(RE::TESObjectREFR* container, int stars);
    // Rolls `stars` effects onto a disabled, unowned item reference; true when the roll is complete.
    bool (*attachCandidate)(RE::TESObjectREFR* item, unsigned stars);
    // Every pooled effect with a positive weight, in slot order.
    void (*forEachEffect)(B21Legendary_EffectVisitor visit, void* context);
    // A random pooled one-star effect for `object`, null when none fits.
    RE::BGSMod::Attachment::Mod* (*rollEffect)(RE::TESBoundObject* object);
    // The item's legendary effect texts in tier order, one line each; valid until the next call on this thread.
    const char* (*describeEffects)(const RE::ExtraDataList* extra);
    // Recent-grant history shared by every generator: a higher penalty means the base was granted more recently.
    unsigned (*recentPenalty)(std::uint32_t baseFormID);
    void (*recordGranted)(std::uint32_t baseFormID);
    // Providers add up; each is called in registration order.
    void (*addProvider)(const B21Legendary_Provider* provider);
};

inline constexpr const char* kB21LegendaryApi = "B21_Legendary";
