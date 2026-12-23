#include "core/HudElements.h"
#include "fusionui/Common.h"
#include "fusionui/FusionUI.h"
#include "fusionui/GameStyle.h"
#include "fusionui/fo4/Hud.h"

#include <imgui_internal.h>
#include <spdlog/spdlog.h>

#include <algorithm>
#include <atomic>
#include <cstring>
#include <exception>
#include <mutex>
#include <optional>

namespace fusionui::core::hudelements {
    namespace {
        struct Entry {
            FUSIONUI_HudElementId id{};
            std::string key, label;
            std::uint32_t flags{};
            FUSIONUI_HudBox box{};
            std::vector<FUSIONUI_HudBox> styleBoxes;
            void* user{};
            void (*preview)(void*, FUSIONUI_HudElementId){};
            bool previewFailed{};

            bool Movable() const { return (flags & FUSIONUI_HUD_ELEMENT_SHOW_HIDE_ONLY) == 0; }
            const FUSIONUI_HudBox& BoxFor(hl::Family family) const {
                const auto index = static_cast<std::size_t>(family);
                return index < styleBoxes.size() ? styleBoxes[index] : box;
            }
        };

        struct Registry {
            std::mutex mutex;
            std::vector<Entry> entries;
            FUSIONUI_HudElementId next = 1;
        };
        Registry& Elements() {
            static Registry registry;
            return registry;
        }

        std::optional<Entry> Find(FUSIONUI_HudElementId id) {
            auto& registry = Elements();
            std::scoped_lock lock(registry.mutex);
            const auto found = std::ranges::find(registry.entries, id, &Entry::id);
            return found == registry.entries.end() ? std::nullopt : std::optional(*found);
        }

        Engine installed;

        std::string LabelOf(const std::string& label) {
            return label.starts_with('$') && installed.translate ? installed.translate(label) : label;
        }

        struct Look {
            hl::Family family{};
            std::uint32_t color{};
        };
        std::atomic<std::optional<Look>>& FusionHudLook() {
            static std::atomic<std::optional<Look>> look;
            return look;
        }
        Look CurrentLook() {
            if (const auto look = FusionHudLook().load()) return *look;
            return {fo4::hud::layout::ChosenFamily(), common::HudColor()};
        }

        // The element whose sample is being drawn: place() answers it from the editor instead of the saved layout.
        struct Sample {
            FUSIONUI_HudElementId id{};
            hl::Family family{};
            hl::Transform transform;
            float alpha = 1;
            hl::Rect box;
        };
        thread_local Sample* sample{};

        FUSIONUI_HudElementId Refuse(std::string_view id, std::string_view why) {
            spdlog::warn("HUD element '{}' refused: {}", id, why);
            return 0;
        }

        FUSIONUI_HudElementId Add(const FUSIONUI_HudElementDesc& desc) {
            constexpr auto kMinSize = offsetof(FUSIONUI_HudElementDesc, box) + sizeof(desc.box);
            const auto has = [&](std::size_t end) { return desc.size >= end; };
            if (!has(kMinSize)) return Refuse("?", "its size is not set");
            Entry entry;
            entry.key = desc.id ? desc.id : "";
            if (!hl::ValidExtKey(entry.key)) return Refuse(entry.key, "an id is <Mod>.<element>, each 1-48 of A-Z a-z 0-9 _ -");
            entry.label = desc.label && desc.label[0] ? desc.label : entry.key.substr(entry.key.find('.') + 1);
            entry.flags = desc.flags;
            entry.box = desc.box;
            if (entry.Movable() && !ValidBox(entry.box)) return Refuse(entry.key, "its box has no size or an unknown anchor");
            if (has(offsetof(FUSIONUI_HudElementDesc, styleBoxCount) + sizeof(desc.styleBoxCount)) && desc.styleBoxes)
                for (std::uint32_t i = 0; i < std::min<std::uint32_t>(desc.styleBoxCount, FUSIONUI_HUD_STYLE_COUNT); ++i)
                    entry.styleBoxes.push_back(ValidBox(desc.styleBoxes[i]) ? desc.styleBoxes[i] : entry.box);
            if (has(offsetof(FUSIONUI_HudElementDesc, user) + sizeof(desc.user))) entry.user = desc.user;
            if (has(offsetof(FUSIONUI_HudElementDesc, preview) + sizeof(desc.preview))) entry.preview = desc.preview;

            auto& registry = Elements();
            std::scoped_lock lock(registry.mutex);
            if (std::ranges::contains(registry.entries, entry.key, &Entry::key)) return Refuse(entry.key, "an element with this id is already there");
            entry.id = registry.next++;
            registry.entries.push_back(std::move(entry));
            return registry.entries.back().id;
        }

