#pragma once
// The Custom color scheme: FusionUI.toml [Style] sColorScheme "custom", its colors in [CustomColors].
#include <imgui.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace fusionui::uicolors {
    inline constexpr std::string_view kSchemeName = "custom", kSection = "CustomColors";

    enum class Role : std::uint8_t { Main, Highlight, Background, Health, Ap, Rads, Enemy, Friendly, Warning };
    inline constexpr std::size_t kRoles = 9;
    inline constexpr std::array<std::string_view, kRoles> kKeys{"sMain", "sHighlight", "sBackground", "sHealth", "sAP",
                                                               "sRads", "sEnemy", "sFriendly", "sWarning"};
    // A panel at this opacity keeps its style's own.
    inline constexpr float kPlainOpacity = 0.9F;

    // By Role; 0 is Automatic. Opaque, but for Background, whose alpha is its opacity.
    using Scheme = std::array<ImU32, kRoles>;

    // "auto" and "" are Automatic; RRGGBB, or RRGGBBAA for Background. nullopt for anything else.
    std::optional<ImU32> ParseColor(Role role, std::string_view text);
    std::string FormatColor(Role role, ImU32 color);

    // The color picked for `role`; 0 for Automatic and under any other color scheme. Any thread.
    ImU32 Picked(Role role);
    // While one lives, this thread draws as if every color were Automatic: a Pip-Boy screen, which the game tints itself.
    class AllAutomatic {
    public:
        explicit AllAutomatic(bool on = true);
        ~AllAutomatic();
        AllAutomatic(const AllAutomatic&) = delete;
        AllAutomatic& operator=(const AllAutomatic&) = delete;

    private:
        bool before_;
    };
    // `automatic`, or the picked color at its alpha.
    inline ImU32 Color(Role role, ImU32 automatic) {
        const ImU32 picked = Picked(role);
        return picked ? (picked & ~IM_COL32_A_MASK) | (automatic & IM_COL32_A_MASK) : automatic;
    }
    // Highlight, where a style highlights in `ink`: only over the interface's own ink, so a Pip-Boy screen or a warning keeps its color.
    ImU32 HighlightInk(ImU32 ink);
    // Text on a solid highlight: `automatic`, or white where the picked highlight is too dark for it.
    ImU32 OnHighlight(ImU32 automatic);

    // The contrast between two colors, 1 to 21 (WCAG).
    float Contrast(ImU32 a, ImU32 b);

    // Changes with what Picked returns.
    std::uint32_t Revision();
    Scheme Saved();
    // Shown until the next Save, without writing it.
    void Preview(const Scheme& scheme);
    void Save(const Scheme& scheme);
    // Re-reads the settings at most once a second; the host calls it before each window draws.
    void Refresh();

    // The settings rows: the nine colors, the saved schemes and their buttons. Draw on a settings page while Custom is chosen.
    void Editor();
}
