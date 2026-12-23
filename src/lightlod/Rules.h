#pragma once
// Light LOD's rules without the game: which lights count as lamps, how strong each is, when it is on and when the water
// over it hides it. The per-sprite rules are in Core.hlsl, shared with the shader.
#include "Core.hlsl"
#include "fusionframework/LightLOD.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <span>
#include <vector>

namespace fusionframework::lightlod {
// Time constants (seconds) of a lamp's shown amount. Visibility is the slower: it averages the depth taps over a TAA jitter
// cycle, or lamps behind leaves blink. Presence carries the handoff with the game's own lamps as cells come and go.
inline constexpr float kVisibilitySeconds = 0.3F;
inline constexpr float kPresenceSeconds = 0.2F;

// This frame's share of the way to the target.
[[nodiscard]] inline float FollowRate(float seconds, float tau)
{
    return std::isfinite(seconds) && seconds > 0 ? 1 - std::exp(-seconds / tau) : 0;
}

// Hours from switchHour to hour on a 24-hour clock.
[[nodiscard]] inline float HoursAfter(float hour, float switchHour)
{
    const float d = std::fmod(hour - switchHour + 48, 24.0F);
    return std::isfinite(d) ? d : 0;
}

// 0 by day, 1 at night, over an hour after each switch.
[[nodiscard]] inline float NightAmount(float hour, float dayStart, float dayEnd)
{
    if (!(dayEnd > dayStart)) return 0;
    return hour < dayStart || hour > dayEnd ? LL_Sat(HoursAfter(hour, dayEnd)) : 1 - LL_Sat(HoursAfter(hour, dayStart));
}

// A light's fade says how strongly it lights the surfaces around it against its own falloff: converted plugins carry 0.01 to
// 100 where the base game's lamps sit at 1. A far lamp counts it up to kMaxLampFade, and a light that reaches less than
// kLampReach (a candle, a glowing fungus) is a small source, dimmed by its reach squared.
inline constexpr float kMaxLampFade = 2;
inline constexpr float kLampReach = 256;

[[nodiscard]] inline float LampLevel(float fade, float radius)
{
    const float strength = std::isfinite(fade) ? std::clamp(fade, 0.0F, kMaxLampFade) : 1;
    const float reach = std::isfinite(radius) ? LL_Sat(radius / kLampReach) : 1;
    return strength * reach * reach;
}

struct GpuLamp {
    float pos[3]{};  // from its chunk's centre
    float radius = 0;
    float color[3]{};  // linear, its level folded in
    std::uint32_t on = 0;
};
static_assert(sizeof(GpuLamp) == 32);

[[nodiscard]] inline GpuLamp MakeLamp(const float (&pos)[3], float radius, std::uint32_t color, float fade)
{
    const float level = LampLevel(fade, radius) / 255;
    return {{pos[0], pos[1], pos[2]}, radius, {(color & 0xFF) * level, (color >> 8 & 0xFF) * level, (color >> 16 & 0xFF) * level}, 1};
}

// OBJ_LIGH::Flag. A light with specular is a lamp; the ones without are fills and helpers.
inline constexpr std::uint32_t kOffByDefault = 1u << 5, kNonSpecular = 1u << 15, kAmbientOnly = 1u << 20;

[[nodiscard]] constexpr bool IsLamp(std::uint32_t flags)
{
    return !(flags & (kOffByDefault | kNonSpecular | kAmbientOnly));
}

struct WorldInfo {
    std::uint32_t id;
    std::uint32_t lodParent;  // whose LOD it uses, or 0
};

// The world whose LOD shows in `world`, then every world that uses that LOD: Diamond City and Goodneighbor join the
// Commonwealth. Far Harbor's VR worldspace has a parent but does not use its LOD, so it stays out.
[[nodiscard]] inline std::vector<std::uint32_t> RelatedWorlds(std::uint32_t world, std::span<const WorldInfo> worlds)
{
    const auto self = std::ranges::find(worlds, world, &WorldInfo::id);
    std::vector out{self != worlds.end() && self->lodParent ? self->lodParent : world};
    for (const auto& w : worlds)
        if (w.lodParent == out.front() && w.id != out.front()) out.push_back(w.id);
    return out;
}

[[nodiscard]] inline std::int32_t CellGrid(float coordinate)
{
    return static_cast<std::int32_t>(std::floor(coordinate / LL_kCellUnits));
}

// The loaded grid as the sprites read it: its corner cell, its width and one bit per attached cell (LL_GridBit).
struct GridMask {
    std::int32_t minX = 0, minY = 0, dimension = 0, unused = 0;
    std::array<std::uint32_t, 8> bits{};
};
static_assert(LL_kGridMaskSide * LL_kGridMaskSide == 8 * 32);

struct CellCoord {
    std::int32_t x, y;
};

// The handoff with the game's own lamps follows the cells it has attached, not the grid's rectangle: that jumps a cell when
// the player crosses one, while the lamps of the cells entering it appear only as those load.
[[nodiscard]] inline GridMask BuildGridMask(std::int32_t centerX, std::int32_t centerY, std::uint32_t dimension, std::span<const CellCoord> attached)
{
    const auto half = static_cast<std::int32_t>(dimension / 2);
    GridMask mask{centerX - half, centerY - half, static_cast<std::int32_t>(dimension)};
    for (const auto& cell : attached)
        if (const int bit = LL_GridBit(cell.x, cell.y, mask.minX, mask.minY, mask.dimension); bit >= 0 && bit < LL_kGridMaskSide * LL_kGridMaskSide)
            mask.bits[static_cast<std::size_t>(bit) >> 5] |= 1u << (bit & 31);
    return mask;
}

// XCLW at or above this means the world's default water height (TESObjectCELL::GetExteriorWaterHeight).
inline constexpr float kDefaultWater = 2147483600.0F;

struct CellWater {
    bool hasWater = false;
    float height = kDefaultWater;
};

// Far water hides a lamp under it, but it is not in the depth the sprites are tested against.
[[nodiscard]] inline bool UnderWater(float z, const CellWater& cell, float worldDefault)
{
    return cell.hasWater && z < (cell.height >= kDefaultWater ? worldDefault : cell.height);
}

struct WaterBounds {
    float min[3]{}, max[3]{};
};

// A placed water plane, such as Thicket Excavations' flooded quarry.
struct PlacedWater {
    float pos[3]{};
    float heading = 0;  // radians, clockwise seen from above
    float scale = 1;
    WaterBounds bounds;
};

[[nodiscard]] inline std::array<std::array<float, 2>, 4> WaterCorners(const PlacedWater& water)
{
    const float c = std::cos(water.heading), s = std::sin(water.heading);
    std::array<std::array<float, 2>, 4> out{};
    for (int i = 0; i < 4; ++i) {
        const float x = (i & 1 ? water.bounds.max : water.bounds.min)[0] * water.scale;
        const float y = (i & 2 ? water.bounds.max : water.bounds.min)[1] * water.scale;
        out[i] = {water.pos[0] + x * c + y * s, water.pos[1] - x * s + y * c};
    }
    return out;
}

[[nodiscard]] inline bool UnderPlacedWater(const float (&point)[3], const PlacedWater& water)
{
    const float c = std::cos(water.heading), s = std::sin(water.heading);
    const float dx = point[0] - water.pos[0], dy = point[1] - water.pos[1];
    const float x = (dx * c - dy * s) / water.scale, y = (dx * s + dy * c) / water.scale;
    const auto& [min, max] = water.bounds;
    return x >= min[0] && x <= max[0] && y >= min[1] && y <= max[1] && point[2] < water.pos[2] + max[2] * water.scale;
}

// What the game holds of a reference and its enable parent.
struct LiveInput {
    bool startsOff = false;
    bool refLoaded = false;
    bool refDisabled = false;
    bool parentLoaded = false;
    bool parentDisabled = false;
    bool parentOpposite = false;
};

// The plugins' word stands until the game holds the reference or its enable parent (parents are persistent, so always held).
[[nodiscard]] constexpr bool LiveOn(const LiveInput& in)
{
    if (in.refLoaded && in.refDisabled) return false;
    if (in.parentLoaded) return in.parentDisabled == in.parentOpposite;
    return in.refLoaded || !in.startsOff;
}

// Lamps drawn and culled together: up to kChunkLamps neighbours.
inline constexpr std::uint32_t kChunkLamps = 64;

struct Chunk {
    float centre[3]{};
    float radius = 0;
    std::uint32_t first = 0;
    std::uint32_t count = 0;
};

[[nodiscard]] constexpr std::uint64_t Spread(std::uint32_t v)
{
    std::uint64_t x = v;
    x = (x | x << 16) & 0x0000FFFF0000FFFF;
    x = (x | x << 8) & 0x00FF00FF00FF00FF;
    x = (x | x << 4) & 0x0F0F0F0F0F0F0F0F;
    x = (x | x << 2) & 0x3333333333333333;
    return (x | x << 1) & 0x5555555555555555;
}

// Along a Z-order curve, so a run of lamps in the list is a patch of ground.
[[nodiscard]] inline std::uint64_t CurveKey(float x, float y)
{
    const auto grid = [](float v) { return static_cast<std::uint32_t>(static_cast<std::int32_t>(std::clamp(v / 256, -1e9F, 1e9F))) ^ 0x80000000u; };
    return Spread(grid(x)) | Spread(grid(y)) << 1;
}

// Cuts lamps, in the order CurveKey gives, into chunks and makes their positions relative to them.
[[nodiscard]] inline std::vector<Chunk> CutChunks(std::span<GpuLamp> lamps)
{
    std::vector<Chunk> chunks;
    for (std::uint32_t first = 0; first < lamps.size(); first += kChunkLamps) {
        const auto part = lamps.subspan(first, std::min<std::size_t>(kChunkLamps, lamps.size() - first));
        Chunk chunk{.first = first, .count = static_cast<std::uint32_t>(part.size())};
        for (int i = 0; i < 3; ++i) {
            const auto [low, high] = std::ranges::minmax(part, {}, [i](const GpuLamp& l) { return l.pos[i]; });
            chunk.centre[i] = (low.pos[i] + high.pos[i]) / 2;
        }
        for (auto& lamp : part) {
            for (int i = 0; i < 3; ++i) lamp.pos[i] -= chunk.centre[i];
            chunk.radius = std::max(chunk.radius, std::hypot(lamp.pos[0], lamp.pos[1], lamp.pos[2]));
        }
        chunks.push_back(chunk);
    }
    return chunks;
}
}
