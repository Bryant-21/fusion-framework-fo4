#pragma once
#include "fusionui/HudElements.h"

namespace fusionui::game::hudmove {
    // FUSIONUI_HudElementsApi::move: a screen where the player drags one element and saves or cancels. Any thread.
    bool Open(FUSIONUI_HudElementId id);
}
