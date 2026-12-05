#include "client/SettingsHost.h"
#include "client/SettingsNav.h"
#include "core/StyleFonts.h"
#include "fusionui/Common.h"
#include "fusionui/Settings.h"
#include "fusionui/fo76/Theme.h"
#include "fusionui/Texture.h"
#include "fusionui/modern/SkinWidgets.h"
#include "fusionui/modern/Theme.h"
#include "fusionui/modern/Widgets.h"
#include "kit/Localization.h"

#include <imgui_internal.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <string>
#include <utility>
#include <vector>

namespace fusionui::client {
    namespace {
#include "client/SettingsLogos.inc"

        // Section logos; device-level, so every settings host shares them.
        const Texture* CategoryLogo(ID3D11Device* device, std::string_view category) {
            static std::optional<Texture> fusion, bacup, b21;
            static bool loaded{};
            if (!loaded && device) {
                loaded = true;
                fusion = LoadImageFile(device, std::as_bytes(std::span(kFusionLogoPng)));
                bacup = LoadImageFile(device, std::as_bytes(std::span(kBacupLogoPng)));
                b21 = LoadImageFile(device, std::as_bytes(std::span(kB21LogoPng)));
            }
            if (category == "Fusion" && fusion) return &*fusion;
            if (category == "BACUP" && bacup) return &*bacup;
            if (category == "Bryant21" && b21) return &*b21;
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
            namespace sk = modern::w::skin;
            const auto hits = SearchSettings(settingsSearch);
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {theme::Px(24), theme::Px(20)});
            ImGui::BeginChild("##searchResults", {0, 0}, ImGuiChildFlags_AlwaysUseWindowPadding | ImGuiChildFlags_NavFlattened);
            ImGui::PopStyleVar();
            if (hits.empty()) {
                w::EmptyState(localization::Text("No settings match this search"));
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
                    const auto hitLabel = localization::Text(hit.label);
                    list->AddText(theme::CurrentFonts().body, size, {pos.x + theme::Px(12), y}, sk::Active() ? sk::P().text : theme::Text, hitLabel.c_str());
                    const std::string where = hit.section[0] ? std::string(hit.section) : localization::Text("All settings");
                    const float whereWidth = theme::CurrentFonts().body->CalcTextSizeA(size, FLT_MAX, 0, where.c_str()).x;
                    list->AddText(theme::CurrentFonts().body, size, {pos.x + width - theme::Px(12) - whereWidth, y}, sk::Active() ? sk::P().dim : theme::Muted, where.c_str());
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

    // Drawn after the page, in a child of its own, so it sits above the page's children on the right of its title line.
    void SettingsHost::DrawResetAll() {
        namespace w = modern::w;
        namespace sk = modern::w::skin;
        const auto label = localization::Text("Reset all");
        const bool skinned = sk::Active();
        const ImVec2 pad = ImGui::GetStyle().FramePadding;
        const float width = skinned ? sk::ButtonWidth(label) : ImGui::CalcTextSize(label.c_str()).x + pad.x * 2;
        const float height = skinned ? sk::S(sk::kButtonH) : ImGui::GetFrameHeight();
        const float inset = modern::theme::Px(24);
        ImGui::SetCursorPos({std::max(0.0F, ImGui::GetWindowContentRegionMax().x - width - inset), modern::theme::Px(20)});
        ImGui::BeginChild("##settingsResetAll", {width, height}, ImGuiChildFlags_NavFlattened,
                          ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
        if (w::Danger(label.c_str())) ImGui::OpenPopup("##resetAllConfirm");
        w::Tooltip(localization::Text("Every setting on this page back to its default.").c_str());
        const auto text = localization::Format("Put every {} setting back to its default?", label_);
        if (w::BeginConfirm("##resetAllConfirm", label, text)) {
            if (w::Danger(localization::Text("Reset everything").c_str())) {
                reset_();
                ImGui::CloseCurrentPopup();
            }
            ImGui::SameLine(0, skinned ? sk::S(sk::kButtonGap) : modern::theme::Px(8));
            if (w::Button(localization::Text("Cancel").c_str())) ImGui::CloseCurrentPopup();
            ImGui::EndPopup();
        }
        ImGui::EndChild();
    }

    void SettingsHost::Draw(Client& client, const FrameContext& frame, bool familyControlled) {
        namespace theme = modern::theme;
        namespace w = modern::w;
        namespace sk = modern::w::skin;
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
        // Panels' own text in the family's face at that face's em, as the skin sets its words (1 for FO4, FO76 and Modern).
        const auto family = theme::CurrentAppearance().family;
        ImGui::PushFont(theme::CurrentFonts().body,
                        theme::Px(theme::BodySize) * core::styles::FontEm(family, false) / core::styles::FontEm(theme::Family::Fallout4, false));
        // The game families draw the settings skin (F4FS's menu): FO4 skin 0, FO76 skin 1, Skyrim, Starfield and FO3 / FNV
        // their game's look (sk::Begin). Modern keeps its own chrome.
        const bool skinned = theme::CurrentAppearance().family != theme::Family::Modern;
        if (skinned) {
            sk::Begin(fo76::theme::MenuInk());
            sk::PushStyle();
        }
        ImVec2 size;
        const ImVec2 minSize = skinned ? ImVec2{sk::S(sk::kWindowW), sk::S(sk::kWindowH)} : ImVec2{theme::Px(1500), theme::Px(900)};
        if (w::BeginAppWindow("##fusionuiSettings", {frame.width, frame.height}, fullscreen_, minSize, size)) {
            const auto origin = ImGui::GetWindowPos();
            const auto panes = sk::LayOut(origin.x, origin.y, size.x, size.y, sk::S(1));
            auto* dl = ImGui::GetWindowDrawList();
            if (skinned) {
                sk::SidePane(dl, panes.list);
                sk::Pane(dl, panes.page);
            }
            const auto barTitle = localization::Text("Fusion settings");
            const auto searchHint = localization::Text("Search settings");
            const auto quickTooltip = localization::Text("Settings appearance");
            const auto closeTooltip = localization::Text("Close (Esc / B)");
            const auto bar = w::DrawTopBar({.glyph = skinned ? nullptr : modern::icon::Gear, .title = barTitle.c_str(), .version = title_,
                .search = settingsSearch, .searchSize = sizeof(settingsSearch), .searchHint = searchHint.c_str(),
                .quick = &appearance_,
                .quickRows = [&] {
                    if (const auto* host = localization::Installed()) {
                        w::Heading(localization::Text("Language"));
                        const auto chosen = host->chosen();
                        const auto name = [](const std::string& code) {
                            return code == "auto" ? localization::Text("Follow game language") : localization::NativeName(code);
                        };
                        ImGui::SetNextItemWidth(-1);
                        if (ImGui::BeginCombo("##fusionLanguage", name(chosen).c_str())) {
                            auto options = host->languages();
                            options.insert(options.begin(), "auto");
                            for (const auto& option : options)
                                if (ImGui::Selectable(name(option).c_str(), option == chosen) && option != chosen) host->choose(option);
                            ImGui::EndCombo();
                        }
                    }
                    w::Heading(localization::Text("Mod list"));
                    if (w::Switch(localization::Text("Expand mod settings on open").c_str(), autoExpand)) {
                        theme::SaveWindowFlag("FUSIONUI_Settings", "ExpandModSettings", !autoExpand);
                        autoExpand_ = navigationExpanded_ = !autoExpand;
                    }
                },
                .quickTooltip = quickTooltip.c_str(), .launcherSelf = &client, .launcherId = "fusionuiSettings",
                .fullscreen = &fullscreen_, .closeTooltip = closeTooltip.c_str()});
            if (bar.fullscreenToggled) theme::SaveFullscreen("FUSIONUI_Settings", fullscreen_);
            close = bar.close;
            settingsnav::NoteSearch(bar.searchId);

            const float gap = sk::S(sk::kPaneGap);
            if (skinned) {
                ImGui::SetCursorScreenPos({panes.list.x0 + gap, panes.list.y0 + gap});
                ImGui::BeginChild("##settingsMods", {panes.list.x1 - panes.list.x0 - gap * 2, panes.list.y1 - panes.list.y0 - gap * 2},
                                  ImGuiChildFlags_NavFlattened);
                settingsnav::BeginSidebar();
                ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {0, 0});
            } else {
                const float sidebarWidth = std::min(theme::Px(270), ImGui::GetContentRegionAvail().x * 0.3F);
                ImGui::PushStyleColor(ImGuiCol_ChildBg, theme::Translucent(theme::Sidebar));
                ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {theme::Px(14), theme::Px(20)});
                ImGui::BeginChild("##settingsMods", {sidebarWidth, 0}, ImGuiChildFlags_AlwaysUseWindowPadding | ImGuiChildFlags_NavFlattened);
                settingsnav::BeginSidebar();
                ImGui::PopStyleVar();
            }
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
            std::stable_partition(categories.begin(), categories.end(), [](const auto& category) { return category == "Bryant21"; });
            std::stable_partition(categories.begin(), categories.end(), [](const auto& category) { return category == "Fusion"; });
            std::stable_partition(categories.begin(), categories.end(), [](const auto& category) { return category == "BACUP"; });
            const auto favoriteKey = [](const auto& panel) { return std::string("Favorite:") + (panel.label ? panel.label : ""); };
            const auto isFavorite = [&](const auto& panel) {
                const auto key = favoriteKey(panel);
                const auto found = favorites_.find(key);
                return found != favorites_.end() ? found->second
                                                 : favorites_.emplace(key, theme::SavedWindowFlag("FUSIONUI_Settings", key)).first->second;
            };
            // A mod is a page row. The open mod's caret (left, where a group's sits) folds its own pages under it; the
            // star (right) shows while it is a favourite or the row is hovered.
            const auto drawModernPanel = [&](const auto& panel) {
                ImGui::PushID(static_cast<int>(panel.id));
                const auto panelLabel = localization::Text(panel.label ? panel.label : "");
                const bool favorite = isFavorite(panel);
                const float side = ImGui::GetFrameHeight();
                ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, {0, 0});
                if (ImGui::BeginTable("##row", 2, ImGuiTableFlags_NoSavedSettings)) {
                    ImGui::TableSetupColumn("mod", ImGuiTableColumnFlags_WidthStretch);
                    ImGui::TableSetupColumn("favorite", ImGuiTableColumnFlags_WidthFixed, side + theme::Px(4));
                    ImGui::TableNextColumn();
                    if (w::NavigationItem("##mod", panelLabel.c_str(), panel.icon, panel.selected != 0,
                                          panel.selected ? &navigationExpanded_ : nullptr)) OpenSettings(panel.id);
                    ImGui::TableNextColumn();
                    ImGui::SetCursorPosY(ImGui::GetCursorPosY() + (theme::Px(44) - side) / 2);
                    if (w::Icon("favorite", modern::icon::Star, (favorite ? localization::Text("Remove from favorites") : localization::Text("Add to favorites")).c_str(), favorite))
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
            const auto drawPanel = [&](const auto& panel) {
                if (!skinned) return drawModernPanel(panel);
                ImGui::PushID(static_cast<int>(panel.id));
                const auto panelLabel = localization::Text(panel.label ? panel.label : "");
                const bool favorite = isFavorite(panel);
                const bool selected = panel.selected != 0;
                // The band marks the open page: the mod's own row only while none of its pages shows under it.
                const bool banded = selected && !(navigationExpanded_ && modPages_);
                ImGui::SetNextItemAllowOverlap();
                if (w::NavigationItem("##mod", panelLabel.c_str(), nullptr, banded)) OpenSettings(panel.id);
                const bool rowHovered = ImGui::IsItemHovered();
                const auto mn = ImGui::GetItemRectMin(), mx = ImGui::GetItemRectMax();
                const float h = mx.y - mn.y, cy = (mn.y + mx.y) / 2;
                const ImU32 onRow = banded ? sk::P().inkOnSel : sk::P().text;
                auto* rowList = ImGui::GetWindowDrawList();
                const auto after = ImGui::GetCursorScreenPos();
                if (selected) {
                    ImGui::SetCursorScreenPos(mn);
                    if (ImGui::InvisibleButton("##pages", {sk::S(sk::kNavTextX), h})) navigationExpanded_ = !navigationExpanded_;
                    w::Tooltip((navigationExpanded_ ? localization::Text("Hide pages") : localization::Text("Show pages")).c_str());
                    sk::Caret(rowList, mn.x + sk::S(sk::kNavCaretX), cy, navigationExpanded_, onRow, false);
                }
                ImGui::SetCursorScreenPos({mx.x - h, mn.y});
                if (ImGui::InvisibleButton("##favorite", {h, h})) {
                    favorites_[favoriteKey(panel)] = !favorite;
                    theme::SaveWindowFlag("FUSIONUI_Settings", favoriteKey(panel), !favorite);
                }
                const bool starHovered = ImGui::IsItemHovered();
                w::Tooltip((favorite ? localization::Text("Remove from favorites") : localization::Text("Add to favorites")).c_str());
                if (favorite || rowHovered || starHovered) {
                    auto* font = theme::CurrentFonts().body;
                    const float glyph = sk::Px(sk::kTextSize);
                    const auto extent = font->CalcTextSizeA(glyph, FLT_MAX, 0, modern::icon::Star);
                    const ImU32 ink = banded ? onRow : favorite || starHovered ? sk::P().accent : sk::P().dim;
                    rowList->AddText(font, glyph, {mx.x - h / 2 - extent.x / 2, cy - extent.y / 2}, ink, modern::icon::Star);
                }
                ImGui::SetCursorScreenPos(after);
                if (selected) {
                    const float top = ImGui::GetCursorPosY();
                    if (navigationExpanded_) {
                        ImGui::Indent(sk::S(sk::kSubIndent));
                        client.DrawSettingsNavigation(frame);
                        ImGui::Unindent(sk::S(sk::kSubIndent));
                        modPages_ = ImGui::GetCursorPosY() > top;
                    }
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
            const auto categoryLabel = [](std::string_view value) { return localization::Text(value); };
            const auto drawGroup = [&](const std::string& group, const auto& listed) {
                const auto key = "Collapsed:" + group;
                auto found = collapsed_.find(key);
                if (found == collapsed_.end()) found = collapsed_.emplace(key, theme::SavedWindowFlag("FUSIONUI_Settings", key)).first;
                const bool collapsed = found->second;
                const auto visibleGroup = categoryLabel(group);
                const bool open = skinned ? w::NavGroup(("##" + key).c_str(), visibleGroup, !collapsed)
                                          : w::HeadingToggle(("##" + key).c_str(), visibleGroup, collapsed) == collapsed;
                // B and Left from the page land on the heading while the open mod's row is hidden.
                if (collapsed && std::ranges::any_of(panels, [&](const auto& panel) { return listed(panel) && panel.selected; })) {
                    ImGui::SetItemDefaultFocus();
                    settingsnav::NoteSelected();
                }
                if (open == collapsed) {
                    found->second = !collapsed;
                    theme::SaveWindowFlag("FUSIONUI_Settings", key, !collapsed);
                }
                return collapsed;
            };
            if (std::ranges::any_of(panels, isFavorite)) {
                const bool collapsed = drawGroup(localization::Text("Favorites"), isFavorite);
                for (const auto& panel : panels) if (isFavorite(panel) && (!collapsed || searchFinds(panel))) drawPanel(panel);
                if (!skinned) ImGui::Dummy({0, theme::Px(12)});
            }
            for (const auto& category : categories) {
                const auto listed = [&](const auto& panel) { return category == SettingsCategory(panel.id) && !isFavorite(panel); };
                if (!std::ranges::any_of(panels, listed)) continue;
                const auto* logo = CategoryLogo(frame.d3d, category);
                if (skinned) {
                    const bool collapsed = drawGroup(category, listed);
                    if (logo) {
                        const auto mn = ImGui::GetItemRectMin(), mx = ImGui::GetItemRectMax();
                        const float side = sk::S(18), mid = (mn.y + mx.y) / 2, x1 = mx.x - sk::S(sk::kNavCaretX) + side / 2;
                        ImGui::GetWindowDrawList()->AddImage(logo->Id(), {x1 - side, mid - side / 2}, {x1, mid + side / 2});
                    }
                    for (const auto& panel : panels) if (listed(panel) && (!collapsed || searchFinds(panel))) drawPanel(panel);
                    continue;
                }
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
            if (skinned) {
                ImGui::PopStyleVar();
                ImGui::EndChild();
                ImGui::SetCursorScreenPos({panes.page.x0 + gap, panes.page.y0 + gap});
                ImGui::BeginChild("##settingsBody", {panes.page.x1 - panes.page.x0 - gap * 2, panes.page.y1 - panes.page.y0 - gap * 2},
                                  ImGuiChildFlags_NavFlattened);
            } else {
                ImGui::EndChild();
                ImGui::PopStyleColor();
                const auto sidebarMax = ImGui::GetItemRectMax();
                ImGui::GetWindowDrawList()->AddLine({sidebarMax.x, ImGui::GetItemRectMin().y}, sidebarMax, theme::Border);
                ImGui::SameLine(0, 0);
                ImGui::BeginChild("##settingsBody", {0, 0}, ImGuiChildFlags_NavFlattened);
            }
            settingsnav::BeginBody();
            // The panel draws at least once before the host decides it does not filter.
            if (settingsSearch[0] && panelProbed_ && !panelFilters_) {
                DrawSearchResults(panels);
            } else {
                searchRead = false;
                client.Draw(frame);
                panelFilters_ = searchRead;
                panelProbed_ = true;
                // A page that begins and ends its own skin (F4FS) leaves it ended and with its palette: the host's
                // chrome after the page draws in the host's skin again.
                if (skinned) sk::Begin(fo76::theme::MenuInk());
                if (reset_) DrawResetAll();
            }
            ImGui::EndChild();
            if (skinned) {
                const float hintCy = std::floor((panes.hintY0 + panes.hintY1) / 2);
                const char* key = frame.device == Device::Gamepad ? "B" : "ESC";
                w::KeyHint(dl, std::floor(origin.x + (size.x - w::KeyHintWidth(key, "Close")) / 2), hintCy, key, "Close");
            }
        }
        ImGui::End();
        if (skinned) {
            sk::PopStyle();
            sk::End();
        }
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
