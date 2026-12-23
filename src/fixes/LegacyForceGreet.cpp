#include "fusionframework/Game.h"

#include "LegacyFalloutFiles.h"
#include "LegacyForceGreet.h"
#include "PatchRuntime.h"
#include "../GameIDs.h"

#include <algorithm>
#include <array>
#include <vector>

namespace fusionfixes::legacyforcegreet {
    namespace {
        std::array<std::uintptr_t, 1> g_original{};
        // Filled once at kGameDataReady, before any package runs; read-only afterwards.
        std::vector<const RE::TESFile*> g_legacyFiles;

        // A ForceGreet package picks the line from its own topic, but the queued task drops any line that is not a
        // Hello and looks the actor's greeting up again. FO3 and FNV packages say the line they name, and quests wait
        // for its end script (Fallout 3's birthday: Dad's line gives movement back).
        bool SaysOwnLine(RE::Actor* a_actor, RE::TESTopicInfo* a_info)
        {
            if (!a_actor || !a_info || !a_info->parentTopic ||
                a_info->parentTopic->data.subtype == static_cast<std::uint16_t>(RE::DIALOGUE_SUBTYPE::kMisc_Greeting) ||
                std::ranges::find(g_legacyFiles, a_info->GetFile(0)) == g_legacyFiles.end())
                return false;
            // A package that runs on after its line gets the greeting the second time: a line that led to choices has
            // no menu here, the greeting has.
            const auto* high = a_actor->currentProcess ? a_actor->currentProcess->high : nullptr;
            return high && high->lastGreeting != a_info;
        }

        void QueueActorGreetPlayer(void* a_queue, RE::Actor* a_actor, RE::TESTopicInfo* a_info)
        {
            if (!SaysOwnLine(a_actor, a_info)) {
                reinterpret_cast<decltype(&QueueActorGreetPlayer)>(g_original[0])(a_queue, a_actor, a_info);
                return;
            }
            F4SE::GetTaskInterface()->AddTask([handle = a_actor->GetHandle(), a_info] {
                const auto ref = handle.get();
                auto* actor = ref ? ref->As<RE::Actor>() : nullptr;
                if (!actor)
                    return;
                using StartGreetingPlayerFn = bool (*)(RE::Actor*, RE::TESTopicInfo*, bool);
                static const REL::Relocation<StartGreetingPlayerFn> start{ fusionframework::ids::LegacyForceGreet::StartGreetingPlayer };
                const bool said = start(actor, a_info, false);
                spdlog::info("legacy force greet: {:08X} {} its package's line {:08X}", actor->GetFormID(), said ? "says" : "cannot say",
                    a_info->GetFormID());
            });
        }
    }

    void Install()
    {
        constexpr std::string_view kFeature = "legacy force greet";
        g_legacyFiles = LoadedFiles(IsLegacyFallout);
        if (g_legacyFiles.empty() || !VerifiedRuntime(kFeature))
            return;
        constexpr std::array<std::uint8_t, 15> kEntry{ 0x48, 0x89, 0x5C, 0x24, 0x08, 0x48, 0x89, 0x6C, 0x24, 0x10, 0x48, 0x89, 0x74, 0x24, 0x20 };
        const auto site = REL::Relocation<std::uintptr_t>{ fusionframework::ids::LegacyForceGreet::QueueActorGreetPlayer }.address();
        if (!VerifySite(kFeature, site, kEntry))
            return;
        if (Detour(kFeature, std::array{ site }, std::array{ reinterpret_cast<std::uintptr_t>(&QueueActorGreetPlayer) }, g_original))
            spdlog::info("legacy force greet installed: packages from {} FO3/FNV plugins say the line they name", g_legacyFiles.size());
    }
}
