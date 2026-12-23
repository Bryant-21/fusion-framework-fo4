#pragma once

#include "fusionframework/WorldStyle.h"

#include <RE/T/TESDataHandler.h>

#include <algorithm>
#include <string_view>
#include <vector>

namespace fusionfixes {
    // The loaded plugins a_belongs(name, master names) accepts. Valid from kGameDataReady.
    template <class Belongs>
    std::vector<const RE::TESFile*> LoadedFiles(Belongs a_belongs)
    {
        std::vector<const RE::TESFile*> accepted;
        const auto* data = RE::TESDataHandler::GetSingleton();
        if (!data)
            return accepted;
        const auto collect = [&](const RE::BSTArray<RE::TESFile*>& a_files) {
            for (const auto* file : a_files) {
                if (!file)
                    continue;
                std::vector<std::string_view> masters;
                for (std::uint32_t i = 0; i < file->masterCount && file->masterPtrs; ++i)
                    if (const auto* master = file->masterPtrs[i]) masters.push_back(master->GetFilename());
                if (a_belongs(file->GetFilename(), masters))
                    accepted.push_back(file);
            }
        };
        collect(data->compiledFileCollection.files);
        collect(data->compiledFileCollection.smallFiles);
        return accepted;
    }

    // FO3/FNV: the converted games and every plugin built on them.
    inline bool IsLegacyFallout(std::string_view a_name, const std::vector<std::string_view>& a_masters)
    {
        return fusionui::gamestyle::WorldStyleOf(a_name, a_masters) == "fnv";
    }

    inline bool IsOblivion(std::string_view a_name)
    {
        constexpr std::string_view kOblivion = "Oblivion.esm";
        return a_name.size() == kOblivion.size() && _strnicmp(a_name.data(), kOblivion.data(), kOblivion.size()) == 0;
    }

    // FO3/FNV and Oblivion, and every plugin built on them.
    inline bool IsLegacyWorld(std::string_view a_name, const std::vector<std::string_view>& a_masters)
    {
        return IsLegacyFallout(a_name, a_masters) || IsOblivion(a_name) || std::ranges::any_of(a_masters, IsOblivion);
    }
}
