#include "fusionframework/Game.h"

#include "PatchRuntime.h"
#include "PathAndPowerRules.h"
#include "PowerGridItems.h"
#include "ScaleformFirstInit.h"
#include "../GameIDs.h"

#include <REL/Trampoline.h>

namespace fusionfixes::powergriditems {
    namespace {
        using Lookup_t = RE::TESForm* (*)(std::uint32_t);
        Lookup_t g_lookup = nullptr;
        REL::Trampoline g_trampoline{ "FusionFixes_PowerGridItems" };
        pathandpower::Reported g_items;

        // A power grid keeps its items as form ids and saves them. The id of something the game created is given to the
        // next new thing once the first is gone, so an item can turn into an NPC record. Nothing here means what it
        // always meant to these callers: the item is gone.
        RE::TESForm* PlacedObject(std::uint32_t a_id)
        {
            auto* form = g_lookup(a_id);
            const auto kind = form ? static_cast<std::uint8_t>(form->GetFormType()) : std::uint8_t{ 0 };
            if (!form || pathandpower::IsPlacedObject(kind))
                return form;
            if (g_items.First(a_id))
                spdlog::warn("settlement power: item {:08X} is gone and its number now belongs to another record (kind {:02X}, \"{}\"); left out",
                    a_id, kind, RE::TESFullName::GetFullName(*form));
            return nullptr;
        }
    }

    void Install()
    {
        const auto og = VerifiedRuntime("settlement power items");
        if (!og)
            return;
        namespace ids = fusionframework::ids::PowerGridItems;
        const auto lookup = REL::Relocation<std::uintptr_t>{ RE::ID::TESForm::GetFormByNumericID }.address();
        g_lookup = reinterpret_cast<Lookup_t>(lookup);
        std::vector<ids::LookupSite> sites;
        if (*og) {
            sites.assign_range(ids::kLookupsOg);
        } else {
            sites.assign_range(ids::kLookupsAe);
            sites.append_range(REX::FModule::IsRuntimeNG() ? ids::kMenuLookupsNg : ids::kMenuLookupsAe);
        }
        g_trampoline.create(16);
        std::size_t guarded = 0;
        for (const auto& [function, offset] : sites) {
            const auto site = REL::Relocation<std::uintptr_t>{ REL::ID{ function } }.address() + offset;
            if (!scaleforminit::CallsTarget(reinterpret_cast<const std::uint8_t*>(site), site, lookup))
                continue;
            g_trampoline.write_call<5>(site, &PlacedObject);
            ++guarded;
        }
        if (guarded == sites.size())
            spdlog::info("settlement power items installed: a number that now belongs to another record is no longer used as an object");
        else
            spdlog::warn("settlement power items: {} of {} places differ and stay unchanged", sites.size() - guarded, sites.size());
    }
}
