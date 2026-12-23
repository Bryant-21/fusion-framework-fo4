#include "core/SettingsRegistry.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <tuple>
#include <cstddef>
#include <string_view>
#include <utility>

namespace fusionui::core {
    void SettingsRegistry::Add(FUSIONUI_ClientId id, const FUSIONUI_ClientDesc& desc) {
        if (!id || desc.size < FUSIONUI_CLIENTDESC_MIN_SIZE || desc.kind != FUSIONUI_KIND_MODAL ||
            !(desc.flags & FUSIONUI_FLAG_SETTINGS) || Contains(id)) return;
        const char* label = desc.name;
        if (desc.size >= offsetof(FUSIONUI_ClientDesc, settingsLabel) + sizeof(desc.settingsLabel) &&
            desc.settingsLabel && desc.settingsLabel[0]) label = desc.settingsLabel;
        const char* icon = "\xEF\x80\x93";
        if (desc.size >= offsetof(FUSIONUI_ClientDesc, settingsIcon) + sizeof(desc.settingsIcon) &&
            desc.settingsIcon && desc.settingsIcon[0]) icon = desc.settingsIcon;
        const char* category = "Script Extender";
        if (desc.size >= offsetof(FUSIONUI_ClientDesc, settingsCategory) + sizeof(desc.settingsCategory) &&
            desc.settingsCategory && desc.settingsCategory[0]) category = desc.settingsCategory;
        if (std::string_view(category) == "UI 21") category = "Script Extender";
        if (std::string_view(category) == "B21") category = "Bryant21";  // older mods still send "B21"
        if (desc.name && !IsOwnCategory(category)) {
            const auto section = std::ranges::find_if(sections_, [&](const SettingsSection& s) {
                return std::ranges::any_of(s.panels, [&](const std::string& panel) { return EqualsFolded(panel, desc.name); });
            });
            if (section != sections_.end()) category = section->name.c_str();
        }
        panels_.push_back({id, label ? label : "", icon, category});
    }

    bool SettingsRegistry::Contains(FUSIONUI_ClientId id) const {
        return std::ranges::any_of(panels_, [id](const Panel& panel) { return panel.id == id; });
    }

    const char* SettingsRegistry::Category(FUSIONUI_ClientId id) const {
        for (const auto& panel : panels_) if (panel.id == id) return panel.category.c_str();
        return "Script Extender";
    }

    std::filesystem::path SettingsRegistry::SectionLogo(std::string_view category) const {
        const auto section = std::ranges::find(sections_, category, &SettingsSection::name);
        return section == sections_.end() ? std::filesystem::path{} : section->logo;
    }

    FUSIONUI_ClientId SettingsRegistry::Resolve(FUSIONUI_ClientId id) const {
        if (id) return Contains(id) ? id : 0;
        if (selected_) return selected_;
        if (const auto it = std::ranges::find(panels_, preferred_, &Panel::label); it != panels_.end()) return it->id;
        return First();
    }

