#include "fusionframework/Game.h"
#include "fusionframework/PapyrusCompat.h"
#include "RecordText.h"
#include "Text.h"

#include "fusionframework/FormLookup.h"

#include <cstddef>

namespace fusionframework::powerarmor::recordtext {
namespace {
constexpr auto kPlugin = "FusionFramework.esl";

// Game layouts CommonLib only declares (unchanged in AE 1.11.240).
struct ActivateChoice {
    std::uintptr_t* vtable;
    std::byte head[0x10];
    RE::BGSLocalizedString label;
};
struct EntryPoint {
    std::uintptr_t* vtable;
    std::byte head[0x10];
    ActivateChoice* data;
};
static_assert(offsetof(ActivateChoice, label) == 0x18 && offsetof(EntryPoint, data) == 0x18);

using TypeOf = std::uint32_t (*)(const void*);
constexpr std::uint32_t kEntryPointEntry = 2, kActivateChoiceData = 4;

void SetChoice(RE::BGSPerk* perk)
{
    if (!perk || perk->perkEntries.empty()) return;
    auto* entry = reinterpret_cast<EntryPoint*>(perk->perkEntries[0]);
    if (!entry || reinterpret_cast<TypeOf>(entry->vtable[4])(entry) != kEntryPointEntry || !entry->data ||
        reinterpret_cast<TypeOf>(entry->data->vtable[1])(entry->data) != kActivateChoiceData) return;
    entry->data->label = i18n::Text("COLLECT");
}
}

void Apply()
{
    if (auto* chassis = fusionframework::forms::LookupForm<RE::TESObjectARMO>(0x000805, kPlugin))
        chassis->fullName = i18n::Text("Power Armor Chassis");
    SetChoice(fusionframework::forms::LookupForm<RE::BGSPerk>(0x00080A, kPlugin));
}
}
