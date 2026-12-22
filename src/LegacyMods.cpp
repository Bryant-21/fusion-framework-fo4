#include "fusionframework/Game.h"
#include "LegacyMods.h"

#include <array>
#include <utility>

namespace fusionframework::legacy {
namespace {
struct Retired {
    const wchar_t* dll;
    const char* name;
    bool loaded{};
};
std::array<Retired, 2> mods{ { { L"B21_Stash.dll", "B21_Stash" }, { L"B21_PowerArmor.dll", "B21_PowerArmor" } } };
}  // namespace

void DetectDlls()
{
    for (auto& mod : mods) {
        mod.loaded = ::GetModuleHandleW(mod.dll) != nullptr;
        if (mod.loaded) spdlog::warn("{}.dll is loaded: it runs its own feature and Fusion Framework's copy stays off", mod.name);
    }
}

bool DllLoaded(Mod mod) { return mods[std::to_underlying(mod)].loaded; }

}  // namespace fusionframework::legacy
