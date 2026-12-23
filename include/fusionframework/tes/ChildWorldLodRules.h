#pragma once
// Pure rules of the converted-world LOD fixes (src/tes/ChildWorldLod.cpp).

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace fusionframework::tes::rules {
// Every BACUP conversion writes the converter ("modkit-<pair>") as its plugin's author.
constexpr bool IsConvertedPluginAuthor(std::string_view author)
{
    return author.starts_with("modkit-");
}

// CNAM of the TES4 header record at the start of a plugin file.
inline std::optional<std::string> PluginAuthor(std::span<const std::uint8_t> file)
{
    constexpr std::size_t kRecordHeader = 24;
    constexpr std::size_t kFieldHeader = 6;
    if (file.size() < kRecordHeader || std::memcmp(file.data(), "TES4", 4) != 0) return std::nullopt;
    std::uint32_t dataSize = 0;
    std::memcpy(&dataSize, file.data() + 4, sizeof(dataSize));
    const auto end = std::min<std::size_t>(file.size(), kRecordHeader + dataSize);
    for (std::size_t at = kRecordHeader; at + kFieldHeader <= end;) {
        std::uint16_t size = 0;
        std::memcpy(&size, file.data() + at + 4, sizeof(size));
        const auto data = at + kFieldHeader;
        if (data + size > end) break;
        if (std::memcmp(file.data() + at, "CNAM", 4) == 0) {
            const auto* text = reinterpret_cast<const char*>(file.data() + data);
            return std::string(text, std::find(text, text + size, '\0'));
        }
        at = data + size;
    }
    return std::nullopt;
}

// A child that uses its parent's LOD draws the parent's tiles (TESWorldSpace::GetTerrainManager), and the engine
// hides those over loaded cells only when the child counts as the LOD's world. That is right only on the parent's
// own cell grid. A map offset shifts the parent's LOD, so the child's grid keys would name other parent cells.
constexpr bool SharesParentLodGrid(bool hasParent, bool usesParentLod, float mapOffsetX, float mapOffsetY)
{
    return hasParent && usesParentLod && mapOffsetX == 0.0F && mapOffsetY == 0.0F;
}

// The engine moves LOD back by the current world's map offset to line a parent's LOD up with a child. A world that
// draws its own LOD has it built in place, so there the offset only belongs to the map.
constexpr bool MapOffsetMovesOwnLod(bool hasParent, bool usesParentLod, float mapOffsetX, float mapOffsetY, float mapOffsetZ)
{
    return !(hasParent && usesParentLod) && (mapOffsetX != 0.0F || mapOffsetY != 0.0F || mapOffsetZ != 0.0F);
}
}
