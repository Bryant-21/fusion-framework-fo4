#pragma once
#include "fusionui/Abi.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace fusionui::core::hud {
    struct MenuState {
        bool uiReady = false;
        bool hudMenuOpen = false;
        bool loading = false;
        bool mainMenu = false;
        bool gameLoaded = false;
        bool menusHidden = false;  // the console's tm (UI::menuSystemVisible off)
        int blockingMenus = 0;
    };

    // HUD overlays draw on top of every vanilla menu, so they show only when the game's own HUD would.
    bool ShouldDraw(const MenuState& state);

    struct LoadState {
        bool loadingMenu = false;
        bool faderMenu = false;
        bool saveLoading = false;  // kPreLoadGame to kPostLoadGame: covers the frames before LoadingMenu opens
        // FaderMenu is kAlwaysOpen and ignores the close-all-menus hide, so it can stay open at the title after the
        // title's fade-in; the title has no world for an overlay to stray over, so FaderMenu does not gate there.
        bool mainMenu = false;
    };
    // Whether an overlay with these FUSIONUI_FLAG_* flags draws now. Overlays draw above LoadingMenu and FaderMenu's
    // black, so during a load or fade only FUSIONUI_FLAG_DRAWS_DURING_LOAD clients (the load screen itself) draw.
    bool OverlayDraws(const LoadState& load, std::uint32_t clientFlags);

    // Whether a client (modal or overlay) with these flags shows while the pause menu (`pauseMenu`) or the title menu
    // (`load.mainMenu`) is open. FO4 opens the pause menu over anything when the window loses focus, with no key press
    // the host could hold back, so a client that hides there must also give up input (Host). Settings pages always
    // show; a load screen shows while its load runs, which starts with the title menu still open.
    bool ShowsOverMenus(bool pauseMenu, const LoadState& load, std::uint32_t clientFlags);

    // The in-game pause menu is PauseMenu (MainMenu is the title screen). Console is absent on purpose. FO4 keeps its
    // HUD under the console, and hiding ours there released the stock clips' leases. FUSIONUI_CursorMenu is up while
    // any FusionUI modal is. FUSIONUI_PauseCursorMenu is up instead while the modal pauses the game (the full-screen
    // map). FusionTools' console is a modal over the (hidden) vanilla Console, so it does not hide the HUD while the
    // Console is open. Nor does another mod's screen (`otherModScreen`): it can be the console itself, replaced by a mod.
    inline constexpr std::string_view kHidesHud[] = {
        "PipboyMenu", "ContainerMenu", "BarterMenu", "ExamineMenu", "WorkshopMenu", "DialogueMenu",
        "VATSMenu", "LooksMenu", "BookMenu", "TerminalMenu", "CookingMenu", "LevelUpMenu", "PauseMenu",
        "SPECIALMenu", "FavoritesMenu", "FUSIONUI_CursorMenu", "FUSIONUI_PauseCursorMenu",
    };
    template <class IsOpen>
    int BlockingMenus(IsOpen isOpen, bool otherModScreen) {
        const bool console = isOpen(std::string_view{"Console"});
        int count = otherModScreen && !console ? 1 : 0;
        for (const auto name : kHidesHud) count += isOpen(name) && !(console && name.starts_with("FUSIONUI_")) ? 1 : 0;
        return count;
    }

    // NiCamera::WorldPtToScreenPt3 output (0..1, y up, z > 0 in front) -> pixels, or nullopt when the
    // point is behind the camera, not finite, or more than `margin` (fraction of the screen) outside it.
    // The engine itself never rejects off-viewport points.
    std::optional<std::array<float, 2>> NormalizedToScreen(float nx, float ny, float nz, float width, float height,
                                                           float margin = 0.0F);

    // 0..1, empty for a zero or negative maximum.
    float MeterFill(float current, float maximum);

    struct Toast {
        std::string text;
        std::string icon;  // fusionui icon key, may be empty
        float duration = 3.0F;
        float age = 0.0F;
    };

    // Banners shown a few at a time: only the oldest `maxVisible` age; later ones wait their turn. Each
    // fades in and out over `fade` seconds.
    class ToastQueue {
    public:
        explicit ToastQueue(std::size_t maxVisible = 3, float fade = 0.35F);
        void Push(std::string text, std::string icon = {}, float duration = 3.0F);
        void Update(float deltaSeconds);
        void Clear();
        [[nodiscard]] bool Empty() const;

        struct Shown {
            const Toast* toast;
            float alpha;
            std::size_t slot;  // 0 = oldest visible
        };
        [[nodiscard]] std::vector<Shown> Visible() const;

    private:
        std::deque<Toast> toasts_;
        std::size_t maxVisible_;
        float fade_;
    };
}
