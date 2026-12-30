#include "fusionframework/Game.h"

#include "MixedTints.h"
#include "MixedTintsRules.h"
#include "PatchRuntime.h"
#include "ScaleformFirstInit.h"
#include "../GameIDs.h"

#include <RE/B/BGSCharacterTint.h>
#include <REL/Trampoline.h>

namespace fusionfixes::mixedtints {
    namespace {
        namespace Tint = RE::BGSCharacterTint;

        using FindEntry_t = Tint::Template::Entry* (*)(RE::TESRace*, std::uint16_t);
        FindEntry_t g_findEntry = nullptr;
        REL::Trampoline g_trampoline{ "FusionFixes_MixedTints" };

        bool IsPalette(const Tint::Template::Entry& a_entry)
        {
            static const REL::Relocation<std::uintptr_t> palette{ RE::VTABLE::BGSCharacterTint__Template__Palette[0] };
            return *reinterpret_cast<const std::uintptr_t*>(&a_entry) == palette.address();
        }

        Tint::Template::Entry* FindPalette(const RE::TESRace& a_race, std::uint16_t a_id)
        {
            for (const auto* face : a_race.faceRelatedData)
                if (const auto* groups = face ? face->tintingTemplate : nullptr)
                    for (const auto* group : groups->groups)
                        if (group)
                            for (auto* entry : group->entries)
                                if (entry && entry->uniqueID == a_id && IsPalette(*entry))
                                    return entry;
            return nullptr;
        }

        // The game reads the race's entry as a palette because the NPC's tint is one. The number can mean a texture set there: in the
        // other sex, whose entries it may find first, or since a plugin replaced the race's list. "None" makes the game take the
        // tint off the NPC, as it does with a number the race does not have.
        Tint::Template::Entry* FindMatchingEntry(RE::TESRace* a_race, std::uint16_t a_id, Tint::Entry* a_tint, const RE::TESNPC* a_npc)
        {
            auto* entry = g_findEntry(a_race, a_id);
            if (!entry || a_tint->GetType() != Tint::EntryType::kPalette || IsPalette(*entry))
                return entry;
            auto* palette = FindPalette(*a_race, a_id);
            if (!palette) {
                const auto* npcFile = a_npc->GetFile();
                const auto* raceFile = a_race->GetFile();
                spdlog::warn("mixed tints: NPC {:08X} of {} has color tint {}, which is a texture in race {:08X} of {}; tint removed",
                    a_npc->GetFormID(), npcFile ? npcFile->GetFilename() : "no plugin", a_id, a_race->GetFormID(),
                    raceFile ? raceFile->GetFilename() : "no plugin");
            }
            return palette;
        }
    }

    void Install()
    {
        const auto og = VerifiedRuntime("mixed tints");
        if (!og)
            return;
        using namespace fusionframework::ids::MixedTints;
        const auto compiler = *og ? Compiler::kOg : Compiler::kNextGen;
        const auto site = REL::Relocation<std::uintptr_t>{ InitItemImpl }.address() + (*og ? kFindCallOffsetOg : kFindCallOffsetAe);
        const auto target = REL::Relocation<std::uintptr_t>{ GetTintingTemplateEntryByID }.address();
        const std::span code{ reinterpret_cast<const std::uint8_t*>(site) - (kBefore - 1), kBefore - 1 + kCall + kAfter };
        if (!IsLookup(code, compiler) || !scaleforminit::CallsTarget(reinterpret_cast<const std::uint8_t*>(site), site, target)) {
            spdlog::warn("mixed tints unchanged: the lookup in TESNPC::InitItemImpl is not the game's");
            return;
        }
        const auto stub = Stub(compiler, reinterpret_cast<std::uintptr_t>(&FindMatchingEntry));
        g_trampoline.create(64);
        auto* memory = g_trampoline.allocate(stub.size());
        std::memcpy(memory, stub.data(), stub.size());
        g_findEntry = reinterpret_cast<FindEntry_t>(target);
        g_trampoline.write_call<5>(site, reinterpret_cast<std::uintptr_t>(memory));
        spdlog::info("mixed tints installed");
    }
}
