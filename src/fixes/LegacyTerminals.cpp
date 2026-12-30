#include "fusionframework/Game.h"

#include "LegacyFalloutFiles.h"
#include "LegacyTerminalRules.h"
#include "LegacyTerminals.h"
#include "PatchRuntime.h"
#include "../GameIDs.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <vector>

namespace fusionfixes::legacyterminals {
    namespace {
        // ViewCaster::IsActivatable offers a terminal only to a player within 60 degrees of its reference's -Y side,
        // where FO4's screens face. FO3 and FNV screens face +X, some hundreds of units from the reference's origin
        // (the Vault 101 overseer's console), so their front never passes. Same test on 1.10.163, 1.11.221 and 1.11.240.
        using IsActivatableFn = bool (*)(void*, const RE::TESObjectREFR*);
        IsActivatableFn g_original = nullptr;
        RE::Setting* g_minDot = nullptr;  // read by IsActivatable only

        constexpr float kAnySide = -2.0F;

        std::vector<const RE::TESFile*> g_legacyFiles;

        const RE::BGSTerminal* LegacyTerminal(const RE::TESObjectREFR* a_ref)
        {
            const auto* base = a_ref ? a_ref->GetObjectReference() : nullptr;
            const auto* terminal = base ? base->As<RE::BGSTerminal>() : nullptr;
            return terminal && std::ranges::find(g_legacyFiles, terminal->GetFile(0)) != g_legacyFiles.end() ? terminal : nullptr;
        }

        // Main thread, as the pick.
        bool IsActivatable(void* a_caster, const RE::TESObjectREFR* a_ref)
        {
            const auto* terminal = LegacyTerminal(a_ref);
            const auto* player = RE::PlayerCharacter::GetSingleton();
            if (!terminal || !player || terminal->markersArray.empty())
                return g_original(a_caster, a_ref);

            const auto& marker = terminal->markersArray[0];
            const auto position = a_ref->GetPosition();
            const auto stand = player->GetPosition();
            const float minDot = g_minDot->GetFloat();
            if (!InFrontOfScreen({ position.x, position.y, a_ref->data.angle.z, a_ref->refScale / 100.0F },
                    { marker.position.x, marker.position.y, marker.heading }, stand.x, stand.y, minDot))
                return false;
            g_minDot->SetFloat(kAnySide);
            const bool activatable = g_original(a_caster, a_ref);
            g_minDot->SetFloat(minDot);
            return activatable;
        }

        // The game's terminal camera looks level. A console's screen lies back; the converter puts the user where a
        // camera turned down by the screen's tilt looks straight at it, and gives Screen:0's node that tilt (an upright
        // screen's node has none).
        // FirstPersonState::GetRotation adds the seated pitch to the camera's; UpdateSittingRotation, called each frame
        // by FirstPersonState::Update, keeps it while a menu has the look controls and zeroes it for a player not seated.
        struct FirstPersonState {
            std::byte pad00[0x64];
            float sittingPitch;
        };
        static_assert(offsetof(FirstPersonState, sittingPitch) == 0x64);  // OG and AE

        using UpdateSittingRotationFn = void (*)(FirstPersonState*);
        UpdateSittingRotationFn g_updateSittingRotation = nullptr;

        float ScreenLookDown(const RE::PlayerCharacter& a_player)
        {
            const auto ref = a_player.currentProcess->GetOccupiedFurniture().get();
            auto* model = ref && LegacyTerminal(ref.get()) ? ref->Get3D() : nullptr;
            static const RE::BSFixedString name{ "Screen:0" };
            const auto* screen = model ? model->GetObjectByName(name) : nullptr;
            return screen ? LookDown(screen->world.rotate[0].z) : 0.0F;  // rows are the node's axes; +X faces the user
        }

        void UpdateSittingRotation(FirstPersonState* a_state)
        {
            g_updateSittingRotation(a_state);
            using Clock = std::chrono::steady_clock;
            static Clock::time_point last;
            static float shown = 0.0F;
            const auto now = Clock::now();
            const float seconds = std::min(std::chrono::duration<float>(now - last).count(), 0.1F);
            last = now;
            using enum RE::SIT_SLEEP_STATE;
            const auto* player = RE::PlayerCharacter::GetSingleton();
            const auto state = player && player->currentProcess ? player->DoGetSitSleepState() : kNormal;
            const bool seated = state == kIsSitting;
            const float target = seated || state == kWantToSit || state == kWaitingForSitAnim ? ScreenLookDown(*player) : 0.0F;
            if (shown == 0.0F && target == 0.0F)
                return;
            // The terminal's menu opens as soon as the player sits and stops this update: the look goes down on the way and
            // is whole by then.
            shown = seated ? target : EaseLook(shown, target, seconds);
            a_state->sittingPitch = shown;
        }
    }

    void Install()
    {
        g_legacyFiles = LoadedFiles(IsLegacyFallout);
        if (g_legacyFiles.empty() || !VerifiedRuntime("legacy terminals"))
            return;
        auto* settings = RE::INISettingCollection::GetSingleton();
        g_minDot = settings ? settings->GetSetting("fMinTerminalActivateDotProduct:Gameplay") : nullptr;
        if (!g_minDot) {
            spdlog::warn("legacy terminals: fMinTerminalActivateDotProduct:Gameplay not found; unchanged");
            return;
        }
        // No entry-byte check: B21_Vehicles hooks the same function, and MinHook chains the two.
        namespace ids = fusionframework::ids::LegacyTerminals;
        const std::array hooks{
            fusionframework::hooks::Hook{ ids::IsActivatable, reinterpret_cast<void*>(&IsActivatable), reinterpret_cast<void**>(&g_original) },
            fusionframework::hooks::Hook{ ids::UpdateSittingRotation, reinterpret_cast<void*>(&UpdateSittingRotation),
                reinterpret_cast<void**>(&g_updateSittingRotation) },
        };
        if (fusionframework::hooks::Install(hooks, "legacy terminals"))
            spdlog::info("legacy terminals installed: terminals from {} FO3/FNV plugins are used from the side their screen faces",
                g_legacyFiles.size());
    }
}
