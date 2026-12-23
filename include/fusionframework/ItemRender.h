#pragma once
// Item pictures drawn from the item's own loaded model, with its weapon mods: one-colour run-length icons (icons/Raster.h)
// for HUD rows and item lists. Renders are queued and made one at a time on the main thread; a lookup answers pending
// until its render is done, then Revision() moves.
#include "fusionframework/icons/Raster.h"

#include <cstdint>
#include <string>
#include <string_view>

namespace RE { class TESBoundObject; class ExtraDataList; }

namespace fusionframework::itemrender {
    struct Lookup {
        bool known{};    // the item renders: weapons and playable apparel
        bool pending{};  // queued; ask again once Revision() moves
        icons::Icon icon;  // empty when done: no readable model
    };

    // Any thread. The render key of a weapon or playable apparel (the front view; weapons from the diagonal), empty for
    // anything else. `powerArmor` renders the whole suit. `request` queues the render.
    std::string Key(RE::TESBoundObject& item, const RE::ExtraDataList* extra, bool powerArmor, bool request = true);
    // Any thread. A Key's render on `grid` (icons::kListIconSize or kArmorIconSize).
    Lookup Find(std::string_view key, int grid = icons::kListIconSize);
    // Any thread. A weapon seen from its side, as a HUD shows the one in hand; queued when not rendered yet.
    Lookup Side(RE::TESBoundObject& item, const RE::ExtraDataList* extra);
    // Any thread. Moves when a render finishes or Rebuild drops them.
    std::uint64_t Revision();
    // Any thread. Renders are queued or under way.
    bool Rendering();
    // Any thread. Drops every render, so each is drawn again when next asked.
    void Rebuild();
    // Main thread. Works the queue; the framework calls it each game frame, a menu that pauses the game calls it itself.
    void Tick();
}
