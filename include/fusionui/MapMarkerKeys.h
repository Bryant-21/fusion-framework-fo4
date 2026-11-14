#pragma once
// Which traced marker set (ui/assets/icons/map/markers) a location icon draws from, shared by the map and the compass.
// Map/compass symbols are FO4 types, "fo4_<Type>"; a worldspace converted from another game draws that game's
// own art for the type when the set has it.
#include <algorithm>
#include <cctype>
#include <string>
#include <string_view>

namespace fusionui::map_markers {
    // Icon prefix for a worldspace defined in `plugin` (its WRLD's original file, e.g. TESForm::GetFile(0)).
    // The converters write each source game into its own plugin; FNV.esm and FO3.esm share one set.
    inline std::string_view PrefixForPlugin(std::string_view plugin) {
        const auto is = [plugin](std::string_view name) {
            return plugin.size() == name.size() && std::equal(plugin.begin(), plugin.end(), name.begin(), [](char a, char b) {
                return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b));
            });
        };
        if (is("SeventySix.esm")) return "fo76_";
        if (is("Skyrim.esm")) return "skyrim_";
        if (is("FNV.esm") || is("FO3.esm")) return "fnv_";
        if (is("Starfield.esm")) return "sf_";
        return "fo4_";
    }

    // The key to draw for `symbol`: the `prefix` set's icon for the same type when `hasArt(key)` (e.g.
    // fusionui::icons::HasArt), else `symbol` itself, so a type the set lacks keeps its FO4 icon.
    template <class HasArt>
    std::string IconKey(std::string_view prefix, std::string_view symbol, HasArt&& hasArt) {
        if (!symbol.starts_with("fo4_") || prefix == "fo4_") return std::string(symbol);
        auto key = std::string(prefix) + std::string(symbol.substr(4));
        return hasArt(std::string_view(key)) ? key : std::string(symbol);
    }

    // The drawn art (a key from IconKey) ends in a tip, not centred: the tip belongs on the marker position.
    // Starfield's are all pins whose dot is the location.
    inline bool HasStemTip(std::string_view key) {
        if (key.starts_with("sf_")) return !key.ends_with(".outline");
        for (const std::string_view prefix : {"fo4_", "fo76_", "skyrim_"}) {
            if (!key.starts_with(prefix)) continue;
            const auto type = key.substr(prefix.size());
            return type == "Quest" || type == "QuestDoor" || type == "QuestMultiple" || type == "PlayerSet";
        }
        return false;
    }
}
