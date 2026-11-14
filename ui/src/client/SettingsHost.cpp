#include "client/SettingsHost.h"
#include "client/SettingsNav.h"
#include "fusionui/Common.h"
#include "fusionui/Settings.h"
#include "fusionui/Texture.h"
#include "fusionui/modern/Theme.h"
#include "fusionui/modern/Widgets.h"

#include <imgui_internal.h>

#include <algorithm>
#include <cctype>
#include <string>
#include <utility>
#include <vector>

namespace fusionui::client {
    namespace {
#include "client/SettingsLogos.inc"

        // Section logos; device-level, so every settings host shares them.
        const Texture* CategoryLogo(ID3D11Device* device, std::string_view category) {
            static std::optional<Texture> fusion, bacup;
            static bool loaded{};
            if (!loaded && device) {
                loaded = true;
                fusion = LoadImageFile(device, std::as_bytes(std::span(kFusionLogoPng)));
                bacup = LoadImageFile(device, std::as_bytes(std::span(kBacupLogoPng)));
            }
            if (category == "Fusion" && fusion) return &*fusion;
            if (category == "BACUP" && bacup) return &*bacup;
            return nullptr;
        }
    }

    namespace {
        // The header's search box. One buffer for every panel (the host DLL draws them all), so the query survives
        // switching mods. A panel that reads it (SettingsSearch / SettingsMatches) filters its own rows; for one that
        // does not, the host lists the matches from every mod's settings index instead.
        char settingsSearch[128]{};
        bool searchRead{};

        bool ContainsFolded(std::string_view text, std::string_view query) {
            return !std::ranges::search(text, query, [](unsigned char a, unsigned char b) { return std::tolower(a) == std::tolower(b); })
                        .empty();
        }

