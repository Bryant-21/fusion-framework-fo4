#include "fusionframework/Game.h"

#include "MovedMaterialSwaps.h"

#include <RE/B/BGSMaterialSwap.h>

#include <algorithm>
#include <string_view>
#include <utility>

namespace fusionfixes::movedmaterialswaps {
    namespace {
        // A conversion moves materials that would replace the game's own into this folder and renames them in its material
        // swaps too. Those swaps also paint models of the base game (robot parts), which still name the plain path.
        constexpr std::string_view kFolder = "FO76\\";
    }

    void Install()
    {
        auto* data = RE::TESDataHandler::GetSingleton();
        if (!data)
            return;
        std::size_t added = 0;
        for (auto* swap : data->GetFormArray<RE::BGSMaterialSwap>()) {
            const auto moved = [](const RE::BSFixedString& a_path) {
                const std::string_view path{ a_path.c_str() };
                return path.size() > kFolder.size() && _strnicmp(path.data(), kFolder.data(), kFolder.size()) == 0;
            };
            if (std::ranges::none_of(swap->swapMap, [&](const auto& a_row) { return moved(a_row.first); }))
                continue;
            // CommonLib's insert can write one slot past the end of a table the engine filled, so all rows go into a new one.
            RE::BSTHashMap<RE::BSFixedString, RE::BGSMaterialSwap::Entry> rows;
            for (const auto& [original, entry] : swap->swapMap)
                rows.emplace(original, entry);
            for (const auto& [original, entry] : swap->swapMap)
                if (moved(original))
                    added += rows.emplace(RE::BSFixedString{ original.c_str() + kFolder.size() }, entry).second;
            swap->swapMap = std::move(rows);
        }
        if (added)
            spdlog::info("moved material swaps: {} rows also match the base game's models", added);
    }
}
