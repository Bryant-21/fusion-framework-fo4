#include "fusionframework/Game.h"

#include "MusicContinuity.h"
#include "../GameIDs.h"

#include <RE/B/BGSActorCellEvent.h>
#include <RE/B/BGSMusicType.h>
#include <RE/T/TESObjectCELL.h>

namespace fusionfixes::musiccontinuity {
    namespace {
        // BGSPlayerMusicChanger, from its BGSActorCellEvent handler (OG 1.10.155 0xE8FF10, AE 1.11.221 0xD4CC70).
        struct PlayerMusicChanger {
            void* cellSinkVtable;
            void* deathSinkVtable;
            RE::Actor* player;
            RE::BGSMusicType* currentType;
        };
        static_assert(offsetof(PlayerMusicChanger, currentType) == 0x18);

        using ProcessCellEventFn = RE::BSEventNotifyControl (*)(PlayerMusicChanger*,
            const RE::BGSActorCellEvent&, RE::BSTEventSource<RE::BGSActorCellEvent>*);

        // BSMusicEvent, as the changer's cell handler builds it on OG and AE.
        struct MusicEvent {
            RE::BSIMusicType* type;
            std::uint32_t message;
            const char* debugMessage;
        };
        enum MusicMessage : std::uint32_t { kAdd = 0, kRemove = 1 };

        ProcessCellEventFn g_original{ nullptr };
        RE::BGSMusicType* g_lastSet{ nullptr };
        std::uint32_t g_outsideChangesLogged{ 0 };

        RE::BGSMusicType* ResolveMusic(RE::TESObjectCELL* a_cell)
        {
            using func_t = RE::BGSMusicType* (*)(RE::TESObjectCELL*);
            static REL::Relocation<func_t> func{ fusionframework::ids::MusicContinuity::CellGetMusicType };
            return func(a_cell);
        }

        void SendMusicEvent(RE::BGSMusicType* a_type, MusicMessage a_message)
        {
            using func_t = void (*)(const MusicEvent*);
            static REL::Relocation<func_t> func{ fusionframework::ids::BattleMusic::ProcessMusicEvent };
            const MusicEvent event{ a_type, a_message, "" };
            func(&event);
        }

        std::uint32_t FormID(const RE::TESForm* a_form) { return a_form ? a_form->GetFormID() : 0u; }

        // Player cell entries never reach the vanilla handler: it looks the music up a second time, and
        // GetMusicType reads the player's region music without the region-state lock, so that lookup kept
        // disagreeing with this one; vanilla then removed the playing type and the next cell re-added it on a
        // new track.
        RE::BSEventNotifyControl ProcessCellEvent(PlayerMusicChanger* a_changer,
            const RE::BGSActorCellEvent& a_event, RE::BSTEventSource<RE::BGSActorCellEvent>* a_source)
        {
            if (a_event.flags != RE::BGSActorCellEvent::CellFlag::kEnter || !a_changer->player ||
                a_event.actor.get().get() != a_changer->player) {
                return g_original(a_changer, a_event, a_source);
            }
            auto* cell = RE::TESForm::GetFormByID<RE::TESObjectCELL>(a_event.cellID);
            if (!cell) {
                return g_original(a_changer, a_event, a_source);
            }
            auto* const current = a_changer->currentType;
            // Only this hook and the save-load Revert write the changer's music; anything else
            // would be a second writer that undoes continuity.
            if (current != g_lastSet && g_outsideChangesLogged < 20) {
                ++g_outsideChangesLogged;
                spdlog::warn("music continuity: changer music is [{:08X}], not [{:08X}] as last set "
                             "(expected once after loading a save)",
                    FormID(current), FormID(g_lastSet));
            }
            auto* const next = ResolveMusic(cell);
            // The same music type keeps its track; anything else, no music included, switches as vanilla does.
            if (next == current) {
                g_lastSet = current;
                return RE::BSEventNotifyControl::kContinue;
            }
            spdlog::info("music continuity: switching [{:08X}] -> [{:08X}] at cell [{:08X}]",
                FormID(current), FormID(next), cell->GetFormID());
            if (current) {
                SendMusicEvent(current, kRemove);
            }
            if (next) {
                SendMusicEvent(next, kAdd);
            }
            a_changer->currentType = next;
            g_lastSet = next;
            return RE::BSEventNotifyControl::kContinue;
        }
    }

    void Install()
    {
        namespace ids = fusionframework::ids::MusicContinuity;
        REL::Relocation<std::uintptr_t> vtable{ ids::PlayerMusicChangerCellSinkVtable };
        const std::uintptr_t game = REL::Relocation<std::uintptr_t>{ ids::ProcessCellEvent }.address();
        const auto slot = reinterpret_cast<const std::uintptr_t*>(vtable.address())[1];
        if (slot != game) {
            spdlog::warn("music continuity unchanged: the music changer's cell handler is {:X}, not the game's {:X}",
                slot, game);
            return;
        }
        g_original = reinterpret_cast<ProcessCellEventFn>(vtable.write_vfunc(1, &ProcessCellEvent));
        spdlog::info("music continuity installed: the track continues across cells with the same music type");
    }
}
