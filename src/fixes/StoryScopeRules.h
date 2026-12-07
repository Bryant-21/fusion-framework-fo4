#pragma once

#include <cstdint>
#include <type_traits>
#include <unordered_map>
#include <vector>

namespace fusionfixes::storyscope {
// Condition heads to the quest that owns them. Almost every evaluation the hooks see is a package, perk or effect whose
// head owns nothing, so one bit per hashed head (16 to 32 bits per head, about 3-6% false hits) answers those before the
// map is searched.
template <class Head, class Quest>
class Owners {
public:
    // A condition head shared by two quests has no single owner, so it maps to null and is never given one.
    void Add(std::type_identity_t<Head> head, std::type_identity_t<Quest> quest)
    {
        if (!head) return;
        const auto [entry, inserted] = owners_.emplace(head, quest);
        if (!inserted) {
            if (entry->second != quest) entry->second = nullptr;
            return;
        }
        if (owners_.size() * 16 <= filter_.size() * 64) return Mark(head);
        filter_.assign(filter_.size() * 2, 0);
        --shift_;
        for (const auto& owner : owners_) Mark(owner.first);
    }

    // The quest to supply: only when the caller gave none and the list has one owner.
    Quest MissingScope(std::type_identity_t<Head> head, std::type_identity_t<Quest> callerScope) const
    {
        if (callerScope) return nullptr;
        const auto slot = Slot(head);
        if (!(filter_[slot / 64] >> (slot % 64) & 1)) return nullptr;
        const auto owner = owners_.find(head);
        return owner == owners_.end() ? nullptr : owner->second;
    }

    std::size_t size() const { return owners_.size(); }
    bool empty() const { return owners_.empty(); }

private:
    std::size_t Slot(Head head) const { return reinterpret_cast<std::uintptr_t>(head) * 0x9E3779B97F4A7C15ull >> shift_; }
    void Mark(Head head)
    {
        const auto slot = Slot(head);
        filter_[slot / 64] |= std::uint64_t{ 1 } << (slot % 64);
    }

    std::unordered_map<Head, Quest> owners_;
    std::vector<std::uint64_t> filter_ = std::vector<std::uint64_t>(1);
    unsigned shift_ = 58;  // 64 - log2(bits in filter_)
};
}
