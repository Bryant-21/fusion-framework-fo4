#pragma once

#include <type_traits>
#include <unordered_map>

namespace fusionfixes::storyscope {
// A condition head shared by two quests has no single owner, so it maps to null and is never given one.
template <class Head, class Quest>
void AddOwner(std::unordered_map<Head, Quest>& owners, std::type_identity_t<Head> head, std::type_identity_t<Quest> quest)
{
    if (!head) return;
    const auto [entry, inserted] = owners.emplace(head, quest);
    if (!inserted && entry->second != quest) entry->second = nullptr;
}

// The quest to supply: only when the caller gave none and the list has one owner.
template <class Head, class Quest>
Quest MissingScope(const std::unordered_map<Head, Quest>& owners, std::type_identity_t<Head> head, std::type_identity_t<Quest> callerScope)
{
    if (callerScope) return nullptr;
    const auto owner = owners.find(head);
    return owner == owners.end() ? nullptr : owner->second;
}
}
