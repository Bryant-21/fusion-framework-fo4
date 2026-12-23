#include "fusionframework/Game.h"
#include "fusionframework/Paths.h"
#include "fusionframework/tes/ChildWorldLodRules.h"

#include "ChildWorldLod.h"
#include "../GameIDs.h"
#include "../fixes/PatchRuntime.h"
#include "../fixes/ScaleformFirstInit.h"

#include <REL/Trampoline.h>

#include <algorithm>
#include <cstddef>
#include <format>
#include <fstream>
#include <string>
#include <unordered_map>
#include <vector>

namespace fusionframework::tes::childlod {
namespace {
using WorldSpaceGetter = RE::TESWorldSpace* (*)(RE::TES*);
WorldSpaceGetter g_getWorldSpace = nullptr;
// Written once at kGameDataReady before the call is patched; terrain update jobs read it off the main thread.
std::vector<const RE::TESWorldSpace*> g_borrowers;
std::vector<const RE::TESWorldSpace*> g_offsetOwners;
REL::Trampoline g_trampoline{"FusionFramework_ChildWorldLod"};

bool Contains(const std::vector<const RE::TESWorldSpace*>& worlds, const RE::TESWorldSpace* world)
{
    return std::ranges::find(worlds, world) != worlds.end();
}

// Skyrim (and FO3) hide a parent's object LOD over the loaded cells of a city worldspace that borrows it; FO4 only
// does so in the LOD's own world, so Tamriel's city stand-ins draw over Whiterun's streets. Called only from
// BGSTerrainNode::CheckIntersectsLoadedRange. There a borrowing child reads as the LOD's world, and the per-cell
// hide then tests the child's own cells (BuildCellCache keeps the real current world).
RE::TESWorldSpace* LodWorld(RE::TES* tes)
{
    auto* world = g_getWorldSpace(tes);
    while (world && Contains(g_borrowers, world)) world = world->parentWorld;
    return world;
}

// Called only from BGSTerrainManager::Update, which reads nothing but worldMapOffsetData from the result. The record
// keeps its offset: the map places the player and markers with it.
RE::TESWorldSpace* LodOffsetWorld(RE::TES* tes)
{
    alignas(RE::TESWorldSpace) static std::byte noOffset[sizeof(RE::TESWorldSpace)]{};
    auto* world = g_getWorldSpace(tes);
    return Contains(g_offsetOwners, world) ? reinterpret_cast<RE::TESWorldSpace*>(noOffset) : world;
}

bool IsConvertedPlugin(const RE::TESFile& file, std::unordered_map<std::string, bool>& known)
{
    const std::string name{file.GetFilename()};
    if (const auto it = known.find(name); it != known.end()) return it->second;
    std::vector<std::uint8_t> header(64 * 1024);
    std::ifstream stream{paths::GameRoot() / "Data" / name, std::ios::binary};
    stream.read(reinterpret_cast<char*>(header.data()), static_cast<std::streamsize>(header.size()));
    header.resize(static_cast<std::size_t>(stream.gcount()));
    const auto author = rules::PluginAuthor(header);
    return known[name] = author && rules::IsConvertedPluginAuthor(*author);
}
}

void Install()
{
    auto* data = RE::TESDataHandler::GetSingleton();
    if (!data) return;
    std::unordered_map<std::string, bool> converted;
    for (const auto* world : data->GetFormArray<RE::TESWorldSpace>()) {
        if (!world) continue;
        const bool hasParent = world->parentWorld != nullptr;
        const bool usesParentLod = world->parentUseFlags.all(RE::TESWorldSpace::PARENT_USE_FLAG::kLOD);
        const auto& offset = world->worldMapOffsetData;
        const bool borrows = rules::SharesParentLodGrid(hasParent, usesParentLod, offset.mapOffsetX, offset.mapOffsetY);
        if (!borrows &&
            !rules::MapOffsetMovesOwnLod(hasParent, usesParentLod, offset.mapOffsetX, offset.mapOffsetY, offset.mapOffsetZ))
            continue;
        const auto* file = world->GetFile(0);
        if (file && IsConvertedPlugin(*file, converted)) (borrows ? g_borrowers : g_offsetOwners).push_back(world);
    }
    if (g_borrowers.empty() && g_offsetOwners.empty()) return;

    const auto drop = [](std::string_view why) {
        spdlog::warn("child world LOD unchanged: {}", why);
        g_borrowers.clear();
        g_offsetOwners.clear();
    };
    const auto og = fusionfixes::VerifiedRuntime("child world LOD");
    if (!og) return drop("runtime not verified");
    using namespace ids::ChildWorldLod;
    struct Site {
        std::uintptr_t address;
        std::string_view name;
        WorldSpaceGetter hook;
    };
    std::vector<Site> sites;
    if (!g_borrowers.empty()) {
        sites.push_back({REL::Relocation<std::uintptr_t>{CheckIntersectsLoadedRange}.address() + kGetWorldSpaceCallOffset,
            "CheckIntersectsLoadedRange+0x1B", &LodWorld});
        // On AE every RunUpdate re-runs the check inside BGSTerrainNode::Update, so one site alone changes nothing there.
        if (!*og)
            sites.push_back({REL::Relocation<std::uintptr_t>{TerrainNodeUpdateAE}.address() + kNodeUpdateGetWorldSpaceCallOffsetAE,
                "BGSTerrainNode::Update+0x3B", &LodWorld});
    }
    if (!g_offsetOwners.empty())
        sites.push_back({REL::Relocation<std::uintptr_t>{TerrainManagerUpdate}.address() + (*og ? kMapOffsetCallOg : kMapOffsetCallAe),
            "BGSTerrainManager::Update's map offset", &LodOffsetWorld});
    const auto target = REL::Relocation<std::uintptr_t>{GetWorldSpace}.address();
    for (const auto& site : sites)
        if (!fusionfixes::scaleforminit::CallsTarget(reinterpret_cast<const std::uint8_t*>(site.address), site.address, target))
            return drop(std::format("{} does not call TES::GetWorldSpace; jump owner={}", site.name,
                fusionfixes::JumpOwner(site.address)));
    g_getWorldSpace = reinterpret_cast<WorldSpaceGetter>(target);
    g_trampoline.create(16 * sites.size());
    for (const auto& site : sites) {
        g_trampoline.write_call<5>(site.address, site.hook);
        spdlog::info("child world LOD: {} goes through the LOD world", site.name);
    }
    for (const auto* world : g_borrowers)
        spdlog::info("child world LOD: {} ({}) hides {}'s object LOD over its loaded cells", world->GetFormEditorID(),
            world->GetFile(0)->GetFilename(), world->parentWorld->GetFormEditorID());
    for (const auto* world : g_offsetOwners)
        spdlog::info("child world LOD: {} ({}) draws its own LOD in place, not moved by its map offset", world->GetFormEditorID(),
            world->GetFile(0)->GetFilename());
}
}
