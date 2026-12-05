#pragma once
// Item display names, prices and legendary stars, shared by every B21 mod. FusionFramework.dll owns the engine detours
// (GetDisplayFullName on inventory stacks and references; BGSInventoryItemUtils::GetInventoryValue), so mods that
// each change names or prices compose in a fixed order instead of fighting over one hook. A detour is installed
// with its first registration; with none, the engine runs untouched. Register at kGameDataReady, main thread.
#include <cstdint>
#include <string>
#include <vector>

namespace RE {
class ExtraDataList;
class TESBoundObject;
}

namespace fusionframework::items {
// Any thread. Return `name` unchanged or a string that stays valid for the session (intern it).
using NameDecorator = const char* (*)(const RE::TESBoundObject* object, const RE::ExtraDataList* extra,
                                      const char* name);
// Decorators run in ascending `order`, each on the previous one's result.
bool AddNameDecorator(std::int32_t order, NameDecorator decorator);

// The engine's own price, for pricing a changed copy of the item.
using BaseValue = std::int32_t (*)(RE::TESBoundObject* object, const RE::ExtraDataList* extra);
// Any thread. `value` is the price so far (the engine's price for the first modifier).
using ValueModifier = std::int32_t (*)(RE::TESBoundObject* object, const RE::ExtraDataList* extra,
                                       std::int32_t value, BaseValue base);
// Modifiers run in ascending `order`.
bool AddValueModifier(std::int32_t order, ValueModifier modifier);

// The legendary stars and effect lines an item shows, the same on every surface (HUD lists, inspect card, pickups).
// When no reader answers, the engine does: the mod ExtraDataList::GetLegendaryMod returns (what FO4's own Inspect
// screen describes) is one star, with its FULL name and DESC as the line. B21_Legendary answers with its multi-star
// items. No hook is installed.
struct LegendaryEffect {
    const char* name;    // the effect mod's name, as the item's mod list shows it
    const char* text;    // one line
    std::int32_t stars;  // its star slot; 0 for a line without a star
};
// `name` and `text` are valid only during the call.
using LegendaryEffectSink = void (*)(void* context, const LegendaryEffect& effect);
// Any thread. Returns the item's stars (0: not legendary) and sends its lines to `sink` when set; or returns < 0,
// without calling `sink`, to leave the item to the next reader.
using LegendaryReader = std::int32_t (*)(const RE::TESBoundObject* object, const RE::ExtraDataList* extra,
                                         LegendaryEffectSink sink, void* context);
// Readers run in ascending `order`; the first that answers wins.
bool AddLegendaryReader(std::int32_t order, LegendaryReader reader);
// Any thread.
std::int32_t ReadLegendary(const RE::TESBoundObject* object, const RE::ExtraDataList* extra,
                           LegendaryEffectSink sink = nullptr, void* context = nullptr);

struct LegendaryLine {
    std::string name, text;
    std::int32_t stars{};
};
struct LegendaryFacts {
    std::int32_t stars{};
    std::vector<LegendaryLine> effects;
};
inline LegendaryFacts Legendary(const RE::TESBoundObject* object, const RE::ExtraDataList* extra)
{
    LegendaryFacts facts;
    facts.stars = ReadLegendary(object, extra, [](void* context, const LegendaryEffect& effect) {
        static_cast<LegendaryFacts*>(context)->effects.push_back(
            {effect.name ? effect.name : "", effect.text ? effect.text : "", effect.stars});
    }, &facts);
    return facts;
}
}
