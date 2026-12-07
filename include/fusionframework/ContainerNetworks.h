#pragma once
// Linked containers: every member of a network shows one shared inventory, kept in a persistent home reference
// (docs/container-networks.md). Nothing is hooked or ticked until a mod adds the first network.
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace RE {
class BGSKeyword;
class TESForm;
class TESObjectCONT;
class TESObjectREFR;
}

namespace fusionframework::networks {

struct Network {
    // Unique, used in logs; must outlive the session.
    const char* name{};
    // Persistent REFR whose inventory IS the shared inventory; its contents are what the save holds.
    std::uint32_t home{};
    // Null accepts everything. A refused deposit goes back to the player.
    bool (*accepts)(const RE::TESForm* base){};
    // HUD text for a refused deposit, and for one over the weight limit; null shows none. Called at display time,
    // so the caller translates and a language switch applies at once.
    std::string (*rejectMessage)(){};
    std::string (*fullMessage)(){};
    // Membership. keywords and built: only containers the player built (many storage models are also world
    // containers). anywhere: every reference, placed or built. workshops: as anywhere, and stays registered while
    // unloaded so workshop production still reaches the network.
    std::vector<const RE::BGSKeyword*> keywords;
    std::vector<const RE::TESObjectCONT*> built, anywhere, workshops;
    // Pounds, read per deposit; null or <= 0 means no limit. Deposits over it go back to the player.
    double (*weightLimit)(){};
    // Every crafting bench reads this network's home as a component source, after the player's own.
    bool workbenchSource{};
};

// kGameDataReady, main thread. The first call installs the sinks. Nullopt (and an error in the log) for a network
// without a name or home, or when the sinks are unavailable.
std::optional<std::uint32_t> Add(Network network);

// The network's home; null until a save is loaded.
RE::TESObjectREFR* Home(std::uint32_t network);

// The network `ref` is the home or a member of.
std::optional<std::uint32_t> NetworkOf(const RE::TESObjectREFR* ref);

// Registers `ref` with its network and brings it up to date on the next task. For persistent containers a mod
// creates at runtime.
void Sync(std::uint32_t network, RE::TESObjectREFR* ref);

// True while the network has a weight limit and has reached it.
bool Full(std::uint32_t network);

}  // namespace fusionframework::networks
