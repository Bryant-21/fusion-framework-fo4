#pragma once
// Who runs a character's progression when converted games bring their own (perk cards, FNV/FO3 skills, Skyrim
// skills). Each such mod registers a system; FusionFramework.dll picks the character's system and its mode
// ([PerkSystem] in FusionFramework.toml, Fusion settings page "Perk Systems") and owns everything shared:
// - kOwn: the system owns Fallout 4's perk chart. The FO4 chart perks and perk points are set aside in the co-save
//   (points earned meanwhile too) and given back when the system stops owning it. ChartOwner() names it, so UIs
//   route LevelUpMenu to its menu.
// - Answers for the player's FO4 HasPerk / DialogueHasPerk conditions and Papyrus Actor.HasPerk: true when the
//   active system's `satisfies` says so (it decides by its mode which perks it answers).
// - Engine-gate perks (Locksmith, Hacker...) the owning system needs really added: SetGrants, kept by the framework.
// Register at kGameDataReady, main thread. Modes are read once there, so a change applies on the next launch.
#include <array>
#include <cstdint>
#include <span>

namespace RE {
class BGSPerk;
}

namespace fusionframework::perksystem {
enum class Mode : std::uint8_t {
    kOwn,     // the system replaces Fallout 4's perk chart
    kBeside,  // the system runs beside Fallout 4's perk chart
    kFo4,     // Fallout 4's progression only; the system keeps its game's checks working from FO4 stats
};
constexpr std::uint8_t Bit(Mode mode) { return static_cast<std::uint8_t>(1u << static_cast<unsigned>(mode)); }

struct System {
    const char* id;    // [PerkSystem] key: "fo76", "legends", "skyrim"
    const char* name;  // settings label
    std::uint8_t modes;  // Bit() of every supported mode
    Mode defaultMode;
    // The current character plays this system's game (main thread). Null: the fallback for a character no other
    // system claims (Tales' perk cards).
    bool (*belongs)();
    // Any thread: the player passes an FO4 HasPerk check on `perk` (asked only for the active system). May be null.
    bool (*satisfies)(const RE::BGSPerk& perk);
};

bool Register(const System& system);
// The configured mode of a registered system (its default when unset or unsupported).
Mode ModeOf(const char* id);
// The character's system, or null (Fallout 4's own progression). Any thread; current after Refresh's frame.
const char* Active();
bool IsActive(const char* id);
// The active system when it runs kOwn, else null.
const char* ChartOwner();
// The engine-gate perks `id` needs on the player now; applied while `id` owns the chart.
void SetGrants(const char* id, std::span<RE::BGSPerk* const> perks);
using Special = std::array<float, 7>;
// For a system that sets its own base S.P.E.C.I.A.L.: the Fallout 4 values, kept in the co-save beside the perks and
// given back with them, also when the system's mod is gone. Null: nothing to give back.
void HoldSpecial(const Special* special);
// Never set aside (a perk another runtime adds and removes itself).
void Keep(RE::BGSPerk* perk);
// The rank a set-aside FO4 perk had (0 when not set aside).
std::uint8_t SetAsideRank(const RE::BGSPerk* perk);
// Re-picks the active system and applies set-aside / restore / grants / perk points on the next frame. Any thread.
void Refresh();
}
