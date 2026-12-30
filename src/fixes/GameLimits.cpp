#include "fusionframework/Game.h"

#include "../GameIDs.h"
#include "AnimationSets.h"
#include "AnimationSetsRules.h"
#include "GameLimits.h"
#include "LongArchiveLists.h"
#include "PatchGate.h"
#include "PluginLimitRules.h"

#include "kit/Localization.h"

#include <algorithm>
#include <format>

namespace fusionfixes::limits {
    namespace {
        constexpr std::uint32_t kMaxLight = 4096;
        // Addictol's bArchiveLimits.
        constexpr std::uint32_t kAddictolArchives = 0x10000;

        // Texture archives are counted in a table of their own, which is not read here.
        std::optional<Row> Archives()
        {
            constexpr std::array<std::uint8_t, 5> entry{ 0x48, 0x89, 0x5C, 0x24, 0x10 };
            constexpr std::array<std::uint8_t, 2> compare{ 0x3B, 0xB7 };  // cmp esi, [rdi+count]
            constexpr std::ptrdiff_t compareAt = 0x42;
            static const auto add = REL::Relocation<const std::uint8_t*>{ RE::ID::BSResource::Archive2::Index::AddDataFile }.get();
            static const REL::Relocation<const std::byte* const*> manager{ fusionframework::ids::Limits::ArchiveManager };
            if (!*manager || !SameBytes(add + compareAt, compare))
                return std::nullopt;
            std::uint32_t offset = 0;
            std::memcpy(&offset, add + compareAt + compare.size(), sizeof(offset));
            auto slots = ArchiveSlots(offset);
            if (slots && !SameBytes(add, entry))
                slots = ::GetModuleHandleW(L"Addictol.dll") ? std::optional{ kAddictolArchives } : std::nullopt;
            if (!slots)
                return std::nullopt;
            constexpr std::ptrdiff_t indexInManager = 8;
            return Row{ Table::kArchives, *reinterpret_cast<const std::uint32_t*>(*manager + indexInManager + offset), *slots };
        }

        const char* EnglishName(Table a_table)
        {
            switch (a_table) {
            case Table::kFullPlugins: return "full plugins";
            case Table::kLightPlugins: return "light plugins";
            case Table::kArchives: return "archives without textures";
            case Table::kAnimationSets: return "animation sets";
            default: return "characters in the longest archive list";
            }
        }
    }

    std::vector<Row> Read()
    {
        std::vector<Row> rows;
        if (const auto* data = RE::TESDataHandler::GetSingleton()) {
            rows.push_back({ Table::kFullPlugins, data->compiledFileCollection.files.size(), static_cast<std::uint32_t>(pluginlimit::kMaxFull) });
            rows.push_back({ Table::kLightPlugins, data->compiledFileCollection.smallFiles.size(), kMaxLight });
        }
        if (const auto archives = Archives())
            rows.push_back(*archives);
        if (const auto sets = animationsets::InUse())
            rows.push_back({ Table::kAnimationSets, sets->sets, animationsets::kMostSets, sets->share });
        if (const auto list = longarchivelists::Longest())
            rows.push_back({ Table::kArchiveList, list, longarchivelists::Limit() });
        return rows;
    }

    std::string Describe(const std::vector<Row>& a_rows)
    {
        std::string text;
        for (const auto& row : a_rows)
            text += std::format("{}{}: {} of {}", text.empty() ? "" : "; ", EnglishName(row.table), row.used, row.limit);
        return text;
    }

    std::string Name(Table a_table)
    {
        using fusionui::localization::Text;
        switch (a_table) {
        case Table::kFullPlugins: return Text("Full plugins (.esm, .esp)");
        case Table::kLightPlugins: return Text("Light plugins");
        case Table::kArchives: return Text("Archives (.ba2) without textures");
        case Table::kAnimationSets: return Text("Animation sets");
        default: return Text("Characters in the longest archive list");
        }
    }
}
