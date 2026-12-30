#include "fusionframework/Game.h"

#include "TalkingObjects.h"

#include "../GameIDs.h"
#include "fusionframework/Hooks.h"

namespace fusionfixes::talkingobjects {
namespace {
using Speak = std::uint64_t (*)(RE::TESObjectREFR*, RE::BSSoundHandle*, RE::TESTopic*, RE::TESObjectREFR*, RE::BGSSoundOutput*,
    const RE::BGSSoundCategory*);
Speak original{};

// Used by the player, a talking object finds its greeting with the player as the listener, but says it with none. The game
// then checks the line again, and one that asks something of its listener ("is it the player") was dropped without a word.
std::uint64_t SpeakToPlayer(RE::TESObjectREFR* object, RE::BSSoundHandle* sound, RE::TESTopic* topic, RE::TESObjectREFR* listener,
    RE::BGSSoundOutput* output, const RE::BGSSoundCategory* category)
{
    constexpr std::uint16_t kHello = 0x58, kGreeting = 0x76;
    if (topic && !listener && (topic->data.subtype == kGreeting || topic->data.subtype == kHello)) listener = RE::PlayerCharacter::GetSingleton();
    return original(object, sound, topic, listener, output, category);
}
}

void Install()
{
    const fusionframework::hooks::Hook hook{ fusionframework::ids::TalkingObjects::Speak, reinterpret_cast<void*>(&SpeakToPlayer),
        reinterpret_cast<void**>(&original) };
    if (fusionframework::hooks::Install(hook, "talking objects")) spdlog::info("talking objects: they greet the player who uses them");
}
}
