#pragma once
// Fusion HUD's appearance menu, offered to other B21 mods through fusionframework::api (Api.h): B21_Teams opens it on a
// follower. Fusion HUD publishes it at kGameDataReady; callers find it later and do without it when it is missing.
// Append fields only, and read them through FUSIONFRAMEWORK_API_HAS.
#include <cstdint>

namespace RE {
class Actor;
}

struct FusionHUDLooks_Api
{
    std::uint32_t size;
    // True for a living actor other than the player whose race the face editor supports (human, ghoul).
    bool (*canEdit)(RE::Actor*);
    // Main thread. Opens the appearance menu on the actor; false when canEdit is false or the menu is already open.
    // The edit stays on the actor's NPC record and the save keeps it.
    bool (*edit)(RE::Actor*);
};

inline constexpr const char* kFusionHUDLooksApi = "FusionHUD_Looks";
