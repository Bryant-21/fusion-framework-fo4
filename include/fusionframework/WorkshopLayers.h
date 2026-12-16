#pragma once
// Named layers of a settlement's built objects. Each settlement has the default layer (id 0, every object no other layer
// holds) and up to 15 more. What the player builds or moves joins the active layer. Layers and their members are kept
// in FusionFramework's co-save; a hidden layer is hidden only while workshop mode is open and shows again when it
// closes or the game saves.
#include <cstdint>

namespace fusionframework::workshop::layers {
inline constexpr std::uint32_t kDefault = 0;
inline constexpr std::uint32_t kMaxLayers = 15;
inline constexpr std::uint32_t kMaxName = 32;  // bytes of UTF-8

struct Info {
    std::uint32_t id{};
    char name[kMaxName + 1]{};  // empty for the default layer: the caller names it
    std::uint32_t members{};
    bool hidden{};
    bool active{};
};

// Main thread, in workshop mode, about the open settlement. Nothing is tracked until the first call, so call List(nullptr, 0)
// at kGameDataReady.
// Writes up to `capacity` layers, the default first, and returns how many there are.
std::uint32_t List(Info* out, std::uint32_t capacity);
// The new layer's id (it becomes active), or 0 when there are 15 already or no settlement is open.
std::uint32_t Create(const char* name);
bool Rename(std::uint32_t layer, const char* name);
bool Activate(std::uint32_t layer);
std::uint32_t Active();
bool SetHidden(std::uint32_t layer, bool hidden);
// The layer's objects that are loaded, up to `capacity`; returns how many there are.
std::uint32_t Members(std::uint32_t layer, std::uint32_t* refs, std::uint32_t capacity);
}
