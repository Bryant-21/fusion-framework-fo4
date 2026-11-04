#pragma once
// Item display names and prices, shared by every B21 mod. FusionFramework.dll owns the engine detours
// (GetDisplayFullName on inventory stacks and references; BGSInventoryItemUtils::GetInventoryValue), so mods that
// each change names or prices compose in a fixed order instead of fighting over one hook. A detour is installed
// with its first registration; with none, the engine runs untouched. Register at kGameDataReady, main thread.
#include <cstdint>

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
}
