#pragma once

#include "HandStacks.h"
#include <mutex>
#include <unordered_map>

namespace handstacks {
using Stack = RE::BGSInventoryItem::Stack;

inline Key Identify(const Stack& stack)
{
    Key key{reinterpret_cast<std::uintptr_t>(&stack), reinterpret_cast<std::uintptr_t>(stack.extra.get())};
    if (const auto* id = stack.extra ? stack.extra->GetByType<RE::ExtraUniqueID>() : nullptr) {
        key.base = id->baseID;
        key.uid = id->uniqueID;
    }
    return key;
}

struct Active {
    const RE::TESForm* object{};
    Binding pair;
};

// Queries also come from the HUD. Never acquire an engine lock while holding this mutex.
inline std::mutex mutex;
inline std::unordered_map<std::uint32_t, Active> active;

inline Binding Lookup(std::uint32_t actor, const RE::TESForm* object)
{
    std::scoped_lock lock(mutex);
    auto it = active.find(actor);
    return it != active.end() && it->second.object == object ? it->second.pair : Binding{};
}

inline void Remember(std::uint32_t actor, const RE::TESForm* object, Binding binding)
{
    std::scoped_lock lock(mutex);
    if (binding.left.stack) active[actor] = {object, binding};
    else active.erase(actor);
}

inline void Written(std::uint32_t actor, const RE::TESForm* object, Key source, Key result)
{
    std::scoped_lock lock(mutex);
    auto it = active.find(actor);
    if (it != active.end() && it->second.object == object) it->second.pair.Written(source, result);
}

inline void Reset()
{
    std::scoped_lock lock(mutex);
    active.clear();
}
}  // namespace handstacks