        // Results grouped by mod, mods in the order of their best hit.
        void DrawSearchResults(const std::vector<FUSIONUI_SettingsPanel>& panels) {
            namespace theme = modern::theme;
            namespace w = modern::w;
            const auto hits = SearchSettings(settingsSearch);
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {theme::Px(24), theme::Px(20)});
            ImGui::BeginChild("##searchResults", {0, 0}, ImGuiChildFlags_AlwaysUseWindowPadding | ImGuiChildFlags_NavFlattened);
            ImGui::PopStyleVar();
            if (hits.empty()) {
                w::EmptyState("No settings match this search");
                ImGui::EndChild();
                return;
            }
            std::vector<FUSIONUI_ClientId> mods;
            for (const auto& hit : hits)
                if (std::ranges::find(mods, hit.id) == mods.end()) mods.push_back(hit.id);
            const float width = ImGui::GetContentRegionAvail().x, height = theme::Px(40);
            for (const auto id : mods) {
                const auto panel = std::ranges::find(panels, id, &FUSIONUI_SettingsPanel::id);
                w::Heading(panel != panels.end() && panel->label ? panel->label : "");
                for (const auto& hit : hits) {
                    if (hit.id != id) continue;
                    ImGui::PushID(&hit);
                    const auto pos = ImGui::GetCursorScreenPos();
                    if (ImGui::Selectable("##hit", false, ImGuiSelectableFlags_None, {width, height})) {
                        const bool wholePanel = !hit.page[0] && !hit.section[0];
                        settingsSearch[0] = '\0';
                        if (wholePanel) OpenSettings(hit.id);
                        else JumpToSetting(hit.id, hit.page, hit.label);
                    }
                    auto* list = ImGui::GetWindowDrawList();
                    const float size = theme::Px(theme::BodySize), y = pos.y + (height - size) / 2;
                    list->AddText(theme::CurrentFonts().body, size, {pos.x + theme::Px(12), y}, theme::Text, hit.label);
                    const char* where = hit.section[0] ? hit.section : "All settings";
                    const float whereWidth = theme::CurrentFonts().body->CalcTextSizeA(size, FLT_MAX, 0, where).x;
                    list->AddText(theme::CurrentFonts().body, size, {pos.x + width - theme::Px(12) - whereWidth, y}, theme::Muted, where);
                    ImGui::PopID();
                }
                ImGui::Dummy({0, theme::Px(16)});
            }
            ImGui::EndChild();
        }
    }

    std::string SettingsHost::Title(const char* label, const char* version) {
        if (!version || !version[0]) return {};
        std::string title = label && label[0] ? std::string(label) + "  " : std::string();
        if (version[0] >= '0' && version[0] <= '9') title += 'v';
        return title + version;
    }

    void SettingsHost::Draw(Client& client, const FrameContext& frame, bool familyControlled) {
        namespace theme = modern::theme;
        namespace w = modern::w;
        appearance_.familyControlled = familyControlled;
        theme::Apply(common::UiScale());
        if (!std::exchange(navigationRestored_, true)) {
            fullscreen_ = theme::SavedFullscreen("FUSIONUI_Settings");
            autoExpand_ = theme::SavedWindowFlag("FUSIONUI_Settings", "ExpandModSettings", true);
            navigationExpanded_ = autoExpand_;
        }
        const bool autoExpand = autoExpand_;
        const auto popupOpen = [] {
            return ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel);
        };
        // ImGui can dismiss a popup in NewFrame before the host sees its cancelling key.
        const bool backBlocked = ImGui::GetIO().WantTextInput || popupWasOpen_ || popupOpen();
        bool close{};
        const bool armed = closeArmed_;
        if (!ImGui::IsKeyDown(ImGuiKey_Escape) && !ImGui::IsKeyDown(ImGuiKey_GamepadFaceRight)) closeArmed_ = true;
        ImGui::PushFont(theme::CurrentFonts().body, theme::Px(theme::BodySize));
        ImVec2 size;
        if (w::BeginAppWindow("##fusionuiSettings", {frame.width, frame.height}, fullscreen_, {theme::Px(1500), theme::Px(900)}, size)) {
            const auto bar = w::DrawTopBar({.glyph = modern::icon::Gear, .title = "Fusion settings", .version = title_,
                .search = settingsSearch, .searchSize = sizeof(settingsSearch), .searchHint = "Search settings",
                .quick = &appearance_,
                .quickRows = [&] {
                    w::Heading("Mod list");
                    if (w::Switch("Expand mod settings on open", autoExpand)) {
                        theme::SaveWindowFlag("FUSIONUI_Settings", "ExpandModSettings", !autoExpand);
                        autoExpand_ = navigationExpanded_ = !autoExpand;
                    }
                },
                .quickTooltip = "Settings appearance", .launcherSelf = &client, .launcherId = "fusionuiSettings",
                .fullscreen = &fullscreen_, .closeTooltip = "Close (Esc / B)"});
            if (bar.fullscreenToggled) theme::SaveFullscreen("FUSIONUI_Settings", fullscreen_);
            close = bar.close;
            settingsnav::NoteSearch(bar.searchId);

            const float sidebarWidth = std::min(theme::Px(270), ImGui::GetContentRegionAvail().x * 0.3F);
            ImGui::PushStyleColor(ImGuiCol_ChildBg, theme::Translucent(theme::Sidebar));
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {theme::Px(14), theme::Px(20)});
            ImGui::BeginChild("##settingsMods", {sidebarWidth, 0}, ImGuiChildFlags_AlwaysUseWindowPadding | ImGuiChildFlags_NavFlattened);
            settingsnav::BeginSidebar();
            ImGui::PopStyleVar();
            auto panels = SettingsPanels();
            const auto lower = [](std::string text) {
                std::ranges::transform(text, text.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
                return text;
            };
            std::ranges::stable_sort(panels, {}, [&](const auto& panel) { return lower(panel.label ? panel.label : ""); });
            std::vector<std::string> categories;
            for (const auto& panel : panels) {
                const std::string category = SettingsCategory(panel.id);
                if (std::ranges::find(categories, category) == categories.end()) categories.push_back(category);
            }
            std::ranges::stable_sort(categories, {}, lower);
            std::stable_partition(categories.begin(), categories.end(), [](const auto& category) { return category == "Script Extender"; });
            std::stable_partition(categories.begin(), categories.end(), [](const auto& category) { return category == "Fusion"; });
            std::stable_partition(categories.begin(), categories.end(), [](const auto& category) { return category == "BACUP"; });
            const auto favoriteKey = [](const auto& panel) { return std::string("Favorite:") + (panel.label ? panel.label : ""); };
            const auto isFavorite = [&](const auto& panel) {
                const auto key = favoriteKey(panel);
                const auto found = favorites_.find(key);
                return found != favorites_.end() ? found->second
                                                 : favorites_.emplace(key, theme::SavedWindowFlag("FUSIONUI_Settings", key)).first->second;
            };
            const auto drawPanel = [&](const auto& panel) {
                ImGui::PushID(static_cast<int>(panel.id));
                const bool favorite = isFavorite(panel);
                const float side = ImGui::GetFrameHeight();
                ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, {0, 0});
                if (ImGui::BeginTable("##row", 2, ImGuiTableFlags_NoSavedSettings)) {
                    ImGui::TableSetupColumn("mod", ImGuiTableColumnFlags_WidthStretch);
                    ImGui::TableSetupColumn("favorite", ImGuiTableColumnFlags_WidthFixed, side + theme::Px(4));
                    ImGui::TableNextColumn();
                    if (w::NavigationItem("##mod", panel.label, panel.icon, panel.selected != 0,
                                          panel.selected ? &navigationExpanded_ : nullptr)) OpenSettings(panel.id);
                    ImGui::TableNextColumn();
                    ImGui::SetCursorPosY(ImGui::GetCursorPosY() + (theme::Px(44) - side) / 2);
                    if (w::Icon("favorite", modern::icon::Star, favorite ? "Remove from favorites" : "Add to favorites", favorite))
                    {
                        favorites_[favoriteKey(panel)] = !favorite;
                        theme::SaveWindowFlag("FUSIONUI_Settings", favoriteKey(panel), !favorite);
                    }
                    ImGui::EndTable();
                }
                ImGui::PopStyleVar();
                if (panel.selected && navigationExpanded_) {
                    ImGui::Indent(theme::Px(14));
                    client.DrawSettingsNavigation(frame);
                    ImGui::Unindent(theme::Px(14));
                }
                ImGui::PopID();
            };
            // A collapsed group still lists the mods the header search finds.
            std::vector<FUSIONUI_ClientId> searchHits;
            if (settingsSearch[0])
                for (const auto& hit : SearchSettings(settingsSearch)) searchHits.push_back(hit.id);
            const auto searchFinds = [&](const auto& panel) {
                return settingsSearch[0] && (std::ranges::find(searchHits, panel.id) != searchHits.end() ||
                                                ContainsFolded(panel.label ? panel.label : "", settingsSearch));
            };
            const auto drawGroup = [&](const std::string& group, const auto& listed) {
                const auto key = "Collapsed:" + group;
                auto found = collapsed_.find(key);
                if (found == collapsed_.end()) found = collapsed_.emplace(key, theme::SavedWindowFlag("FUSIONUI_Settings", key)).first;
                const bool collapsed = found->second;
                const bool toggled = w::HeadingToggle(("##" + key).c_str(), group, collapsed);
                // B and Left from the page land on the heading while the open mod's row is hidden.
                if (collapsed && std::ranges::any_of(panels, [&](const auto& panel) { return listed(panel) && panel.selected; })) {
                    ImGui::SetItemDefaultFocus();
                    settingsnav::NoteSelected();
                }
                if (toggled) {
                    found->second = !collapsed;
                    theme::SaveWindowFlag("FUSIONUI_Settings", key, !collapsed);
                }
                return collapsed;
            };
            if (std::ranges::any_of(panels, isFavorite)) {
                const bool collapsed = drawGroup("Favorites", isFavorite);
                for (const auto& panel : panels) if (isFavorite(panel) && (!collapsed || searchFinds(panel))) drawPanel(panel);
                ImGui::Dummy({0, theme::Px(12)});
            }
            for (const auto& category : categories) {
                const auto listed = [&](const auto& panel) { return category == SettingsCategory(panel.id) && !isFavorite(panel); };
                if (!std::ranges::any_of(panels, listed)) continue;
                const auto* logo = CategoryLogo(frame.d3d, category);
                const float logoSide = theme::Px(22), logoGap = theme::Px(8);
                const float left = ImGui::GetCursorScreenPos().x;
                if (logo) ImGui::Indent(logoSide + logoGap);
                const bool collapsed = drawGroup(category, listed);
                if (logo) {
                    ImGui::Unindent(logoSide + logoGap);
                    const float mid = (ImGui::GetItemRectMin().y + ImGui::GetItemRectMax().y) / 2;
                    ImGui::GetWindowDrawList()->AddImage(logo->Id(), {left, mid - logoSide / 2}, {left + logoSide, mid + logoSide / 2});
                }
                for (const auto& panel : panels) if (listed(panel) && (!collapsed || searchFinds(panel))) drawPanel(panel);
                ImGui::Dummy({0, theme::Px(12)});
            }
            ImGui::EndChild();
            ImGui::PopStyleColor();
            const auto sidebarMax = ImGui::GetItemRectMax();
            ImGui::GetWindowDrawList()->AddLine({sidebarMax.x, ImGui::GetItemRectMin().y}, sidebarMax, theme::Border);
            ImGui::SameLine(0, 0);
            ImGui::BeginChild("##settingsBody", {0, 0}, ImGuiChildFlags_NavFlattened);
            settingsnav::BeginBody();
            // The panel draws at least once before the host decides it does not filter.
            if (settingsSearch[0] && panelProbed_ && !panelFilters_) {
                DrawSearchResults(panels);
            } else {
                searchRead = false;
                client.Draw(frame);
                panelFilters_ = searchRead;
                panelProbed_ = true;
            }
            ImGui::EndChild();
        }
        ImGui::End();
        const auto back = [](ImGuiKey key) {
            return ImGui::TestKeyOwner(key, ImGuiKeyOwner_NoOwner) && ImGui::IsKeyPressed(key, false);
        };
        const bool backAllowed = armed && !backBlocked && !popupOpen() && !ImGui::GetIO().WantTextInput;
        // B that ImGui just used to stop editing a slider or field must not also close the window.
        const bool padBack = backAllowed && !activeWasSet_ && back(ImGuiKey_GamepadFaceRight);
        if (!settingsnav::Route(padBack) && backAllowed && (back(ImGuiKey_Escape) || padBack)) close = true;
        popupWasOpen_ = popupOpen();
        activeWasSet_ = ImGui::GetActiveID() != 0;
        ImGui::PopFont();
        if (close) fusionui::Close(client);
    }
}

namespace fusionui {
    std::string_view SettingsSearch() {
        client::searchRead = true;
        return client::settingsSearch;
    }

    bool SettingsMatches(std::string_view label, std::string_view help) {
        const std::string_view query = SettingsSearch();
        return query.empty() || client::ContainsFolded(label, query) || client::ContainsFolded(help, query);
    }
}
