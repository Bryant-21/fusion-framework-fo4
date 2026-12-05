#include "fusionframework/Game.h"
#include "fusionframework/Hooks.h"
#include "fusionframework/Items.h"

#include "Ordered.h"

#include <array>
#include <cmath>

namespace fusionframework::items {
namespace {
using StackName = const char* (*)(const RE::BGSInventoryItem*, std::uint32_t);
using ExtraName = const char* (*)(const RE::BGSInventoryItem*, const RE::ExtraDataList*);
using ReferenceName = const char* (*)(RE::TESObjectREFR*);

detail::Ordered<NameDecorator> decorators;
detail::Ordered<ValueModifier> modifiers;
detail::Ordered<LegendaryReader> legendaryReaders;
std::mutex installMutex;
bool namesInstalled{}, valueInstalled{};
StackName originalStackName{};
ExtraName originalExtraName{};
ReferenceName originalReferenceName{};
BaseValue originalValue{};

const char* Decorate(const RE::TESBoundObject* object, const RE::ExtraDataList* extra, const char* name)
{
    decorators.ForEach([&](NameDecorator decorator) { name = decorator(object, extra, name); });
    return name;
}

const RE::ExtraDataList* StackExtra(const RE::BGSInventoryItem* item, std::uint32_t stack)
{
    const auto* selected = item ? item->stackData.get() : nullptr;
    for (std::uint32_t index = 0; selected && index < stack; ++index) selected = selected->nextStack.get();
    return selected ? selected->extra.get() : nullptr;
}

const char* StackNameHook(const RE::BGSInventoryItem* item, std::uint32_t stack)
{
    return Decorate(item ? item->object : nullptr, StackExtra(item, stack), originalStackName(item, stack));
}

const char* ExtraNameHook(const RE::BGSInventoryItem* item, const RE::ExtraDataList* extra)
{
    return Decorate(item ? item->object : nullptr, extra, originalExtraName(item, extra));
}

const char* ReferenceNameHook(RE::TESObjectREFR* reference)
{
    return Decorate(reference ? reference->GetObjectReference() : nullptr,
                    reference ? reference->extraList.get() : nullptr, originalReferenceName(reference));
}

std::int32_t ValueHook(RE::TESBoundObject* object, const RE::ExtraDataList* extra)
{
    auto value = originalValue(object, extra);
    modifiers.ForEach([&](ValueModifier modifier) { value = modifier(object, extra, value, originalValue); });
    return value;
}

std::int32_t EngineLegendary(const RE::ExtraDataList* extra, LegendaryEffectSink sink, void* context)
{
    auto* mod = extra ? const_cast<RE::ExtraDataList*>(extra)->GetLegendaryMod() : nullptr;
    if (!mod) return 0;
    if (sink) {
        RE::BSString text;
        mod->TESDescription::GetDescription(text, mod);
        const char* name = mod->GetFullName();
        if (!name) name = "";
        sink(context, {name, text.c_str() && *text.c_str() ? text.c_str() : name, 1});
    }
    return 1;
}
}

bool AddLegendaryReader(std::int32_t order, LegendaryReader reader)
{
    if (!reader) return false;
    legendaryReaders.Add(order, reader);
    return true;
}

std::int32_t ReadLegendary(const RE::TESBoundObject* object, const RE::ExtraDataList* extra, LegendaryEffectSink sink,
                           void* context)
{
    std::int32_t stars = -1;
    legendaryReaders.ForEach([&](LegendaryReader reader) {
        if (stars < 0) stars = reader(object, extra, sink, context);
    });
    return stars >= 0 ? stars : EngineLegendary(extra, sink, context);
}

bool AddNameDecorator(std::int32_t order, NameDecorator decorator)
{
    {
        const std::scoped_lock lock(installMutex);
        if (!namesInstalled) {
            const std::array<hooks::Hook, 3> names{{
                {RE::ID::BGSInventoryItem::GetDisplayFullName1, reinterpret_cast<void*>(StackNameHook),
                 reinterpret_cast<void**>(&originalStackName)},
                {RE::ID::BGSInventoryItem::GetDisplayFullName2, reinterpret_cast<void*>(ExtraNameHook),
                 reinterpret_cast<void**>(&originalExtraName)},
                {RE::ID::TESObjectREFR::GetDisplayFullName, reinterpret_cast<void*>(ReferenceNameHook),
                 reinterpret_cast<void**>(&originalReferenceName)},
            }};
            if (!hooks::Install(names, "item names")) return false;
            namesInstalled = true;
            spdlog::info("item names: display-name detours installed");
        }
    }
    decorators.Add(order, decorator);
    return true;
}

bool AddValueModifier(std::int32_t order, ValueModifier modifier)
{
    {
        const std::scoped_lock lock(installMutex);
        if (!valueInstalled) {
            if (!hooks::Install({RE::ID::BGSInventoryItemUtils::GetInventoryValue, reinterpret_cast<void*>(ValueHook),
                                 reinterpret_cast<void**>(&originalValue)}, "item value"))
                return false;
            valueInstalled = true;
            spdlog::info("item value: GetInventoryValue detour installed");
        }
    }
    modifiers.Add(order, modifier);
    return true;
}
}
