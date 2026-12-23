#include "core/SettingsSections.h"
#include "fusionframework/Config.h"

#include <spdlog/spdlog.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <stdexcept>
#include <system_error>

namespace fusionui::core {
    namespace cfg = fusionframework::config;

    namespace {
        template <std::size_t N>
        bool OneOf(const std::array<std::string_view, N>& names, std::string_view name) {
            return std::ranges::any_of(names, [&](std::string_view other) { return EqualsFolded(other, name); });
        }

        std::string Trim(const std::string& text) {
            constexpr auto kSpace = " \t\r\n";
            const auto first = text.find_first_not_of(kSpace);
            return first == std::string::npos ? std::string{} : text.substr(first, text.find_last_not_of(kSpace) - first + 1);
        }

        SettingsSection Read(const std::filesystem::path& file, std::string_view fileName) {
            static constexpr std::array<std::string_view, 3> kShared{"MCM", "Script Extender", "UI 21"};
            const auto text = cfg::ReadFile(file);
            if (!text) throw std::runtime_error("it could not be read");
            const auto doc = cfg::Document::Parse(*text, fileName);
            SettingsSection section{.name = Trim(doc.GetString("", "name", ""))};
            if (section.name.empty()) throw std::runtime_error("it has no name");
            if (IsOwnCategory(section.name) || OneOf(kShared, section.name))
                throw std::runtime_error("the name \"" + section.name + "\" is reserved");
            const auto logo = doc.GetString("", "logo", "");
            const auto logoName = std::filesystem::path(std::u8string(logo.begin(), logo.end())).filename();
            if (!logoName.empty()) section.logo = file.parent_path() / logoName;
            if (const auto* panels = doc.Find("", "panels"))
                for (const auto& panel : panels->as_array()) section.panels.push_back(panel.as_string());
            return section;
        }
    }

    bool EqualsFolded(std::string_view a, std::string_view b) {
        return std::ranges::equal(a, b, [](unsigned char x, unsigned char y) { return std::tolower(x) == std::tolower(y); });
    }

    bool IsOwnCategory(std::string_view category) {
        static constexpr std::array<std::string_view, 6> kOwn{"Bryant21", "B21", "Fusion", "Fusion Setup", "Framework", "BACUP"};
        return OneOf(kOwn, category);
    }

    std::vector<SettingsSection> ReadSettingsSections(const std::filesystem::path& dir) {
        std::vector<std::filesystem::path> files;
        std::error_code error;
        for (std::filesystem::directory_iterator it(dir, error), end; !error && it != end; it.increment(error))
            if (it->path().extension() == L".toml") files.push_back(it->path());
        std::ranges::sort(files);

        std::vector<SettingsSection> sections;
        for (const auto& file : files) {
            std::string fileName = "?";
            try {
                fileName = cfg::Utf8(file.filename());
                auto section = Read(file, fileName);
                const auto same = std::ranges::find(sections, section.name, &SettingsSection::name);
                if (same == sections.end()) {
                    sections.push_back(std::move(section));
                    continue;
                }
                if (same->logo.empty()) same->logo = std::move(section.logo);
                same->panels.append_range(std::move(section.panels));
            } catch (const std::exception& e) {
                spdlog::warn("FusionUI: settings section file {} skipped: {}", fileName, e.what());
            }
        }
        return sections;
    }
}
