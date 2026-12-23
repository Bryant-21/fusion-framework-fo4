#pragma once
// The shared stash Fusion Framework offers other B21 mods through fusionframework::api (Api.h); the name is B21_Stash's, where it began. Callers find it at kGameDataReady or later and do without it when
// it is missing. Append fields only, and read them through FUSIONFRAMEWORK_API_HAS.
#include <cstdint>

namespace RE {
class TESObjectREFR;
}

struct B21Stash_Api
{
    std::uint32_t size;
    // The stash network's home, whose inventory is the shared stash; null until a save is loaded.
    RE::TESObjectREFR* (*stashHome)();
    // True for the home and every container that mirrors the stash.
    bool (*isStashMember)(RE::TESObjectREFR*);
    // Registers each reference with its network (stash, scrapbox, ammo box) and reconciles it on the next task;
    // any may be null. For persistent containers another mod creates, such as Tales' C.A.M.P. workshops.
    void (*syncCamp)(RE::TESObjectREFR* stash, RE::TESObjectREFR* scrap, RE::TESObjectREFR* ammo);
    // True while the stash weight limit is on and the stash has reached it.
    bool (*stashFull)();
};

inline constexpr const char* kB21StashApi = "B21_Stash";
