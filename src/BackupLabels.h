#pragma once

#include "core/SettingsBackups.h"
#include "kit/Localization.h"

#include <string>
#include <string_view>

namespace fusionframework::backupspage::labels {
using fusionui::localization::Text;

inline std::string Readable(std::string_view part)
{
    const auto upper = [](char c) { return c >= 'A' && c <= 'Z'; };
    const auto lower = [](char c) { return c >= 'a' && c <= 'z'; };
    if (part.size() > 1 && upper(part[1]) && std::string_view("bifs").find(part[0]) != std::string_view::npos)
        part.remove_prefix(1);
    std::string result;
    for (std::size_t i = 0; i < part.size(); ++i) {
        const char c = part[i];
        if (c == '_' || c == '-') {
            result += ' ';
            continue;
        }
        if (i && upper(c) && (lower(part[i - 1]) ||
            (upper(part[i - 1]) && i + 1 < part.size() && lower(part[i + 1])))) result += ' ';
        result += c;
    }
    return result;
}

inline std::string Lookup(std::string_view name, std::string_view fallback)
{
    const auto key = std::string("$FusionBackup_").append(name);
    auto label = Text(key);
    if (!label.empty() && label != key) return label;
    return Text(Readable(fallback));
}

inline std::string Join(const std::string& group, const std::string& name)
{
    return group.empty() ? name : group + " · " + name;
}

inline std::string Setting(const fusionui::core::backups::StoredSettings& file,
                           const fusionui::core::backups::SettingValue& value)
{
    const auto& p = value.path;
    if (p.empty()) return value.key;
    const auto& section = p.front();
    const auto& key = p.back();
    if (file.mod == "FusionUI" && section == "Windows" && p.size() == 2) {
        const auto colon = key.find(':');
        if (key.starts_with("FUSIONUI_SettingsCollapsed:") || key.starts_with("FUSIONUI_SettingsFavorite:")) {
            const auto group = key.substr(colon + 1);
            return Join(Lookup("FusionUI.Windows." + key.substr(0, colon), key.substr(0, colon)),
                        Lookup("Panel." + group, group));
        }
    }
    if (file.mod == "FusionUI" && section == "Modern" && p.size() == 3)
        return Join(Lookup("Panel." + p[1], p[1]), Lookup("FusionUI.Modern." + key, key));
    if (file.mod == "FusionMap" && p.size() == 3 && (section == "MapView" || section == "MapIcons"))
        return Join(Lookup("World." + p[1], p[1]), Lookup("FusionMap." + section + "." + key, key));
    if (file.mod == "FusionHUD" && file.file.ends_with("/hud_layout.toml")) {
        auto label = Lookup("Style." + section, section);
        if (p.size() == 5 && p[1] == "ext")
            label = Join(Join(label, p[2]), Lookup("Element." + p[2] + "." + p[3], p[3]));
        else if (p.size() == 3)
            label = Join(label, Lookup("Element." + p[1], p[1]));
        else if (p.size() != 2)
            return value.key;
        return Join(label, Lookup("Layout." + key, key));
    }

    const auto token = "$FusionBackup_" + file.mod + "." + value.key;
    auto name = Text(token);
    if (!name.empty() && name != token) return name;
    std::string fallback;
    for (const auto& part : p) fallback = Join(fallback, Text(Readable(part)));
    return fallback.empty() ? value.key : fallback;
}
}
