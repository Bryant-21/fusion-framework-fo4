#include "client/SettingsHost.h"
#include "client/SettingsClients.h"
#include "client/SettingsHelp.h"
#include "client/SettingsNav.h"
#include "core/StyleFonts.h"
#include "fusionframework/Config.h"
#include "fusionui/Common.h"
#include "fusionui/Settings.h"
#include "fusionui/fo76/Theme.h"
#include "fusionui/Texture.h"
#include "fusionui/modern/SkinWidgets.h"
#include "fusionui/modern/Theme.h"
#include "fusionui/modern/Widgets.h"
#include "kit/Localization.h"

#include <imgui_internal.h>
#include <spdlog/spdlog.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <exception>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace fusionui::client {
    namespace {
#include "client/SettingsLogos.inc"

        std::optional<Texture> fusion, bacup, b21;
        bool loaded{};
        std::map<std::string, std::optional<Texture>> sectionLogos;

        const Texture* CategoryLogo(ID3D11Device* device, const std::string& category) {
            if (!loaded && device) {
                loaded = true;
                fusion = LoadImageFile(device, std::as_bytes(std::span(kFusionLogoPng)));
                bacup = LoadImageFile(device, std::as_bytes(std::span(kBacupLogoPng)));
                b21 = LoadImageFile(device, std::as_bytes(std::span(kB21LogoPng)));
            }
            if ((category == "Fusion" || category == "Fusion Setup") && fusion) return &*fusion;
            if (category == "BACUP" && bacup) return &*bacup;
            if (category == "Bryant21" && b21) return &*b21;
            if (!device) return nullptr;
            const auto [found, unread] = sectionLogos.try_emplace(category);
            auto& logo = found->second;
            if (const auto file = unread ? SettingsSectionLogo(category) : std::filesystem::path{}; !file.empty()) {
                logo = LoadImageFile(device, file);
                if (!logo) spdlog::warn("FusionUI: settings section '{}' has no logo: {} is missing or not an image", category,
                                        fusionframework::config::Utf8(file.filename()));
            }
            return logo ? &*logo : nullptr;
        }
    }

    void SettingsHost::ReleaseDeviceObjects() {
        for (auto* logo : {&fusion, &bacup, &b21}) {
            if (*logo) (*logo)->Release();
            logo->reset();
        }
        for (auto& [category, logo] : sectionLogos)
            if (logo) logo->Release();
        sectionLogos.clear();
        loaded = false;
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

        // One settings host per mod draws the same sidebar, so what it shows of the mods that are not open is shared.
        std::map<FUSIONUI_ClientId, bool> hasPages;
        std::set<FUSIONUI_ClientId> peeked;

        // A setting found on a page the host read itself (ReadNextPage), or that leaves the scrolling to the host.
        constexpr char kHostScrolls = '@';

        bool HostReads(const FUSIONUI_SettingsPanel& panel) {
            const std::string_view category = SettingsCategory(panel.id);
            const bool ours = category == "Fusion" || category == "Fusion Setup" || category == "Bryant21" || category == "BACUP" ||
                              (panel.label && std::string_view(panel.label) == "Fusion Papyrus");
            const auto pages = hasPages.find(panel.id);
            return ours && !(pages != hasPages.end() && pages->second);
        }

        // A mod that does not list its settings gets its page drawn once, unseen and out of reach of any input, and the
        // widgets on it say what it holds. One page a frame, so opening the window never stalls.
        void ReadNextPage(const std::vector<FUSIONUI_SettingsPanel>& panels, const FrameContext& frame) {
            static std::set<FUSIONUI_ClientId> read, listed;
            static std::string language;
            const auto* host = localization::Installed();
            if (const auto now = host ? host->chosen() : std::string{}; now != language) {
                language = now;
                read.clear();
            }
            for (const auto& panel : panels) {
                if (!HostReads(panel) || read.contains(panel.id)) continue;
                read.insert(panel.id);
                auto* client = SettingsClient(panel.id);
                if (!client || (HasSettingsIndex(panel.id) && !listed.contains(panel.id))) continue;
                const bool firstRead = listed.insert(panel.id).second;
                const bool searched = searchRead;
                ImGuiErrorRecoveryState stack;
                ImGui::ErrorRecoveryStoreState(&stack);
                ImGui::SetNextWindowPos({0, 0});
                ImGui::SetNextWindowSize({frame.width, 8000});
                ImGui::Begin("##settingsReader", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoSavedSettings |
                             ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoBackground);
                // Hidden after Begin: the page draws in full and nothing of it reaches the screen.
                ImGui::GetCurrentWindow()->Hidden = true;
                ImGui::PushID(static_cast<int>(panel.id));
                ImGui::BeginDisabled();
                settingshelp::BeginIndex();
                try {
                    client->Draw(frame);
                } catch (const std::exception&) {
                    ImGui::ErrorRecoveryTryToRecoverState(&stack);
                    settingshelp::EndIndex();
                    searchRead = searched;
                    return;
                }
                std::vector<SettingsEntry> entries;
                for (auto& row : settingshelp::EndIndex())
                    entries.push_back({std::move(row.label), std::move(row.section), std::move(row.help), std::string(1, kHostScrolls)});
                ImGui::EndDisabled();
                ImGui::PopID();
                ImGui::End();
                searchRead = searched;
                // A page that listed its settings itself while it drew knows more than this one read of it.
                if (firstRead && HasSettingsIndex(panel.id)) listed.erase(panel.id);
                else SetSettingsIndex(*client, entries);
                return;
            }
        }

        std::string PanelLabel(const FUSIONUI_SettingsPanel& panel) { return localization::Text(panel.label ? panel.label : ""); }

        std::string VersionTitle(const std::string& label, const std::string& version) {
            if (version.empty()) return {};
            const bool number = version[0] >= '0' && version[0] <= '9';
            return (label.empty() ? "" : localization::Text(label) + "  ") + (number ? "v" : "") + version;
        }

        // `open`: the mod on screen, which shows its own matches; 0 lists every mod's.
        void DrawSearchResults(const std::vector<FUSIONUI_SettingsPanel>& panels, FUSIONUI_ClientId open = 0) {
            namespace theme = modern::theme;
            namespace w = modern::w;
            namespace sk = modern::w::skin;
            auto hits = SearchSettings(settingsSearch);
            std::erase_if(hits, [&](const auto& hit) { return open && hit.id == open; });
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {theme::Px(24), theme::Px(open ? 8 : 20)});
            ImGui::BeginChild("##searchResults", {0, 0}, ImGuiChildFlags_AlwaysUseWindowPadding | ImGuiChildFlags_NavFlattened);
            ImGui::PopStyleVar();
            if (hits.empty()) {
                w::EmptyState(localization::Text("No settings match this search"));
                ImGui::EndChild();
                return;
            }
            if (open) w::Title(localization::Text("In other mods"));
            std::vector<FUSIONUI_ClientId> mods;
            for (const auto& hit : hits)
                if (std::ranges::find(mods, hit.id) == mods.end()) mods.push_back(hit.id);
            const float width = ImGui::GetContentRegionAvail().x, height = theme::Px(40);
            for (const auto id : mods) {
                const auto panel = std::ranges::find(panels, id, &FUSIONUI_SettingsPanel::id);
                w::Heading(panel != panels.end() ? PanelLabel(*panel) : "");
                for (const auto& hit : hits) {
                    if (hit.id != id) continue;
                    ImGui::PushID(&hit);
                    const auto pos = ImGui::GetCursorScreenPos();
                    if (ImGui::Selectable("##hit", false, ImGuiSelectableFlags_None, {width, height})) {
                        const bool wholePanel = !hit.page[0] && !hit.section[0];
                        settingsSearch[0] = '\0';
                        if (wholePanel) OpenSettings(hit.id);
                        else JumpToSetting(hit.id, hit.page, hit.label);
                        if (hit.page[0] == kHostScrolls) settingshelp::SetTarget(hit.label);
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

    void SettingsHost::DrawResetAll() {
        namespace w = modern::w;
        namespace sk = modern::w::skin;
        // It belongs to the page's header: once the page scrolls, it would cover the settings under it.
        const auto& pages = ImGui::GetCurrentWindow()->DC.ChildWindows;
        if (std::any_of(pages.begin(), pages.end(), [](const ImGuiWindow* page) { return page->Scroll.y > 0; })) return;
        const auto label = localization::Text("Reset all");
        const bool skinned = sk::Active();
        const ImVec2 pad = ImGui::GetStyle().FramePadding;
        const float width = skinned ? sk::ButtonWidth(label) : ImGui::CalcTextSize(label.c_str()).x + pad.x * 2;
        const float height = skinned ? sk::S(sk::kButtonH) : ImGui::GetFrameHeight();
        // A page that can scroll has its scrollbar in the corner.
        const bool bar = std::any_of(pages.begin(), pages.end(), [](const ImGuiWindow* page) { return page->ScrollbarY; });
        const float inset = modern::theme::Px(24) + (bar ? ImGui::GetStyle().ScrollbarSize + w::Gaps().row : 0.0F);
        ImGui::SetCursorPos({std::max(0.0F, ImGui::GetWindowContentRegionMax().x - width - inset), modern::theme::Px(20)});
        ImGui::BeginChild("##settingsResetAll", {width, height}, ImGuiChildFlags_NavFlattened,
                          ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
        if (w::Danger(label.c_str())) ImGui::OpenPopup("##resetAllConfirm");
        w::Tooltip(localization::Text("Every setting on this page back to its default.").c_str());
        const auto text = localization::Format("Put every {} setting back to its default?", localization::Text(label_));
        if (w::BeginConfirm("##resetAllConfirm", label, text)) {
            if (w::Danger(localization::Text("Reset everything").c_str())) {
                reset_();
                ImGui::CloseCurrentPopup();
            }
            ImGui::SameLine(0, w::Gaps().button);
            if (w::Button(localization::Text("Cancel").c_str())) ImGui::CloseCurrentPopup();
            ImGui::EndPopup();
        }
        ImGui::EndChild();
    }

    void SettingsHost::DrawPages(Client& client, const FrameContext& frame, float indent) {
        // Only drawing the links tells whether there are any, so a collapsed mod draws them unseen once.
        const bool unseen = !navigationExpanded_;
        if (unseen && modPages_) return;
        const float top = ImGui::GetCursorPosY();
        if (unseen) ImGui::PushClipRect({0, 0}, {0, 0}, true);
        ImGui::Indent(indent);
        client.DrawSettingsNavigation(frame);
        ImGui::Unindent(indent);
        modPages_ = ImGui::GetCursorPosY() > top;
        if (unseen) {
            ImGui::PopClipRect();
            ImGui::SetCursorPosY(top);
        }
    }

    bool SettingsHost::OtherHasPages(FUSIONUI_ClientId id, const FrameContext& frame) {
        const auto [found, unknown] = hasPages.try_emplace(id);
        auto* client = unknown ? SettingsClient(id) : nullptr;
        if (!client) return found->second;
        const auto at = ImGui::GetCursorPos();
        const auto* window = ImGui::GetCurrentWindow();
        const auto bounds = window->DC.CursorMaxPos, ideal = window->DC.IdealMaxPos;
        settingsnav::BeginOtherMod();
        ImGui::PushClipRect({0, 0}, {0, 0}, true);
        ImGui::BeginDisabled();
        client->DrawSettingsNavigation(frame);
        ImGui::EndDisabled();
        ImGui::PopClipRect();
        settingsnav::EndOtherMod();
        found->second = ImGui::GetCursorPosY() > at.y;
        ImGui::SetCursorPos(at);
        auto& dc = ImGui::GetCurrentWindow()->DC;
        dc.CursorMaxPos = bounds;
        dc.IdealMaxPos = ideal;
        return found->second;
    }

    void SettingsHost::DrawOtherPages(FUSIONUI_ClientId id, const FrameContext& frame, float indent) {
        auto* client = SettingsClient(id);
        if (!client) return;
        settingsnav::BeginOtherMod();
        ImGui::Indent(indent);
        client->DrawSettingsNavigation(frame);
        ImGui::Unindent(indent);
        if (settingsnav::EndOtherMod()) OpenSettings(id);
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
        // Panels' own text in the family's face at that face's em, as the skin sets its words (1 for FO4, the fo76 style and Modern).
        const auto family = theme::CurrentAppearance().family;
        ImGui::PushFont(theme::CurrentFonts().body,
                        theme::Px(theme::BodySize) * core::styles::FontEm(family, false) / core::styles::FontEm(theme::Family::Fallout4, false));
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
            const auto bar = w::DrawTopBar({.glyph = skinned ? nullptr : modern::icon::Gear, .title = barTitle.c_str(), .version = VersionTitle(label_, version_),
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
                            static std::vector<std::pair<std::string, std::string>> options;
                            if (ImGui::IsWindowAppearing()) {
                                auto codes = host->languages();
                                codes.insert(codes.begin(), "auto");
                                options.clear();
                                for (const auto& code : codes) options.emplace_back(code, name(code));
                            }
                            for (const auto& [code, label] : options)
                                if (ImGui::Selectable(label.c_str(), code == chosen) && code != chosen) host->choose(code);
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
                const float sidebarWidth = std::min(theme::Px(w::kNavigationWidth), ImGui::GetContentRegionAvail().x * 0.3F);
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
            std::ranges::stable_sort(panels, {}, [&](const auto& panel) { return lower(PanelLabel(panel)); });
            std::vector<std::string> categories;
            for (const auto& panel : panels) {
                const std::string category = SettingsCategory(panel.id);
                if (std::ranges::find(categories, category) == categories.end()) categories.push_back(category);
            }
            std::ranges::stable_sort(categories, {}, [&](const auto& category) { return lower(localization::Text(category)); });
            std::stable_partition(categories.begin(), categories.end(), [](const auto& category) { return category == "Script Extender"; });
            std::stable_partition(categories.begin(), categories.end(), [](const auto& category) { return category == "Bryant21"; });
            std::stable_partition(categories.begin(), categories.end(), [](const auto& category) { return category == "Fusion Setup"; });
            std::stable_partition(categories.begin(), categories.end(), [](const auto& category) { return category == "Fusion"; });
            std::stable_partition(categories.begin(), categories.end(), [](const auto& category) { return category == "BACUP"; });
            const auto favoriteKey = [](const auto& panel) { return std::string("Favorite:") + (panel.label ? panel.label : ""); };
            const auto isFavorite = [&](const auto& panel) {
                const auto key = favoriteKey(panel);
                const auto found = favorites_.find(key);
                return found != favorites_.end() ? found->second
                                                 : favorites_.emplace(key, theme::SavedWindowFlag("FUSIONUI_Settings", key)).first->second;
            };
            const auto togglePeek = [](FUSIONUI_ClientId id) {
                if (!peeked.erase(id)) peeked.insert(id);
            };
            const auto drawModernPanel = [&](const auto& panel) {
                ImGui::PushID(static_cast<int>(panel.id));
                if (panel.selected && peeked.erase(panel.id)) navigationExpanded_ = true;
                const bool otherPages = !panel.selected && OtherHasPages(panel.id, frame);
                bool peek = otherPages && peeked.contains(panel.id);
                const auto panelLabel = PanelLabel(panel);
                const bool favorite = isFavorite(panel);
                const float side = ImGui::GetFrameHeight();
                ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, {0, 0});
                if (ImGui::BeginTable("##row", 2, ImGuiTableFlags_NoSavedSettings)) {
                    ImGui::TableSetupColumn("mod", ImGuiTableColumnFlags_WidthStretch);
                    ImGui::TableSetupColumn("favorite", ImGuiTableColumnFlags_WidthFixed, side + theme::Px(4));
                    ImGui::TableNextColumn();
                    const float top = ImGui::GetCursorPosY();
                    if (w::NavigationItem("##mod", panelLabel.c_str(), panel.icon, panel.selected != 0,
                                          panel.selected && modPages_.value_or(false) ? &navigationExpanded_ : otherPages ? &peek : nullptr)) OpenSettings(panel.id);
                    if (peek != (otherPages && peeked.contains(panel.id))) togglePeek(panel.id);
                    const float height = ImGui::GetCursorPosY() - top - ImGui::GetStyle().ItemSpacing.y;
                    ImGui::TableNextColumn();
                    ImGui::SetCursorPosY(ImGui::GetCursorPosY() + (height - side) / 2);
                    if (w::Icon("favorite", modern::icon::Star, (favorite ? localization::Text("Remove from favorites") : localization::Text("Add to favorites")).c_str(), favorite))
                    {
                        favorites_[favoriteKey(panel)] = !favorite;
                        theme::SaveWindowFlag("FUSIONUI_Settings", favoriteKey(panel), !favorite);
                    }
                    ImGui::EndTable();
                }
                ImGui::PopStyleVar();
                if (panel.selected) DrawPages(client, frame, theme::Px(14));
                else if (peek) DrawOtherPages(panel.id, frame, theme::Px(14));
                ImGui::PopID();
            };
            const auto drawPanel = [&](const auto& panel) {
                if (!skinned) return drawModernPanel(panel);
                ImGui::PushID(static_cast<int>(panel.id));
                const auto panelLabel = PanelLabel(panel);
                const bool favorite = isFavorite(panel);
                const bool selected = panel.selected != 0;
                if (selected && peeked.erase(panel.id)) navigationExpanded_ = true;
                const bool pages = selected ? modPages_.value_or(false) : OtherHasPages(panel.id, frame);
                const bool expanded = pages && (selected ? navigationExpanded_ : peeked.contains(panel.id));
                const bool banded = selected && !expanded;
                ImGui::SetNextItemAllowOverlap();
                if (w::NavigationItem("##mod", panelLabel.c_str(), nullptr, banded)) OpenSettings(panel.id);
                const bool rowHovered = ImGui::IsItemHovered();
                const auto mn = ImGui::GetItemRectMin(), mx = ImGui::GetItemRectMax();
                const float h = mx.y - mn.y, cy = (mn.y + mx.y) / 2;
                const ImU32 onRow = banded ? sk::P().inkOnSel : sk::P().text;
                auto* rowList = ImGui::GetWindowDrawList();
                const auto after = ImGui::GetCursorScreenPos();
                if (pages) {
                    ImGui::SetCursorScreenPos(mn);
                    if (ImGui::InvisibleButton("##pages", {sk::S(sk::kNavTextX), h})) {
                        if (selected) navigationExpanded_ = !navigationExpanded_;
                        else togglePeek(panel.id);
                    }
                    w::Tooltip((expanded ? localization::Text("Hide pages") : localization::Text("Show pages")).c_str());
                    sk::Caret(rowList, mn.x + sk::S(sk::kNavCaretX), cy, expanded, onRow, false);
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
                if (selected) DrawPages(client, frame, sk::S(sk::kSubIndent));
                else if (expanded) DrawOtherPages(panel.id, frame, sk::S(sk::kSubIndent));
                ImGui::PopID();
            };
            FUSIONUI_ClientId openId{};
            for (const auto& panel : panels)
                if (panel.selected) openId = panel.id;
            std::vector<FUSIONUI_ClientId> searchHits;
            if (settingsSearch[0])
                for (const auto& hit : SearchSettings(settingsSearch)) searchHits.push_back(hit.id);
            const auto searchFinds = [&](const auto& panel) {
                return settingsSearch[0] && (std::ranges::find(searchHits, panel.id) != searchHits.end() ||
                                                ContainsFolded(PanelLabel(panel), settingsSearch) || ContainsFolded(panel.label ? panel.label : "", settingsSearch));
            };
            // Consumers register into the "Fusion Setup" id, so only its shown name changes.
            const auto categoryLabel = [](std::string_view value) {
                return value == "Fusion Setup" ? localization::Text("Framework") : localization::Text(value);
            };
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
                // As far from the heading's line as the mods are from each other.
                if (!skinned) ImGui::SetCursorPosY(ImGui::GetCursorPosY() + theme::Px(4));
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
            // As far from the window's bottom as from the page. A skinned pane keeps its own gap below that.
            const float strip = helpStrip_ ? settingshelp::StripHeight() + (skinned ? gap : theme::Px(16)) : 0.0F;
            if (skinned) {
                ImGui::PopStyleVar();
                ImGui::EndChild();
                ImGui::SetCursorScreenPos({panes.page.x0 + gap, panes.page.y0 + gap});
                ImGui::BeginChild("##settingsBody", {panes.page.x1 - panes.page.x0 - gap * 2, panes.page.y1 - panes.page.y0 - gap * 2 - strip},
                                  ImGuiChildFlags_NavFlattened);
            } else {
                ImGui::EndChild();
                ImGui::PopStyleColor();
                const auto sidebarMax = ImGui::GetItemRectMax();
                ImGui::GetWindowDrawList()->AddLine({sidebarMax.x, ImGui::GetItemRectMin().y}, sidebarMax, theme::Border);
                ImGui::SameLine(0, 0);
                ImGui::BeginChild("##settingsBody", {0, helpStrip_ ? -strip : 0.0F}, ImGuiChildFlags_NavFlattened);
            }
            settingsnav::BeginBody();
            settingshelp::Begin();
            for (const auto& problem : fusionframework::config::Problems()) {
                ImGui::PushStyleColor(ImGuiCol_Text, theme::Error);
                ImGui::TextWrapped("%s", problem.text.c_str());
                ImGui::PopStyleColor();
                ImGui::Spacing();
            }
            // The panel draws at least once before the host decides it does not filter.
            if (settingsSearch[0] && panelProbed_ && !panelFilters_) {
                DrawSearchResults(panels);
            } else {
                // The page shows its own matches; the other mods' go under it.
                const bool others = panelFilters_ && std::ranges::any_of(searchHits, [&](const auto id) { return id != openId; });
                if (others) ImGui::BeginChild("##openMod", {0, ImGui::GetContentRegionAvail().y * (std::ranges::find(searchHits, openId) != searchHits.end() ? 0.6F : 0.3F)}, ImGuiChildFlags_NavFlattened);
                searchRead = false;
                client.Draw(frame);
                panelFilters_ = searchRead;
                panelProbed_ = true;
                if (others) {
                    ImGui::EndChild();
                    DrawSearchResults(panels, openId);
                }
                // A page that begins and ends its own skin (F4FS) leaves it ended and with its palette. The host's
                // chrome after the page draws in the host's skin again.
                if (skinned) sk::Begin(fo76::theme::MenuInk());
                if (reset_) DrawResetAll();
            }
            const auto help = settingshelp::End();
            const ImVec2 bodyMin = ImGui::GetWindowPos(), bodySize = ImGui::GetWindowSize();
            ImGui::EndChild();
            if (helpStrip_) {
                const float inset = theme::Px(24), x0 = bodyMin.x + inset, y0 = bodyMin.y + bodySize.y;
                settingshelp::DrawStrip(help, {x0, y0}, {bodyMin.x + bodySize.x - inset, y0 + settingshelp::StripHeight()});
            }
            helpStrip_ = helpStrip_ || help.used;
            ReadNextPage(panels, frame);
            if (skinned) {
                const float hintCy = std::floor((panes.hintY0 + panes.hintY1) / 2);
                const char* key = common::ActiveDevice() == FUSIONUI_DEVICE_GAMEPAD ? "B" : "ESC";
                const auto closeLabel = localization::Text("Close");
                w::KeyHint(dl, std::floor(origin.x + (size.x - w::KeyHintWidth(key, closeLabel)) / 2), hintCy, key, closeLabel);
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
