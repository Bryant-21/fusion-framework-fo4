#pragma once
#include <RE/Fallout.h>

// The two lists of a baked cell, which CommonLibF4 does not name. The game makes, fills and frees them.
// insert() is only safe right after clear(): the game's free slot index starts one past the table.
namespace fusionframework {
struct CombinedRefs : RE::BSExtraData {
    static constexpr auto TYPE = RE::EXTRA_DATA_TYPE::kCellCombinedRefs;

    RE::BSTHashMap<std::uint32_t, std::uint32_t> meshOf;  // 18 - the objects merged, and the mesh each is in
    RE::BSTArray<std::uint32_t> meshes;                   // 48
    RE::BSTSet<RE::TESObjectREFR*> loaded;                // 60 - which of them exist
};
static_assert(offsetof(CombinedRefs, meshOf) == 0x18 && offsetof(CombinedRefs, meshes) == 0x48 && offsetof(CombinedRefs, loaded) == 0x60 &&
    sizeof(CombinedRefs) == 0x90);
static_assert(std::to_underlying(CombinedRefs::TYPE) == 0xC5);

// The single objects the cell's visibility file knows.
struct PrevisRefs : RE::BSExtraData {
    static constexpr auto TYPE = RE::EXTRA_DATA_TYPE::kCellPrevisRefs;

    RE::BSTSet<std::uint32_t> ids;  // 18
};
static_assert(offsetof(PrevisRefs, ids) == 0x18 && sizeof(PrevisRefs) == 0x48);
static_assert(std::to_underlying(PrevisRefs::TYPE) == 0x15);
}