        std::uint32_t Place(FUSIONUI_HudElementId id, float width, float height, FUSIONUI_HudPlacement* out) {
            // Later fields go at the end: a caller's struct is filled as far as its headers had them.
            constexpr auto kMinSize = offsetof(FUSIONUI_HudPlacement, style) + sizeof(out->style);
            if (!ImGui::GetCurrentContext() || !out || out->size < kMinSize) return 0;
            const auto entry = Find(id);
            if (!entry) return 0;
            const bool sampling = sample && sample->id == id;
            auto [family, color] = CurrentLook();
            hl::Transform transform;
            float alpha = 1;
            if (sampling) {
                family = sample->family;
                transform = sample->transform;
                alpha = sample->alpha;
            } else {
                if (fo4::hud::layout::Editing()) return 0;
                if (!(entry->flags & FUSIONUI_HUD_ELEMENT_ALWAYS) && installed.hudVisible && !installed.hudVisible()) return 0;
                transform = fo4::hud::layout::SavedElement(family, entry->key);
                if (!transform.visible) return 0;
                DrawsHud();
            }
            const auto& display = ImGui::GetIO().DisplaySize;
            Placed placed{.scale = hl::StageScale(display.x, display.y, kStageWidth, kStageHeight)};
            if (entry->Movable()) {
                const auto& box = entry->BoxFor(family);
                const auto own = [](float given, float registered) { return std::isfinite(given) && given > 0 ? given : registered; };
                placed = PlaceBox(box, own(width, box.width), own(height, box.height), transform, display.x, display.y);
            }
            if (sampling) sample->box = placed.box;
            const FUSIONUI_HudPlacement at{.size = out->size, .x = placed.box.x0, .y = placed.box.y0, .width = placed.box.x1 - placed.box.x0,
                                           .height = placed.box.y1 - placed.box.y0, .scale = placed.scale, .alpha = alpha,
                                           .color = (color & ~IM_COL32_A_MASK) | static_cast<ImU32>(255.0F * alpha + 0.5F) << IM_COL32_A_SHIFT,
                                           .style = static_cast<std::uint32_t>(family)};
            std::memcpy(out, &at, std::min<std::size_t>(out->size, sizeof(at)));
            return 1;
        }
    }

    const FUSIONUI_HudElementsApi* Api() {
        static constexpr FUSIONUI_HudElementsApi api{
            .size = sizeof(FUSIONUI_HudElementsApi),
            .add = [](const FUSIONUI_HudElementDesc* desc) -> FUSIONUI_HudElementId {
                try {
                    return desc ? Add(*desc) : 0;
                } catch (...) {
                    return 0;
                }
            },
            .remove = [](FUSIONUI_HudElementId id) {
                auto& registry = Elements();
                std::scoped_lock lock(registry.mutex);
                std::erase_if(registry.entries, [id](const Entry& entry) { return entry.id == id; });
            },
            .place = [](FUSIONUI_HudElementId id, float width, float height, FUSIONUI_HudPlacement* out) -> std::uint32_t {
                try {
                    return Place(id, width, height, out);
                } catch (...) {
                    return 0;
                }
            },
            .move = [](FUSIONUI_HudElementId id) -> std::uint32_t {
                try {
                    return installed.move && !MovableKey(id).empty() && installed.move(id) ? 1 : 0;
                } catch (...) {
                    return 0;
                }
            },
        };
        return &api;
    }

    void Install(const Engine& engine) { installed = engine; }

    void SetLook(hl::Family family, std::uint32_t color) { FusionHudLook() = Look{family, color}; }

    hl::Family CurrentFamily() { return CurrentLook().family; }

    std::string MovableKey(FUSIONUI_HudElementId id) {
        const auto entry = Find(id);
        return entry && entry->Movable() ? entry->key : std::string{};
    }

    std::vector<Element> List() {
        std::vector<Element> list;
        {
            auto& registry = Elements();
            std::scoped_lock lock(registry.mutex);
            for (const auto& entry : registry.entries) list.push_back({entry.id, entry.key, entry.label, entry.Movable()});
        }
        for (auto& element : list) element.label = LabelOf(element.label);
        return list;
    }

    hl::Rect DefaultBox(FUSIONUI_HudElementId id, hl::Family family) {
        const auto entry = Find(id);
        if (!entry || !entry->Movable()) return {};
        const auto& box = entry->BoxFor(family);
        return HangOn(AnchorPoint(box), box, box.width, box.height, 1);
    }

    hl::Rect Preview(FUSIONUI_HudElementId id, hl::Family family, const hl::Transform& transform, float alpha) {
        const auto entry = Find(id);
        if (!entry || !entry->Movable()) return {};
        Sample drawing{.id = id, .family = family, .transform = transform, .alpha = alpha};
        if (entry->preview && !entry->previewFailed) {
            ImGuiErrorRecoveryState stack;
            ImGui::ErrorRecoveryStoreState(&stack);
            sample = &drawing;
            bool failed = true;
            try {
                entry->preview(entry->user, id);
                failed = false;
            } catch (const std::exception& e) {
                spdlog::error("HUD element '{}': its preview threw, the layout editor shows a box instead: {}", entry->key, e.what());
            } catch (...) {
                spdlog::error("HUD element '{}': its preview threw, the layout editor shows a box instead", entry->key);
            }
            sample = nullptr;
            ImGui::ErrorRecoveryTryToRecoverState(&stack);
            if (failed) {
                auto& registry = Elements();
                std::scoped_lock lock(registry.mutex);
                for (auto& live : registry.entries)
                    if (live.id == id) live.previewFailed = true;
            } else if (!drawing.box.Empty()) {
                return drawing.box;
            }
        }
        sample = &drawing;
        FUSIONUI_HudPlacement at{.size = sizeof(at)};
        Place(id, 0, 0, &at);
        sample = nullptr;
        auto* list = ImGui::GetWindowDrawList();
        const ImVec2 min{at.x, at.y}, max{at.x + at.width, at.y + at.height};
        list->AddRectFilled(min, max, IM_COL32(0, 0, 0, static_cast<int>(90 * alpha)));
        list->AddRect(min, max, at.color);
        const auto label = LabelOf(entry->label);
        list->PushClipRect(min, max, true);
        list->AddText(nullptr, 18 * at.scale, {min.x + 6 * at.scale, min.y + 4 * at.scale}, at.color, label.c_str());
        list->PopClipRect();
        return drawing.box;
    }
}
