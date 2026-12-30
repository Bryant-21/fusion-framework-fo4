#include "fusionframework/Game.h"

#include "ConvertedGunPose.h"

#include <RE/N/NiControllerManager.h>
#include <RE/N/NiNode.h>
#include <RE/T/TESObjectREFR.h>

// A weapon that lies on the ground or shows in a menu has no animation graph: the game freezes it at the start of its
// "Idle" sequence, else of its first one. Guns converted before the converter put their resting sequence first list the
// shot first, and stood there with the slide back and the trigger pulled.
namespace fusionfixes::convertedgunpose {
namespace {
constexpr std::size_t kInitNonNPCAnimation = 0x99;
using Init_t = bool (*)(RE::TESObjectREFR*, RE::NiNode&);
Init_t original{};

void PutIdleFirst(RE::NiNode& model)
{
    static const RE::BSFixedString idle{ "LegacyIdle" };
    if (!model.controllers) return;
    auto* manager = RE::NiControllerManager::GetNiControllerManager(&model);
    if (!manager) return;
    auto& sequences = manager->sequenceArray;
    for (std::uint16_t index = 1; index < sequences.size(); ++index)
        if (sequences[index] && sequences[index]->name == idle) return std::swap(sequences[0], sequences[index]);
}

bool Init(RE::TESObjectREFR* ref, RE::NiNode& model)
{
    PutIdleFirst(model);
    return original(ref, model);
}
}

void Install()
{
    REL::Relocation<std::uintptr_t> table{ RE::VTABLE::TESObjectREFR[0] };
    // write_vfunc publishes the slot before it returns the original: a model can load on another thread in between.
    original = reinterpret_cast<const Init_t*>(table.address())[kInitNonNPCAnimation];
    table.write_vfunc(kInitNonNPCAnimation, &Init);
}
}
