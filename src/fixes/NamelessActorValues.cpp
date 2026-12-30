#include "fusionframework/Game.h"

#include "NamelessActorValues.h"

#include <RE/A/ActorValueInfo.h>

#include <format>

// An actor value whose record has no EditorID keeps a null name. The game's own getter turns that into an empty text, but
// F4SE plugins that look an actor value up by name read the member itself and crash on the null.
namespace fusionfixes::namelessactorvalues {
namespace {
constexpr std::size_t kLoad = 0x9;
using Load_t = bool (*)(RE::ActorValueInfo*, RE::TESFile*);
Load_t original{};

bool Load(RE::ActorValueInfo* value, RE::TESFile* file)
{
    const bool loaded = original(value, file);
    // The virtual calls, because the member lies elsewhere on 1.10.163 than CommonLib's layout says.
    const char* name = value->GetFormEditorID();
    if (!name || !*name) {
        const auto generated = std::format("B21_AVIF_{:08X}", value->GetFormID());
        value->SetFormEditorID(generated.c_str());
        spdlog::info("nameless actor values: {:08X} is now {}", value->GetFormID(), generated);
    }
    return loaded;
}
}

void Install()
{
    REL::Relocation<std::uintptr_t> table{ RE::VTABLE::ActorValueInfo[0] };
    original = reinterpret_cast<const Load_t*>(table.address())[kLoad];
    table.write_vfunc(kLoad, &Load);
}
}
