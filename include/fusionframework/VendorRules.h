#pragma once
#include <cstdint>
#include <optional>
#include <unordered_map>

namespace fusionframework::vendors {
// A mod's answer for a quick trade target (Vendors.h AddQuickTradeHandler): not mine, open my screen, or no Trade.
enum class QuickTradeClaim : std::uint8_t { kNone, kOpen, kRefuse };

namespace quicktrade {
// ACTOR_LIFE_STATE values that can trade: alive (0) and restrained (6, a vendor held behind a counter). Dying, dead,
// unconscious, essential-down and bleeding-out actors cannot.
constexpr bool CanTrade(std::uint32_t lifeState) noexcept { return lifeState == 0 || lifeState == 6; }

// The crosshair reference, read on the main thread when the engine rebuilds its activate choices.
struct Target {
    bool actor{};
    std::uint32_t lifeState{};
    bool hostile{};     // to the player
    bool inCombat{};
    bool inScene{};
    bool teammate{};    // a follower or companion: it trades through the companion menu
    bool commanding{};  // the player is commanding a companion: E then issues the command, so no second button
    std::uint32_t listedChoices{};  // perk activate choices already listed (Quick Trade's own, another mod's): no third
};

constexpr bool MayOffer(const Target& target) noexcept
{
    if (target.commanding || target.listedChoices) return false;
    return !target.actor || (CanTrade(target.lifeState) && !target.hostile && !target.inCombat && !target.inScene && !target.teammate);
}

// What Trade opens: the screen of a mod that claims the reference, else barter with an actor the engine's vendor test
// (Actor::CalculateOffersServices) accepts, unless a mod refuses it. Neither callback runs once the target is refused here.
enum class Offer : std::uint8_t { kNone, kClaimed, kBarter };
template <class Claim, class Vendor>
Offer Decide(const Target& target, bool vendorTrade, Claim&& claim, Vendor&& vendor)
{
    if (!MayOffer(target)) return Offer::kNone;
    switch (claim()) {
    case QuickTradeClaim::kOpen: return Offer::kClaimed;
    case QuickTradeClaim::kRefuse: return Offer::kNone;
    default: return vendorTrade && target.actor && vendor() ? Offer::kBarter : Offer::kNone;
    }
}

// The choice an ActivateChoiceListener button releases; none for button 0 while it is still the default activation.
constexpr std::optional<std::uint32_t> ChoiceSlot(std::uint32_t button, bool replacesDefault) noexcept
{
    if (replacesDefault) return button;
    if (button == 0) return std::nullopt;
    return button - 1;
}
}

// The day reset each vendor chest was last stocked for (form id → lastDayReset).
class Restocks {
public:
    // True once per chest and reset: the first update after the vendor's stock reset.
    bool Begin(std::uint32_t chest, std::uint32_t reset)
    {
        const auto previous = resets.find(chest);
        if (!chest || (previous != resets.end() && previous->second == reset)) return false;
        resets[chest] = reset;
        return true;
    }
    std::unordered_map<std::uint32_t, std::uint32_t> resets;
};
}
