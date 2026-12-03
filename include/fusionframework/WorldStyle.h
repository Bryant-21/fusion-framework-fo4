#pragma once
// The game style Automatic takes from where the player is (fusionui::gamestyle::WorldStyleOf). Header only, so every
// Fusion DLL reads it itself without a framework export; any thread (it only reads the player's cell and its plugin).
#include "fusionui/GameStyle.h"

#include <RE/P/PlayerCharacter.h>
#include <RE/T/TESFile.h>
#include <RE/T/TESObjectCELL.h>
#include <RE/T/TESWorldSpace.h>

#include <string_view>
#include <vector>

namespace fusionframework::world {
    // Empty in a Fallout 4 world, in a cell no plugin defines, or before the player has a cell.
    inline std::string_view Style() {
        const auto* player = RE::PlayerCharacter::GetSingleton();
        const auto* cell = player ? player->GetParentCell() : nullptr;
        if (!cell) return {};
        const RE::TESForm* owner = cell->IsExterior() && cell->worldSpace ? static_cast<const RE::TESForm*>(cell->worldSpace) : cell;
        const auto* file = owner->GetFile(0);
        if (!file) return {};
        std::vector<std::string_view> masters;
        for (std::uint32_t i = 0; i < file->masterCount && file->masterPtrs; ++i)
            if (const auto* master = file->masterPtrs[i]) masters.push_back(master->GetFilename());
        return fusionui::gamestyle::WorldStyleOf(file->GetFilename(), masters);
    }
}
