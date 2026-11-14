#pragma once
#include <RE/Fallout.h>

namespace fusionframework::tes {
// The engine equips a shield at equip index 1 (the left hand); the shield biped object is only filled once its 3D loads.
inline RE::TESObjectARMO* EquippedShield(RE::Actor& actor)
{
    RE::BGSObjectInstance item{nullptr, nullptr};
    if (actor.currentProcess) actor.GetEquippedItem(&item, RE::BGSEquipIndex{1});
    return item.object ? item.object->As<RE::TESObjectARMO>() : nullptr;
}

inline bool CarriesConvertedShield(const RE::Actor& actor)
{
    if (!actor.inventoryList) return false;
    RE::BSAutoLock<RE::BSReadWriteLock, RE::BSAutoLockReadLockPolicy> lock(actor.inventoryList->rwLock);
    for (const auto& item : actor.inventoryList->data) {
        const auto* armor = item.object ? item.object->As<RE::TESObjectARMO>() : nullptr;
        if (!armor || !armor->HasKeywordString("B21_TES_ShieldEquipment")) continue;
        for (auto* stack = item.stackData.get(); stack; stack = stack->nextStack.get())
            if (stack->GetCount() > 0) return true;
    }
    return false;
}
}
