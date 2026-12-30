#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <optional>

namespace fusionfixes::peoplecrashes {
    // KillHelper +0x111: rsi = the limb's actor value, r14 = the actor. Reads the value, then books it as damage.
    inline constexpr std::size_t kSpendLimb = 0x111;
    inline constexpr std::array<std::uint8_t, 32> kSpendLimbOg{ 0x49, 0x8B, 0x7E, 0x58, 0x49, 0x8D, 0x4E, 0x58, 0x48, 0x8B, 0xD6, 0xFF,
        0x57, 0x08, 0x49, 0x8D, 0x4E, 0x58, 0x4C, 0x8B, 0xC6, 0xBA, 0x02, 0x00, 0x00, 0x00, 0x0F, 0x28, 0xD8, 0xFF, 0x57, 0x30 };
    inline constexpr std::array<std::uint8_t, 32> kSpendLimbNg{ 0x49, 0x8B, 0x7E, 0x58, 0x49, 0x8D, 0x4E, 0x58, 0x48, 0x8B, 0xD6, 0xFF,
        0x57, 0x08, 0x4C, 0x8B, 0xC6, 0x49, 0x8D, 0x4E, 0x58, 0x0F, 0x28, 0xD8, 0xBA, 0x02, 0x00, 0x00, 0x00, 0xFF, 0x57, 0x30 };
    // mov rcx, r14; mov rdx, rsi
    inline constexpr std::array<std::uint8_t, 6> kSpendLimbArguments{ 0x49, 0x8B, 0xCE, 0x48, 0x8B, 0xD6 };

    // GetPowerArmorConditionProtectedByArmor, the same on every runtime: call GetBodyPart(value); mov rcx, r15;
    // movzx edx, byte [rax+115h]; call GetBodyPart(limb). r14 = the armor frame's body part data, already in rcx; r15 = the wearer's.
    inline constexpr std::size_t kWearerPart = 0x5B;
    inline constexpr std::size_t kWearerPartSize = 20;
    inline constexpr std::size_t kWearerPartMiddle = 5;
    inline constexpr std::size_t kWearerPartLimbCall = 15;
    inline constexpr std::array<std::uint8_t, 10> kWearerPartBytes{ 0x49, 0x8B, 0xCF, 0x0F, 0xB6, 0x90, 0x15, 0x01, 0x00, 0x00 };
    // mov r8, r15
    inline constexpr std::array<std::uint8_t, 3> kWearerPartArguments{ 0x4D, 0x8B, 0xC7 };

    // Projectile::ProcessImpacts: the target's HasPerkEntries(ricochet chance) and the jump past the ricochet when it has
    // none. The shooter is at [rsp+58h].
    inline constexpr std::size_t kRicochetOg = 0x245;
    inline constexpr std::size_t kRicochetNg = 0x229;
    inline constexpr std::size_t kRicochetSize = 14;
    inline constexpr std::array<std::uint8_t, 18> kRicochetBytesOg{ 0x48, 0x8B, 0x06, 0xB2, 0x2C, 0x48, 0x8B, 0xCE, 0xFF, 0x90, 0x58, 0x08,
        0x00, 0x00, 0x84, 0xC0, 0x0F, 0x84 };
    inline constexpr std::array<std::uint8_t, 18> kRicochetBytesNg{ 0x48, 0x8B, 0x07, 0xB2, 0x2C, 0x48, 0x8B, 0xCF, 0xFF, 0x90, 0x58, 0x08,
        0x00, 0x00, 0x84, 0xC0, 0x0F, 0x84 };
    // mov rcx, rsi (later rdi); mov rdx, [rsp+58h]
    inline constexpr std::array<std::uint8_t, 8> kRicochetArgumentsOg{ 0x48, 0x8B, 0xCE, 0x48, 0x8B, 0x54, 0x24, 0x58 };
    inline constexpr std::array<std::uint8_t, 8> kRicochetArgumentsNg{ 0x48, 0x8B, 0xCF, 0x48, 0x8B, 0x54, 0x24, 0x58 };

    // N bytes for a_site: the arguments, a call to a_target and NOPs. Empty when the target is out of reach.
    template <std::size_t N, std::size_t A>
    std::optional<std::array<std::uint8_t, N>> CallWith(const std::array<std::uint8_t, A>& a_arguments, std::uintptr_t a_site, std::uintptr_t a_target)
    {
        static_assert(A + 5 <= N);
        const auto distance = static_cast<std::int64_t>(a_target - (a_site + A + 5));
        const auto displacement = static_cast<std::int32_t>(distance);
        if (displacement != distance)
            return std::nullopt;
        std::array<std::uint8_t, N> code;
        code.fill(0x90);
        std::ranges::copy(a_arguments, code.begin());
        code[A] = 0xE8;
        std::memcpy(code.data() + A + 1, &displacement, sizeof(displacement));
        return code;
    }

    // The game's own choice of a magic item's main effect (MagicItem::GetAVEffect) for one that is not aimed: the first of
    // the most expensive effects that are not left out. a_cost and a_leftOut take an index.
    template <class Cost, class LeftOut>
    std::optional<std::uint32_t> MainEffect(std::uint32_t a_count, Cost a_cost, LeftOut a_leftOut)
    {
        std::optional<std::uint32_t> best;
        std::int32_t bestCost = 0;
        for (std::uint32_t i = 0; i < a_count; ++i) {
            if (a_leftOut(i))
                continue;
            const auto cost = static_cast<std::int32_t>(a_cost(i));
            if (!best || cost > bestCost) {
                best = i;
                bestCost = cost;
            }
        }
        return best;
    }
}
