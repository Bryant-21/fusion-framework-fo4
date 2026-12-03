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
    RE::BGSMusicType* death{};
    RE::BGSMusicType* dungeonCleared{};
    std::vector<std::pair<const RE::BSIMusicType*, RE::BGSMusicType*>> swaps;
};
using Slot = RE::BGSMusicType* LoadedWorld::*;

using ProcessEventFn = void (*)(const MusicEvent*);

ProcessEventFn original{};
std::vector<LoadedWorld> worlds;
// Papyrus threads send music events too (MusicType.Add/Remove).
std::mutex swapLock;
Swap<RE::BSIMusicType> swap;

const RE::BSIMusicType* AsMusicType(const RE::BGSMusicType* type)
{
    return type ? static_cast<const RE::BSIMusicType*>(type) : nullptr;
}

const RE::BSIMusicType* Fo4BattleMusic()
{
    static REL::Relocation<RE::BGSMusicType* (*)()> battleMusic{ids::BattleMusic::QBattleMusic};
    return AsMusicType(battleMusic());
}

// FO4 adds its death and dungeon cleared music and never removes them; each plays once and ends, so every add picks
// its own stand-in and nothing pairs.
std::pair<Slot, const char*> OneShotSlot(const RE::BSIMusicType* type)
{
    static REL::Relocation<RE::BGSMusicType* (*)()> death{ids::BattleMusic::QDeathMusic};
    static REL::Relocation<RE::BGSMusicType* (*)()> dungeonCleared{ids::BattleMusic::QDungeonClearedMusic};
    if (type == AsMusicType(death())) return {&LoadedWorld::death, "death"};
    if (type == AsMusicType(dungeonCleared())) return {&LoadedWorld::dungeonCleared, "dungeon cleared"};
    return {nullptr, nullptr};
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

RE::BGSMusicType* SwapIn(const LoadedWorld& world, const RE::BSIMusicType* type)
{
    const auto found = std::ranges::find(world.swaps, type, &decltype(world.swaps)::value_type::first);
    return found == world.swaps.end() ? nullptr : found->second;
}

bool Swapped(const RE::BSIMusicType* type)
{
    return std::ranges::any_of(worlds, [type](const LoadedWorld& world) { return SwapIn(world, type); });
}

template <class Pick>
const RE::BSIMusicType* Choose(Pick&& pick, const char* what)
{
    auto* player = RE::PlayerCharacter::GetSingleton();
    auto* cell = player ? player->GetParentCell() : nullptr;
    const auto* world = cell ? WorldOf(*cell) : nullptr;
    const auto* music = world ? pick(*world) : nullptr;
    if (!music) return nullptr;
    if (!AnyTrackPlayable(*music)) {
        spdlog::info("battle music: no track of {}'s {} music {} can play at cell {}; Fallout 4's plays", world->plugin,
                     what, Describe(music), Describe(cell));
        return nullptr;
    }
    spdlog::info("battle music: {}'s {} music {} plays at cell {}", world->plugin, what, Describe(music), Describe(cell));
    return music;
}

void Send(const MusicEvent& event, const RE::BSIMusicType* type)
{
    auto copy = event;
    copy.type = const_cast<RE::BSIMusicType*>(type);
    original(&copy);
}

void ProcessEvent(const MusicEvent* event)
{
    const RE::BSIMusicType* carried = event->type;
    std::vector<const RE::BSIMusicType*> standIns;
    if (carried) {
        const std::scoped_lock guard{swapLock};
        const auto [slot, what] = event->message == kAdd ? OneShotSlot(carried) : std::pair<Slot, const char*>{};
        if (slot) {
            if (const auto* standIn = Choose([slot](const LoadedWorld& world) { return world.*slot; }, what)) carried = standIn;
        } else if (carried == Fo4BattleMusic()) {
            carried = swap.Translate(carried, event->message, Fo4BattleMusic(),
                                     [] { return Choose([](const LoadedWorld& world) { return world.music; }, "battle"); });
        } else if (Swapped(carried)) {
            // Script and trigger music has no pairing to follow: an add plays the world's stand-in, and every other
            // message also reaches each stand-in, which may still be queued after the player left its world.
            if (event->message == kAdd) {
                if (const auto* standIn = Choose([carried](const LoadedWorld& world) { return SwapIn(world, carried); }, "stand-in"))
                    carried = standIn;
            } else {
                for (const auto& world : worlds)
                    if (const auto* standIn = SwapIn(world, carried)) standIns.push_back(standIn);
            }
        }
    }
    for (const auto* standIn : standIns) Send(*event, standIn);
    if (carried == event->type) return original(event);
    Send(*event, carried);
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
    for (auto [key, slot] : {std::pair{world->death, &LoadedWorld::death}, std::pair{world->dungeonCleared, &LoadedWorld::dungeonCleared}}) {
        if (!key) continue;
        loaded.*slot = forms::LookupForm<RE::BGSMusicType>(key->id, key->plugin);
        if (!(loaded.*slot)) spdlog::warn("battle music: {}: music {:06X}:{} is not loaded", document.plugin, key->id, key->plugin);
    }
    for (const auto& [from, to] : world->swaps) {
        const auto* type = forms::LookupForm<RE::BGSMusicType>(from.id, from.plugin);
        auto* standIn = forms::LookupForm<RE::BGSMusicType>(to.id, to.plugin);
        if (type && standIn)
            loaded.swaps.emplace_back(AsMusicType(type), standIn);
        else
            spdlog::warn("battle music: {}: swap {:06X}:{} -> {:06X}:{} is not loaded", document.plugin, from.id, from.plugin, to.id, to.plugin);
    }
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
        spdlog::info("battle music: {} plays {} and {} swapped type(s) in {}", world.plugin, Describe(world.music), world.swaps.size(),
                     world.worldspaces.empty() ? std::string("all of its cells") : std::format("{} worldspace(s)", world.worldspaces.size()));
}
}
