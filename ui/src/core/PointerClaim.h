#pragma once
#include <cstdint>
#include <span>

namespace fusionui::core {
    // A clickable an overlay drew under the cursor this frame, in display pixels.
    struct PointerClaim {
        std::uint32_t client{};
        float x0{}, y0{}, x1{}, y1{};
    };

    // The overlay a left press at (x, y) belongs to, 0 for the game. Overlays render in order, so the last claim is on top.
    constexpr std::uint32_t ClaimAt(std::span<const PointerClaim> claims, float x, float y) {
        for (auto it = claims.rbegin(); it != claims.rend(); ++it)
            if (x >= it->x0 && x < it->x1 && y >= it->y0 && y < it->y1) return it->client;
        return 0;
    }
}
