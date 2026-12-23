#include "fusionframework/Game.h"

#include "RaceSwitchTints.h"
#include "PatchRuntime.h"
#include "../GameIDs.h"

#include <RE/B/BGSCharacterTint.h>

#include <algorithm>
#include <utility>

namespace fusionfixes::raceswitchtints {
    namespace {
        namespace Tint = RE::BGSCharacterTint;
        using Groups = Tint::Template::Groups;

        std::array<std::uintptr_t, 1> g_original{};

        template <class Wanted>
        const Tint::Template::Entry* Find(const Groups& a_groups, Wanted&& a_wanted)
        {
            for (const auto* group : a_groups.groups)
                if (group)
                    for (const auto* entry : group->entries)
                        if (entry && a_wanted(*entry))
                            return entry;
            return nullptr;
        }

        const Tint::Template::Entry* SkinTone(const Groups& a_groups)
        {
            return Find(a_groups, [](const auto& a_entry) { return a_entry.slot == Tint::EntrySlot::kSkinTone; });
        }

        bool FromAnotherRace(const Tint::Entries& a_tints, const Groups& a_groups)
        {
            return std::ranges::any_of(a_tints.entriesA, [&](auto* a_tint) {
                return a_tint && Find(a_groups, [&](const auto& a_entry) {
                    return a_entry.uniqueID == a_tint->idLink && Tint::GetEntryType(a_entry.slot) != std::to_underlying(a_tint->GetType());
                });
            });
        }

        bool IsPlayerSkinTone(const Tint::Entry& a_tint)
        {
            const auto* player = RE::PlayerCharacter::GetSingleton();
            const auto* race = player ? player->charGenRace : nullptr;
            return race && std::ranges::any_of(race->faceRelatedData, [&](const auto* a_face) {
                const auto* skin = a_face && a_face->tintingTemplate ? SkinTone(*a_face->tintingTemplate) : nullptr;
                return skin && skin->uniqueID == a_tint.idLink;
            });
        }

        // Only the switched player's face needs this: an NPC's tints match its own race, and LooksMenu tint templates
        // reuse ids across types, so checking every face wiped NPC makeup.
        bool IsSwitchedPlayerRace(const Groups* a_groups)
        {
            const auto* player = RE::PlayerCharacter::GetSingleton();
            const auto* race = player ? player->race : nullptr;
            return race && player->charGenRace && race != player->charGenRace && std::ranges::any_of(race->faceRelatedData, [&](const auto* a_face) {
                return a_face && a_face->tintingTemplate == a_groups;
            });
        }

        // The player keeps the tints of the race the face was made with, and the game looks them up in the current race's
        // templates by number alone. Races use the same numbers for other things: the human skin tones are a child's brows
        // and scars, and reading a texture template as a palette crashes. Callers that build a face pass a copy, so the
        // player's own tints are back with the race they belong to.
        void MakeContiguous(Tint::Entries* a_tints, const Groups* a_groups)
        {
            if (a_tints && a_groups && IsSwitchedPlayerRace(a_groups) && FromAnotherRace(*a_tints, *a_groups)) {
                auto& tints = a_tints->entriesA;
                const auto* skin = SkinTone(*a_groups);
                const auto worn = std::ranges::find_if(tints, [](auto* a_tint) {
                    return a_tint && a_tint->GetType() == Tint::EntryType::kPalette && IsPlayerSkinTone(*a_tint);
                });
                Tint::Entry* kept = nullptr;
                if (skin && worn != tints.end()) {
                    kept = *worn;
                    *worn = tints.back();
                    tints.pop_back();
                }
                a_tints->Clear();
                if (kept) {
                    kept->idLink = skin->uniqueID;
                    tints.push_back(kept);
                }
            }
            reinterpret_cast<decltype(&MakeContiguous)>(g_original[0])(a_tints, a_groups);
        }
    }

    void Install()
    {
        constexpr std::string_view kFeature = "race switch tints";
        const auto og = VerifiedRuntime(kFeature);
        if (!og)
            return;
        constexpr std::array<std::uint8_t, 10> kOg{ 0x48, 0x85, 0xD2, 0x74, 0x5E, 0x48, 0x89, 0x5C, 0x24, 0x08 };
        constexpr std::array<std::uint8_t, 9> kAe{ 0x48, 0x85, 0xD2, 0x0F, 0x84, 0x70, 0x02, 0x00, 0x00 };
        const auto site = REL::Relocation<std::uintptr_t>{ fusionframework::ids::RaceSwitchTints::MakeContiguous }.address();
        if (!VerifySite(kFeature, site, *og ? std::span<const std::uint8_t>{ kOg } : std::span<const std::uint8_t>{ kAe }))
            return;
        if (Detour(kFeature, std::array{ site }, std::array{ reinterpret_cast<std::uintptr_t>(&MakeContiguous) }, g_original))
            spdlog::info("race switch tints installed: a player turned into another race keeps the skin tone and drops tints that race does not have");
    }
}
