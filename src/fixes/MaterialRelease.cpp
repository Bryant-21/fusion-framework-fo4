#include "fusionframework/Game.h"
#include "MaterialRelease.h"

#include "../GameIDs.h"
#include "MaterialReleaseRules.h"
#include "PatchRuntime.h"

// BSMaterialManager::UnregisterMaterial lowers a material's use count before it takes the table's lock. In that gap
// RegisterMaterial on another thread can find the material and give it back again. Then both threads see a count of zero
// under the lock and both delete it.
namespace fusionfixes::materialrelease {
namespace {
constexpr std::string_view kFeature = "material release";
// Up to the test of the flag that says the table is in use.
constexpr std::array<std::uint8_t, 9> kEntry{ 0x40, 0x56, 0x57, 0x48, 0x83, 0xEC, 0x28, 0x80, 0x3D };
constexpr std::uint32_t kNotInTable = 0xFFFFFFFF;

void (*original)(Table*, Material*){};
const bool* active{};
const void* gone{};

void Unregister(Table* table, Material* material)
{
    if (!*active || material->key == kNotInTable) return original(table, material);
    if (Release(*table, *material, gone)) delete reinterpret_cast<RE::BSShaderMaterial*>(material);
}
}

void Install()
{
    if (!VerifiedRuntime(kFeature)) return;
    namespace ids = fusionframework::ids::MaterialRelease;
    const auto site = REL::Relocation<std::uintptr_t>{ ids::UnregisterMaterial }.address();
    if (!VerifySite(kFeature, site, kEntry)) return;
    active = REL::Relocation<const bool*>{ ids::TableActive }.get();
    gone = REL::Relocation<const void*>{ ids::RemovedSlot }.get();
    if (fusionframework::hooks::Install(
            fusionframework::hooks::Hook{ site, reinterpret_cast<void*>(&Unregister), reinterpret_cast<void**>(&original) }, kFeature))
        spdlog::info("{} installed: a material's last use ends under the lock of the material table", kFeature);
}
}
