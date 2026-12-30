#pragma once

#include <string>
#include <string_view>

namespace fusionfixes::interfacearchive
{
    inline constexpr std::string_view kArchive = "Fallout4 - Interface.ba2";

    // An INI archive list ("a.ba2, b.ba2") without the interface archive.
    inline std::string WithoutInterface(std::string_view a_list)
    {
        const auto same = [](std::string_view a_name) {
            constexpr auto lower = [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + ('a' - 'A')) : c; };
            if (a_name.size() != kArchive.size()) return false;
            for (std::size_t i = 0; i < a_name.size(); ++i)
                if (lower(a_name[i]) != lower(kArchive[i])) return false;
            return true;
        };
        std::string kept;
        while (!a_list.empty()) {
            const auto comma = a_list.find(',');
            auto name = a_list.substr(0, comma);
            a_list = comma == std::string_view::npos ? std::string_view{} : a_list.substr(comma + 1);
            const auto first = name.find_first_not_of(" \t");
            if (first == std::string_view::npos) continue;
            name = name.substr(first, name.find_last_not_of(" \t") - first + 1);
            if (same(name)) continue;
            if (!kept.empty()) kept += ", ";
            kept += name;
        }
        return kept;
    }
}
