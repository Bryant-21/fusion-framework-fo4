#include "game/HudElementMove.h"
#include "core/HudElements.h"
#include "fusionframework/Config.h"
#include "fusionui/Common.h"
#include "fusionui/FusionUI.h"
#include "fusionui/Tasks.h"
#include "fusionui/fo4/Hud.h"
#include "fusionui/modern/Theme.h"
#include "fusionui/modern/Widgets.h"
#include "game/Host.h"
#include "kit/Localization.h"

#include <imgui.h>
#include <spdlog/spdlog.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <string>

namespace fusionui::game::hudmove {
    namespace {
        namespace hl = core::hudlayout;
        namespace elements = core::hudelements;
        namespace w = modern::w;
        using localization::Format;
        using localization::Text;

        class Mover final : public Client {
        public:
            std::atomic<FUSIONUI_HudElementId> id{};

            void Draw(const FrameContext& frame) override {
                modern::theme::SetAppearanceClient("FUSIONUI_Settings");
                modern::theme::Apply(common::UiScale());
                const auto element = id.load();
                if (!started_) {
                    family_ = elements::CurrentFamily();
                    key_ = elements::MovableKey(element);
                    working_ = fo4::hud::layout::SavedElement(family_, key_);
                    working_.visible = true;
                    started_ = true;
                }
                // Offsets are in stage units: a pixel is 1 / base of one.
                const float base = hl::StageScale(frame.width, frame.height, elements::kStageWidth, elements::kStageHeight);
                const auto pressed = [](ImGuiKey a, ImGuiKey b) { return ImGui::IsKeyPressed(a) || ImGui::IsKeyPressed(b); };
                working_.x += 4.0F * static_cast<float>(int(pressed(ImGuiKey_RightArrow, ImGuiKey_GamepadDpadRight)) -
                                                        int(pressed(ImGuiKey_LeftArrow, ImGuiKey_GamepadDpadLeft)));
                working_.y += 4.0F * static_cast<float>(int(pressed(ImGuiKey_DownArrow, ImGuiKey_GamepadDpadDown)) -
                                                        int(pressed(ImGuiKey_UpArrow, ImGuiKey_GamepadDpadUp)));
                if (std::abs(frame.leftStickX) > 0.2F) working_.x += frame.leftStickX * 400 * frame.deltaSeconds;
                if (std::abs(frame.leftStickY) > 0.2F) working_.y -= frame.leftStickY * 400 * frame.deltaSeconds;
                const float wheel = ImGui::GetIO().MouseWheel;
                const int grow = int(pressed(ImGuiKey_Equal, ImGuiKey_KeypadAdd) || pressed(ImGuiKey_PageUp, ImGuiKey_GamepadR1) || wheel > 0) -
                                 int(pressed(ImGuiKey_Minus, ImGuiKey_KeypadSubtract) || pressed(ImGuiKey_PageDown, ImGuiKey_GamepadL1) || wheel < 0);
                working_.scale = std::clamp(working_.scale + 0.05F * static_cast<float>(grow), hl::kMinScale, hl::kMaxScale);

                constexpr auto kFlags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoNav;
                ImGui::SetNextWindowPos({0, 0});
                ImGui::SetNextWindowSize({frame.width, frame.height});
                ImGui::Begin("##hudElementMove", nullptr, kFlags | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoBackground |
                                                              ImGuiWindowFlags_NoBringToFrontOnFocus);
                const auto box = elements::Preview(element, family_, working_, 1);
                if (!box.Empty()) {
                    ImGui::SetCursorScreenPos({box.x0, box.y0});
                    ImGui::InvisibleButton("##drag", {std::max(1.0F, box.x1 - box.x0), std::max(1.0F, box.y1 - box.y0)});
                    if (ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 0)) {
                        const auto delta = ImGui::GetIO().MouseDelta;
                        working_.x += delta.x / base;
                        working_.y += delta.y / base;
                    }
                    if (ImGui::IsItemHovered() || ImGui::IsItemActive()) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);
                    ImGui::GetWindowDrawList()->AddRect({box.x0 - 4, box.y0 - 4}, {box.x1 + 4, box.y1 + 4}, modern::theme::Accent, 0, 0, 2);
                }
                ImGui::End();

                ImGui::SetNextWindowPos({frame.width / 2, frame.height - 24 * common::UiScale()}, ImGuiCond_Always, {0.5F, 1});
                ImGui::Begin("##hudElementMoveControls", nullptr, kFlags | ImGuiWindowFlags_AlwaysAutoResize);
                ImGui::TextUnformatted(Text("Drag it, or move it with the arrow keys, D-pad or left stick.").c_str());
                ImGui::TextUnformatted(Text("Resize it with the mouse wheel, + and -, or LB and RB.").c_str());
                ImGui::TextUnformatted(Format("Size: {}%", static_cast<int>(std::lround(working_.scale * 100))).c_str());
                ImGui::TextUnformatted(Text("Enter / A: Save    Esc / B: Cancel").c_str());
                const bool save = w::Primary(Text("Save position").c_str()) || ImGui::IsKeyPressed(ImGuiKey_Enter, false) ||
                                  ImGui::IsKeyPressed(ImGuiKey_GamepadFaceDown, false);
                ImGui::SameLine();
                if (w::Button(Text("Reset").c_str())) working_ = {};
                ImGui::SameLine();
                const bool cancel = w::Button(Text("Cancel").c_str()) || ImGui::IsKeyPressed(ImGuiKey_Escape, false) ||
                                    ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight, false);
                ImGui::End();

                if (save && !cancel) Save();
                if (save || cancel) Finish();
            }

            void OnFocusChanged(bool focused) override {
                Host::Get().SetCoveredHidden(focused);
                if (!focused) started_ = false;
            }

        private:
            void Save() {
                auto saved = fo4::hud::layout::SavedElements(family_);
                saved[key_] = working_;
                if (!hl::Update(fo4::hud::layout::File(), [&](hl::cfg::Document& document) { hl::WriteExt(document, family_, saved); })) {
                    spdlog::error("HUD element '{}': could not save {}", key_, fusionframework::config::Utf8(fo4::hud::layout::File()));
                    return;
                }
                fo4::hud::layout::SetSavedElements(family_, saved);
            }
            void Finish() {
                started_ = false;
                QueueGameTask([this] { fusionui::Close(*this); });
            }

            bool started_{};
            hl::Family family_{};
            std::string key_;
            hl::Transform working_;
        };

        Mover mover;
        std::atomic<bool> registered{};
    }

    bool Open(FUSIONUI_HudElementId id) {
        if (fusionui::IsOpen(mover)) return false;
        mover.id = id;
        QueueGameTask([] {
            if (!registered.exchange(true)) fusionui::Register(mover, {.name = "FUSIONUI_HudElementMove", .modal = true});
            if (!fusionui::OpenOver(mover)) spdlog::info("HUD element move screen not opened: another window holds the screen");
        });
        return true;
    }
}
