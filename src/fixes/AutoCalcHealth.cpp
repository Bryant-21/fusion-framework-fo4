#include "fusionframework/Game.h"
#include "fusionframework/Health.h"

#include "AutoCalcHealth.h"
#include "AutoCalcHealthRules.h"
#include "../Ordered.h"

// NPC_DATA::autoCalcHealth (TESNPC+0x238) is an int16 packed against autoCalcActionPoints in an 8-byte struct, so it
// cannot be widened. The correction goes into the actor's Health actor value, a float, from the game's load events
// rather than a code hook: no addresses, so every runtime CommonLibF4 covers is covered. Moved from Tales.
namespace fusionfixes::autocalchealth {
    namespace {
        constexpr RE::TESFormID kHealthActorValue{ 0x0002D4 };

        fusionframework::detail::Ordered<fusionframework::health::HealthOwner> owners;

        const RE::ActorValueInfo* HealthInfo()
        {
            static const auto* info = RE::TESForm::GetFormByID<RE::ActorValueInfo>(kHealthActorValue);
            return info;
        }

        float SheetValue(const RE::BGSPropertySheet* a_sheet, const RE::TESForm* a_actorValue)
        {
            if (!a_sheet || !a_sheet->properties)
                return 0.0F;
            for (const auto& entry : *a_sheet->properties) {
                if (entry.first == a_actorValue)
                    return entry.second.f;
            }
            return 0.0F;
        }

        void Correct(RE::Actor* a_actor)
        {
            const auto* info = HealthInfo();
            if (!a_actor || !info)
                return;
            bool owned = false;
            owners.ForEach([&](fusionframework::health::HealthOwner a_owner) { owned = owned || a_owner(*a_actor); });
            auto* npc = a_actor->GetNPC();
            if (owned || !npc || !npc->HasAutoCalcStats())
                return;
            auto* race = npc->GetFormRace();
            const auto stored = npc->data.autoCalcHealth;
            const auto total = UnwrappedHealth(SheetValue(npc, info), race ? SheetValue(race, info) : 0.0F, stored);
            if (!total)
                return;
            a_actor->SetBaseActorValue(*info, *total);
            // The wrapped value is carried as damage: heal only an actor still at or below zero, or every cell reload
            // would top up a merely wounded one.
            if (a_actor->GetActorValue(*info) <= 0.0F)
                a_actor->RestoreActorValue(*info, *total);
            spdlog::info("auto-calc health: {:08X} {} -> {}", npc->GetFormID(), stored, *total);
        }

        // InitScript fires when a reference is first created (actors spawned into a running game); ObjectLoaded
        // whenever one streams in (actors already in a save). Correcting twice is harmless: the result is the same.
        class Sink :
            public RE::BSTEventSink<RE::TESObjectLoadedEvent>,
            public RE::BSTEventSink<RE::TESInitScriptEvent>
        {
        public:
            RE::BSEventNotifyControl ProcessEvent(const RE::TESObjectLoadedEvent& a_event, RE::BSTEventSource<RE::TESObjectLoadedEvent>*) override
            {
                if (a_event.loaded)
                    Correct(RE::TESForm::GetFormByID<RE::Actor>(a_event.formID));
                return RE::BSEventNotifyControl::kContinue;
            }

            RE::BSEventNotifyControl ProcessEvent(const RE::TESInitScriptEvent& a_event, RE::BSTEventSource<RE::TESInitScriptEvent>*) override
            {
                if (auto* ref = a_event.hObjectInitialized)
                    Correct(ref->As<RE::Actor>());
                return RE::BSEventNotifyControl::kContinue;
            }
        };
    }

    void Install()
    {
        static Sink sink;
        auto* loaded = RE::TESObjectLoadedEvent::GetEventSource();
        auto* init = RE::TESInitScriptEvent::GetEventSource();
        if (!loaded || !init) {
            spdlog::error("auto-calc health unavailable: load event sources missing");
            return;
        }
        loaded->RegisterSink(static_cast<RE::BSTEventSink<RE::TESObjectLoadedEvent>*>(&sink));
        init->RegisterSink(static_cast<RE::BSTEventSink<RE::TESInitScriptEvent>*>(&sink));
        spdlog::info("auto-calc health installed: NPC health above 32767 is restored on load");
    }
}

namespace fusionframework::health {
    bool AddHealthOwner(std::int32_t order, HealthOwner owner)
    {
        if (!owner)
            return false;
        fusionfixes::autocalchealth::owners.Add(order, owner);
        return true;
    }
}
