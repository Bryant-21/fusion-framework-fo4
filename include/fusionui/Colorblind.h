#pragma once
// FusionUI.toml [Style] sColorblind: role colours every colour vision tells apart (Masataka Okabe and Kei Ito's Color
// Universal Design, Paul Tol's qualitative schemes). A palette replaces the colours that carry a meaning (enemies,
// friends, quests, map locations); the HUD colour ink and the colour schemes stay as they are.
#include <imgui.h>

#include <array>
#include <cstdint>
#include <string>
#include <string_view>

namespace fusionui::colorblind {
    struct Palette {
        std::string_view id, label;
        ImU32 location, quest, friendly, hostile;
    };

    inline constexpr std::array kPalettes{
        Palette{"okabe-ito", "Okabe-Ito", IM_COL32(86, 180, 233, 255), IM_COL32(240, 228, 66, 255), IM_COL32(0, 158, 115, 255),
                IM_COL32(213, 94, 0, 255)},
        Palette{"tol-bright", "Tol Bright", IM_COL32(68, 119, 170, 255), IM_COL32(204, 187, 68, 255), IM_COL32(102, 204, 238, 255),
                IM_COL32(238, 102, 119, 255)},
        Palette{"tol-muted", "Tol Muted", IM_COL32(68, 170, 153, 255), IM_COL32(221, 204, 119, 255), IM_COL32(136, 204, 238, 255),
                IM_COL32(204, 102, 119, 255)},
    };

    // The palette named `id`, nullptr for "off" and anything unknown.
    constexpr const Palette* Find(std::string_view id) {
        for (const auto& palette : kPalettes)
            if (palette.id == id) return &palette;
        return nullptr;
    }

    enum class Role : std::uint8_t { Location, Quest, Friendly, Hostile };

    // `color` drawn as `role`: the palette's colour at `color`'s alpha, `color` itself without a palette.
    constexpr ImU32 Recolor(const Palette* palette, Role role, ImU32 color) {
        if (!palette) return color;
        const ImU32 rgb = role == Role::Location ? palette->location : role == Role::Quest ? palette->quest
                        : role == Role::Friendly ? palette->friendly : palette->hostile;
        return (rgb & ~IM_COL32_A_MASK) | (color & IM_COL32_A_MASK);
    }

    // FusionUI.toml [Style] sColorblind as saved: "" while it never was. Re-read at most once a second; any thread.
    // Not in gamestyle::Choice, whose layout released plugins share.
    std::string Saved();
    void Save(std::string_view id);
    const Palette* Current();
    inline ImU32 Recolor(Role role, ImU32 color) { return Recolor(Current(), role, color); }
}
