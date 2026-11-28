#pragma once
// The shadow table a converted game's perk system answers FO4 perk checks with (PerkSystem.h `satisfies` and
// SetGrants): each FO4 perk chain opens rank by rank from a skill of the game, or from a perk of the same name.
// Header-only, compiled into each consumer (Legends, Northern Fables). Build at kGameDataReady; read from any thread.
#include <algorithm>
#include <cstdint>
#include <unordered_map>
#include <vector>

namespace RE {
class ActorValueInfo;
class BGSPerk;
class PlayerCharacter;
}

namespace fusionframework::perkgates {
// Locks and terminals of the source games step by 25 (FNV/FO3 Easy 25 .. Very Hard 100, Skyrim Apprentice 25 ..
// Master 100) and FO4's by one rank each, so FO4 rank i opens at skill 25 x i.
constexpr unsigned SkillRanks(float skill, unsigned chain)
{
    return skill <= 0.0F ? 0u : std::min(chain, static_cast<unsigned>(skill / 25.0F));
}

// A source perk's ranks spread over the chain, rounded up so its rank 1 already opens FO4 rank 1.
constexpr unsigned PerkRanks(unsigned have, unsigned max, unsigned chain)
{
    return max ? (chain * std::min(have, max) + max - 1) / max : 0u;
}

// A chain's owned ranks scaled to 0..4, rounded up so rank 1 of any chain is tier 1 (FO4-only skill derivation).
constexpr unsigned PerkTier(unsigned owned, unsigned chain)
{
    return chain ? (4 * std::min(owned, chain) + chain - 1) / chain : 0u;
}

struct Gate {
    std::vector<RE::BGSPerk*> ranks;            // the FO4 chain, rank order
    std::vector<RE::ActorValueInfo*> skills;    // the best of them opens the chain
    std::vector<RE::BGSPerk*> perks;            // the game's perks of the same name
    bool grant{};                               // an engine gate: the ranks are really added (SetGrants)
};

// Templated on the player type only so this header needs no CommonLibF4 include of its own.
class Table
{
public:
    void Add(Gate gate)
    {
        for (unsigned i = 0; i < gate.ranks.size(); ++i) rankOf_.emplace(gate.ranks[i], std::pair{ gates_.size(), i });
        for (auto* perk : gate.perks) sourceOf_.emplace(perk, gates_.size());
        gates_.push_back(std::move(gate));
    }
    std::size_t Size() const { return gates_.size(); }

    template <class Player>
    unsigned Ranks(const Gate& gate, Player& player) const
    {
        const auto chain = static_cast<unsigned>(gate.ranks.size());
        unsigned ranks = 0;
        for (auto* skill : gate.skills)
            if (skill) ranks = std::max(ranks, SkillRanks(player.GetActorValue(*skill), chain));
        for (auto* perk : gate.perks)
            ranks = std::max(ranks, PerkRanks(player.GetPerkRank(perk), std::max<unsigned>(1, perk->data.numRanks), chain));
        return ranks;
    }

    // Own mode: the FO4 rank `perk` is open from the game's skills and perks.
    template <class Player>
    bool Opens(const RE::BGSPerk* perk, Player& player) const
    {
        const auto found = rankOf_.find(perk);
        return found != rankOf_.end() && found->second.second < Ranks(gates_[found->second.first], player);
    }

    // FO4-only mode: the game's `perk` passes when any rank of its FO4 chain is owned.
    template <class Player>
    bool Owned(const RE::BGSPerk* perk, Player& player) const
    {
        const auto found = sourceOf_.find(perk);
        return found != sourceOf_.end() &&
               std::ranges::any_of(gates_[found->second].ranks, [&](RE::BGSPerk* rank) { return player.GetPerkRank(rank) != 0; });
    }

    template <class Player>
    std::vector<RE::BGSPerk*> Grants(Player& player) const
    {
        std::vector<RE::BGSPerk*> grants;
        for (const auto& gate : gates_)
            if (gate.grant)
                for (unsigned i = 0, n = Ranks(gate, player); i < n; ++i) grants.push_back(gate.ranks[i]);
        return grants;
    }

private:
    std::vector<Gate> gates_;
    std::unordered_map<const RE::BGSPerk*, std::pair<std::size_t, unsigned>> rankOf_;
    std::unordered_map<const RE::BGSPerk*, std::size_t> sourceOf_;
};
}
