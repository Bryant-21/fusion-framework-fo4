#include "fusionframework/FileSize.h"
#include "fusionframework/Game.h"

#include "../GameIDs.h"
#include "../tes/ConvertedPlugins.h"
#include "ConvertedFaces.h"
#include "PatchRuntime.h"

#include <RE/B/BGSSaveLoadGame.h>
#include <RE/C/CHANGE_TYPES.h>

#include <mutex>
#include <unordered_map>

// The game uses ready-made faces (FaceGeom) only for people of Fallout4.esm, its DLCs and Creation Club plugins, and builds
// every other head from the race's parts. A conversion ships the ready-made faces of its people, and theirs often have no
// parts to build from: without this, a named ghoul has the face every ghoul has.
namespace fusionfixes::convertedfaces {
namespace {
using UsesReadyFaceFn = bool (*)(RE::TESNPC*);

constexpr std::array<std::uint8_t, 16> kEntry{ 0x48, 0x89, 0x5C, 0x24, 0x08, 0x57, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x8B, 0xD9, 0x48, 0x85, 0xC9 };

UsesReadyFaceFn original{};
std::mutex lock;
std::unordered_map<std::uint32_t, bool> shipped;

bool ShipsFace(const RE::TESNPC& npc)
{
    const std::scoped_lock guard{ lock };
    const auto [face, added] = shipped.try_emplace(npc.GetFormID(), false);
    if (added) {
        const auto* file = npc.GetFile(0);
        if (file && fusionframework::tes::IsConvertedPlugin(*file)) {
            const auto path = std::format("Meshes\\Actors\\Character\\FaceGenData\\FaceGeom\\{}\\{:08X}.nif", file->GetFilename(), npc.GetFormID() & 0xFFFFFF);
            face->second = fusionframework::files::Size(path.c_str()).has_value();
        }
    }
    return face->second;
}

// Several loader threads ask at once.
bool UsesReadyFace(RE::TESNPC* npc)
{
    if (original(npc)) return true;
    if (!npc) return false;
    auto* person = npc->GetRootFaceNPC();
    if (!ShipsFace(*person)) return false;
    // A face changed during play is in the save, not in the file.
    auto* save = RE::BGSSaveLoadGame::GetSingleton();
    return !save || !save->GetChange(person, RE::BGSChangeFlags{ std::to_underlying(RE::CHANGE_TYPES::kNPCFace) });
}
}

void Install()
{
    if (!VerifiedRuntime("converted faces")) return;
    const auto site = REL::Relocation<std::uintptr_t>{ fusionframework::ids::ConvertedFaces::UsesReadyFace }.address();
    if (!VerifySite("converted faces", site, kEntry)) return;
    if (fusionframework::hooks::Install({ site, reinterpret_cast<void*>(&UsesReadyFace), reinterpret_cast<void**>(&original) }, "converted faces"))
        spdlog::info("converted faces installed: people of a converted plugin get the face made for them");
}
}