    FUSIONUI_ClientId SettingsRegistry::First() const {
        const auto lower = [](std::string text) {
            std::ranges::transform(text, text.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            return text;
        };
        const auto rank = [](const Panel& panel) {
            return panel.category == "BACUP" ? 0 : panel.category == "Fusion" ? 1 : panel.category == "Fusion Setup" ? 2 :
                   panel.category == "Bryant21" ? 3 : panel.category == "Script Extender" ? 4 : 5;
        };
        const auto first = std::ranges::min_element(panels_, [&](const Panel& a, const Panel& b) {
            return std::tuple(rank(a), lower(a.category), lower(a.label)) < std::tuple(rank(b), lower(b.category), lower(b.label));
        });
        return first == panels_.end() ? 0 : first->id;
    }

    const char* SettingsRegistry::Label(FUSIONUI_ClientId id) const {
        for (const auto& panel : panels_) if (panel.id == id) return panel.label.c_str();
        return "";
    }

    void SettingsRegistry::Select(FUSIONUI_ClientId id) {
        if (Contains(id)) selected_ = id;
    }

    std::uint32_t SettingsRegistry::Panels(FUSIONUI_SettingsPanel* panels, std::uint32_t capacity) const {
        if (panels)
            for (std::size_t i = 0; i < std::min<std::size_t>(capacity, panels_.size()); ++i)
                panels[i] = {panels_[i].id, panels_[i].label.c_str(), panels_[i].id == selected_ ? 1u : 0u,
                             panels_[i].icon.c_str()};
        return static_cast<std::uint32_t>(panels_.size());
    }

    namespace {
        bool ContainsFolded(std::string_view text, std::string_view word) {
            return !std::ranges::search(text, word, [](unsigned char a, unsigned char b) { return std::tolower(a) == std::tolower(b); })
                        .empty();
        }

        bool StartsFolded(std::string_view text, std::string_view word) {
            return text.size() >= word.size() && ContainsFolded(text.substr(0, word.size()), word);
        }

        std::vector<std::string_view> Words(std::string_view query) {
            std::vector<std::string_view> words;
            while (!query.empty()) {
                const auto start = query.find_first_not_of(" \t");
                if (start == std::string_view::npos) break;
                query.remove_prefix(start);
                const auto end = std::min(query.find_first_of(" \t"), query.size());
                words.push_back(query.substr(0, end));
                query.remove_prefix(end);
            }
            return words;
        }

        bool Filler(std::string_view word) {
            static constexpr std::array<std::string_view, 18> kWords{"hide", "show", "turn", "off", "on", "disable", "enable", "remove", "change",
                                                                     "set", "how", "to", "the", "my", "in", "of", "a", "option"};
            return std::ranges::any_of(kWords, [&](std::string_view w) { return w.size() == word.size() && ContainsFolded(word, w); });
        }

        void Copy(char (&out)[128], std::string_view text) {
            const auto size = std::min(text.size(), sizeof(out) - 1);
            std::ranges::copy(text.substr(0, size), out);
            out[size] = '\0';
        }
    }

    void SettingsRegistry::SetIndex(FUSIONUI_ClientId id, const FUSIONUI_SettingsEntry* entries, std::uint32_t count) {
        std::erase_if(index_, [id](const Entry& entry) { return entry.id == id; });
        if (!Contains(id) || !entries) return;
        const auto text = [](const char* value) { return std::string(value ? value : ""); };
        for (std::uint32_t i = 0; i < count; ++i)
            if (entries[i].label && entries[i].label[0])
                index_.push_back({id, text(entries[i].label), text(entries[i].section), text(entries[i].help), text(entries[i].page)});
    }

    std::uint32_t SettingsRegistry::Search(std::string_view query, FUSIONUI_SettingsHit* out, std::uint32_t capacity) const {
        auto words = Words(query);
        if (words.empty()) return 0;
        struct Ranked {
            int rank;
            FUSIONUI_ClientId id;
            std::string_view label, section, page;
        };
        std::vector<Ranked> ranked;
        const auto all = [&](std::string_view text) {
            return std::ranges::all_of(words, [&](std::string_view word) { return ContainsFolded(text, word); });
        };
        const auto rank = [&](std::string_view label) {
            return StartsFolded(label, words.front()) ? 1 : ContainsFolded(label, query) ? 2 : all(label) ? 3 : 4;
        };
        const auto find = [&] {
            for (const auto& panel : panels_)
                if (all(panel.label)) ranked.push_back({0, panel.id, panel.label, {}, {}});
            for (const auto& entry : index_)
                if (all(entry.label + ' ' + entry.section + ' ' + entry.help))
                    ranked.push_back({rank(entry.label), entry.id, entry.label, entry.section, entry.page});
        };
        find();
        // "turn off the music" names one thing and five words no setting carries.
        if (ranked.empty() && std::erase_if(words, Filler) && !words.empty()) find();
        std::ranges::stable_sort(ranked, {}, &Ranked::rank);
        const auto count = static_cast<std::uint32_t>(std::min<std::size_t>(capacity, ranked.size()));
        for (std::uint32_t i = 0; out && i < count; ++i) {
            out[i] = {ranked[i].id};
            Copy(out[i].label, ranked[i].label);
            Copy(out[i].section, ranked[i].section);
            Copy(out[i].page, ranked[i].page);
        }
        return count;
    }

    void SettingsRegistry::QueueJump(FUSIONUI_ClientId id, std::string_view page, std::string_view label) {
        jump_ = {id};
        Copy(jump_.page, page);
        Copy(jump_.label, label);
    }

    bool SettingsRegistry::TakeJump(FUSIONUI_ClientId id, FUSIONUI_SettingsHit& out) {
        if (!id || jump_.id != id) return false;
        out = std::exchange(jump_, FUSIONUI_SettingsHit{});
        return true;
    }
}
