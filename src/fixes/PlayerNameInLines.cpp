#include "PatchRuntime.h"
#include "PlayerNameInLines.h"
#include "../GameIDs.h"

#include <RE/D/DialogueResponse.h>

namespace fusionfixes::playernameinlines {
    namespace {
        std::array<std::uintptr_t, 1> g_original{};

        // The game fills tags in the short text of an answer and never in the spoken line, so a subtitle showed them raw.
        // Only this one is filled here: it means the player in every quest, whether or not the quest has such an alias.
        RE::DialogueResponse* Construct(RE::DialogueResponse* a_line, RE::TESTopic* a_topic, RE::TESTopicInfo* a_info,
            RE::TESObjectREFR* a_speaker, RE::TESResponse* a_response, RE::TESQuest* a_quest)
        {
            reinterpret_cast<decltype(&Construct)>(g_original[0])(a_line, a_topic, a_info, a_speaker, a_response, a_quest);
            constexpr std::string_view kTag{ "<Alias=Player>" };
            std::string text{ a_line->text.c_str() };
            auto at = text.find('<');
            const auto* player = at != std::string::npos ? RE::PlayerCharacter::GetSingleton() : nullptr;
            const auto* person = player ? player->GetObjectReference() : nullptr;
            if (!person)
                return a_line;
            const std::string name{ RE::TESFullName::GetFullName(*person) };
            while (at != std::string::npos) {
                // The game reads tags in any letter case.
                const bool tag = _strnicmp(text.c_str() + at, kTag.data(), kTag.size()) == 0;
                if (tag)
                    text.replace(at, kTag.size(), name);
                at = text.find('<', at + (tag ? name.size() : 1));
            }
            a_line->text = text.c_str();
            return a_line;
        }
    }

    void Install()
    {
        constexpr std::string_view kFeature = "player's name in lines";
        const auto og = VerifiedRuntime(kFeature);
        if (!og)
            return;
        const std::array<std::uint8_t, 5> entry{ 0x48, 0x89, 0x5C, 0x24, static_cast<std::uint8_t>(*og ? 0x18 : 0x10) };
        const auto site = REL::Relocation<std::uintptr_t>{ fusionframework::ids::PlayerNameInLines::ConstructLine }.address();
        if (VerifySite(kFeature, site, entry) &&
            Detour(kFeature, std::array{ site }, std::array{ reinterpret_cast<std::uintptr_t>(&Construct) }, g_original))
            spdlog::info("player's name in lines: a spoken line that asks for the player's name gets it");
    }
}
