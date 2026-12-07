#pragma once
#include <imgui.h>
#include <imgui_internal.h>

// Brackets draws that need a texture sampler of their own (a bind callback, then a render-state reset). Draws that
// follow each other in one command buffer share one bind and one reset, because a reset rebinds the whole pipeline.
namespace fusionui::kit {
    inline void BeginSampler(ImDrawList* list, ImDrawCallback bind) {
        auto& commands = list->CmdBuffer;
        // The font atlas has one mip, so text and shapes drawn since the last run look the same with either sampler.
        const auto plain = ImGui::GetIO().Fonts->TexRef;
        for (int i = commands.Size - 1; i >= 0; --i) {
            const auto& command = commands[i];
            if (command.UserCallback) {
                // Only EndSampler's resets carry their bind callback.
                if (command.UserCallback == ImDrawCallback_ResetRenderState &&
                    command.UserCallbackData == reinterpret_cast<void*>(bind)) {
                    commands.erase(commands.Data + i);
                    return;
                }
                break;
            }
            if (command.ElemCount != 0 && command.TexRef != plain) break;
        }
        list->AddCallback(bind, nullptr);
    }

    inline void EndSampler(ImDrawList* list, ImDrawCallback bind) {
        list->AddCallback(ImDrawCallback_ResetRenderState, reinterpret_cast<void*>(bind));
    }
}
