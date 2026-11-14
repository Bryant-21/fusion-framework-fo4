#include "fusionframework/Game.h"
#include "fusionframework/FormLookup.h"
#include "fusionframework/Hooks.h"
#include "fusionframework/PluginCatalog.h"
#include "BattleMusic.h"
#include "BattleMusicRules.h"
#include "../GameIDs.h"

#include <format>
#include <mutex>
#include <ranges>

// FO4 starts and stops its combat music by sending its battle music type (BGSAudio::QBattleMusic) to the music
// manager. The swap sits on that send, so the add and its remove pair up whichever world the player is in by then.
// RE: docs/re/battle-music.md.
namespace fusionframework::battlemusic {
namespace {
// BSMusicEvent as CombatManager builds it on OG and AE.
struct MusicEvent {
    RE::BSIMusicType* type;
    std::uint32_t message;
    const char* debugMessage;
};
static_assert(sizeof(MusicEvent) == 0x18);

struct LoadedWorld {
    std::string plugin;
    const RE::TESFile* file{};
    RE::BGSMusicType* music{};
    std::vector<std::uint32_t> worldspaces;
};

using ProcessEventFn = void (*)(const MusicEvent*);

ProcessEventFn original{};
std::vector<LoadedWorld> worlds;
// Papyrus threads send music events too (MusicType.Add/Remove).
std::mutex swapLock;
Swap<RE::BSIMusicType> swap;

const RE::BSIMusicType* Fo4BattleMusic()
{
    static REL::Relocation<RE::BGSMusicType* (*)()> battleMusic{ids::BattleMusic::QBattleMusic};
    const auto* type = battleMusic();
    return type ? static_cast<const RE::BSIMusicType*>(type) : nullptr;
}

std::string Describe(const RE::TESForm* form) { return std::format("[{:08X}]", form ? form->GetFormID() : 0u); }

const LoadedWorld* WorldOf(const RE::TESObjectCELL& cell)
{
    const bool exterior = cell.IsExterior();
    const auto worldspace = exterior && cell.worldSpace ? cell.worldSpace->GetFormID() : 0u;
    // The last catalog in load order wins.
    for (const auto& world : worlds | std::views::reverse) {
        const auto owned = [&](std::uint32_t id) { return world.file->IsFormInMod(id); };
        if (Claims(world.worldspaces, exterior, cell.GetFormID(), worldspace, owned)) return &world;
    }
    return nullptr;
}

// Track conditions (FO76 picks by the strongest enemy's keywords) are tested once, when the fight's music starts.
bool AnyTrackPlayable(const RE::BGSMusicType& type)
{
    return std::ranges::any_of(type.tracks, [](const RE::BSIMusicTrack* track) { return track && track->TestCanPlay(); });
}

const RE::BSIMusicType* Choose()
{
    auto* player = RE::PlayerCharacter::GetSingleton();
    auto* cell = player ? player->GetParentCell() : nullptr;
    const auto* world = cell ? WorldOf(*cell) : nullptr;
    if (!world) return nullptr;
    if (!AnyTrackPlayable(*world->music)) {
        spdlog::info("battle music: no track of {}'s {} can play at cell {}; Fallout 4's battle music plays",
                     world->plugin, Describe(world->music), Describe(cell));
        return nullptr;
    }
    spdlog::info("battle music: {}'s {} plays at cell {}", world->plugin, Describe(world->music), Describe(cell));
    return world->music;
}

void ProcessEvent(const MusicEvent* event)
{
    const RE::BSIMusicType* carried = event->type;
    if (carried) {
        const std::scoped_lock guard{swapLock};
        carried = swap.Translate(carried, event->message, Fo4BattleMusic(), Choose);
    }
    if (carried == event->type) return original(event);
    auto swapped = *event;
    swapped.type = const_cast<RE::BSIMusicType*>(carried);
    original(&swapped);
}

std::optional<LoadedWorld> Load(const catalog::CatalogDocument& document)
{
    std::string error;
    const auto world = Parse(document.json, error);
    if (!world) {
        spdlog::error("battle music: {}: {}", document.plugin, error);
        return std::nullopt;
    }
    LoadedWorld loaded{document.plugin, forms::LoadedFile(document.plugin),
                       forms::LookupForm<RE::BGSMusicType>(world->music.id, world->music.plugin), {}};
    if (!loaded.file || !loaded.music) {
        spdlog::warn("battle music: {}: music {:06X}:{} is not loaded; skipped", document.plugin, world->music.id,
                     world->music.plugin);
        return std::nullopt;
    }
    for (const auto& key : world->worldspaces) {
        if (const auto* worldspace = forms::LookupForm<RE::TESWorldSpace>(key.id, key.plugin))
            loaded.worldspaces.push_back(worldspace->GetFormID());
        else
            spdlog::warn("battle music: {}: worldspace {:06X}:{} is not loaded", document.plugin, key.id, key.plugin);
    }
    // A list that resolved to nothing must not widen to every cell.
    if (!world->worldspaces.empty() && loaded.worldspaces.empty()) return std::nullopt;
    return loaded;
}
}

void Install()
{
    if (original) return;
    for (const auto& document : catalog::LoadDocuments("FusionFramework", "BattleMusic"))
        if (auto world = Load(document)) worlds.push_back(std::move(*world));
    if (worlds.empty()) return;
    if (!hooks::Install({ids::BattleMusic::ProcessMusicEvent, reinterpret_cast<void*>(ProcessEvent),
                         reinterpret_cast<void**>(&original)},
                        "battle music")) {
        worlds.clear();
        return;
    }
    for (const auto& world : worlds)
        spdlog::info("battle music: {} plays {} in {}", world.plugin, Describe(world.music),
                     world.worldspaces.empty() ? std::string("all of its cells") : std::format("{} worldspace(s)", world.worldspaces.size()));
}
}
