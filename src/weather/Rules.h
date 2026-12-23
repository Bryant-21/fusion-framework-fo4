#pragma once
#include "fusionframework/Weather.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <string>
#include <string_view>
#include <vector>

namespace fusionframework::weather {
// How one kind falls and how it fills the air. Lengths in units (70 to a metre), speeds a second.
struct Look {
    float tint[3];      // how much light it sends back
    float count;        // bits in each of the two boxes around the camera, at full intensity
    float size;         // radius of one
    float alpha;
    float fall;         // speed down
    float windShare;    // how much of the wind carries it
    float leastWind;    // it never blows slower than this
    float flutter;      // sideways swing
    float shutter;      // seconds of travel one bit is drawn over
    float sight;        // distance to 63% closed air, at full intensity
    float hazeHeight;   // the closed air thins out by this height
    bool settles;       // it stays on what faces up
};

inline constexpr std::array<Look, static_cast<std::size_t>(Kind::total)> kLooks{{
    {{0.95F, 0.97F, 1.00F}, 19000, 1.35F, 0.95F, 95, 0.55F, 0, 12, 0.012F, 26000, 1e6F, true},         // snow
    {{0.93F, 0.96F, 1.00F}, 20000, 0.90F, 0.75F, 130, 1.0F, 700, 5, 0.030F, 3200, 9000, true},         // blowing snow
    {{0.62F, 0.48F, 0.34F}, 9000, 0.70F, 0.50F, 12, 1.0F, 520, 9, 0.035F, 4200, 7000},           // dust
    {{0.72F, 0.53F, 0.33F}, 16000, 0.60F, 0.60F, 45, 1.0F, 760, 4, 0.035F, 2300, 6000},          // sand
    {{0.27F, 0.26F, 0.25F}, 9000, 1.45F, 0.90F, 48, 0.45F, 0, 22, 0.010F, 9000, 1e6F},           // ash
    {{0.46F, 0.62F, 0.24F}, 3500, 0.75F, 0.60F, 6, 0.6F, 160, 30, 0.010F, 5200, 8000},           // radiation
    {{0.75F, 0.80F, 0.85F}, 0, 0, 0, 750, 0.4F, 0, 0, 0, 14000, 1e6F},                           // rain
    {{0.42F, 0.57F, 0.28F}, 15000, 0.55F, 0.60F, 1500, 0.5F, 0, 0, 0.022F, 26000, 5000},         // acid
    {{0.38F, 0.33F, 0.28F}, 0, 0, 0, 0, 1.0F, 0, 0, 0, 3000, 6000},                              // tornado
    {{0.72F, 0.78F, 0.84F}, 19000, 0.55F, 0.50F, 1300, 1.0F, 850, 0, 0.022F, 9000, 1e6F},        // hurricane
}};
inline const Look& LookOf(Kind kind) { return kLooks[static_cast<std::size_t>(kind)]; }

// What a storm of one kind is made of, 0 to 1 each, and how many times over its radius the light dies out in it.
struct Build {
    float cloud, veil, wall, thickness;
    float white = 0.55F;  // how much of its cloud is only cloud, whatever falls from it
};
inline constexpr std::array<Build, static_cast<std::size_t>(Kind::total)> kBuilds{{
    {1, 0.8F, 0, 4.5F},         // snow
    {0.9F, 0.8F, 0.5F, 5},      // blowing snow
    {0, 0, 1, 8},               // dust
    {0, 0, 1, 10},              // sand
    {0.5F, 0.4F, 0.6F, 3},      // ash
    {1, 0.35F, 0.45F, 5},       // radiation
    {1, 0.9F, 0, 6},            // rain
    {1, 0.9F, 0, 6, 0.2F},      // acid
    {0, 0, 1, 9},               // tornado
    {1, 0.8F, 0, 26},           // hurricane
}};

struct Settings {
    bool enabled = true;
    float density = 1;
    int volumetrics = 2;  // 0 off, 1 low, 2 medium, 3 high
};
inline constexpr float kLeastDensity = 0.25F, kMostDensity = 2.0F;

inline Settings Sanitize(Settings settings)
{
    settings.density = std::isfinite(settings.density) ? std::clamp(settings.density, kLeastDensity, kMostDensity) : 1.0F;
    settings.volumetrics = std::clamp(settings.volumetrics, 0, 3);
    return settings;
}

inline bool Valid(const Fall& fall)
{
    return fall.kind < Kind::total && std::isfinite(fall.intensity + fall.haze + fall.wind[0] + fall.wind[1]);
}

inline bool Valid(const Storm& storm)
{
    return storm.kind < Kind::total && std::isfinite(storm.x + storm.y) && storm.radius > 0 && storm.base >= storm.ground &&
           storm.top > storm.base && std::isfinite(storm.radius + storm.ground + storm.top + storm.density + storm.wind[0] + storm.wind[1] + storm.flashes);
}

inline bool Valid(const Bolt& bolt)
{
    return std::isfinite(bolt.x + bolt.y) && bolt.top > bolt.ground && std::isfinite(bolt.top - bolt.ground) && bolt.power > 0 && bolt.warning >= 0 &&
           std::isfinite(bolt.power + bolt.warning);
}

// One kind in the air for one caller, on its way in, there, or on its way out.
struct Layer {
    std::string owner;
    Fall fall;
    float shown = 0, target = 0, rate = 0;  // rate: change a second
};

inline void Request(std::vector<Layer>& layers, std::string_view owner, const Fall* fall, float seconds)
{
    const auto head = [&](Layer& layer, float target) {
        // A caller may ask for the same again every frame, and it still has to get there.
        if (seconds <= 0) layer.rate = 1e9F;
        else if (target != layer.target) layer.rate = std::abs(target - layer.shown) / seconds;
        layer.target = target;
    };
    bool found = false;
    for (auto& layer : layers) {
        if (layer.owner != owner) continue;
        const bool same = fall && layer.fall.kind == fall->kind;
        if (same) layer.fall = *fall;
        found |= same;
        head(layer, same ? std::clamp(fall->intensity, 0.0F, 1.0F) : 0.0F);
    }
    if (!fall || found) return;
    layers.push_back({std::string(owner), *fall});
    head(layers.back(), std::clamp(fall->intensity, 0.0F, 1.0F));
}

inline void Step(std::vector<Layer>& layers, float seconds)
{
    for (auto& layer : layers) layer.shown += std::clamp(layer.target - layer.shown, -layer.rate * seconds, layer.rate * seconds);
    std::erase_if(layers, [](const Layer& layer) { return layer.target == 0 && layer.shown <= 0; });
}

struct Rgb {
    float r, g, b;
};
inline Rgb ColorOf(Kind kind, std::uint32_t color)
{
    const auto& tint = LookOf(kind).tint;
    if (!color) return {tint[0], tint[1], tint[2]};
    const auto linear = [&](int shift) { return std::pow(static_cast<float>(color >> shift & 0xFF) / 255, 2.2F); };
    return {linear(0), linear(8), linear(16)};
}

// The same row of numbers from 0 to 1 for the same seed.
struct Rolls {
    std::uint32_t state;
    float operator()()
    {
        state = (state ^ state >> 16) * 0x7FEB352DU;
        state = (state ^ state >> 15) * 0x846CA68BU;
        return static_cast<float>(state >> 8) / 16777216.0F;
    }
};

// Light from a bolt comes in a few strokes close behind each other.
inline float Strokes(float since, Rolls& roll)
{
    float strength = 0;
    for (float stroke = 1; stroke > 0.3F; stroke *= 0.65F) {
        if (since >= 0) strength = std::max(strength, stroke * std::exp(-since / 0.09F));
        since -= 0.05F + 0.12F * roll();
    }
    return strength;
}

struct Flash {
    float x, y, z;  // in the cloud: -1 to 1 across it, 0 to 1 up it
    float strength;
};
// One bolt somewhere in every stretch of 60 / flashes seconds, the same for the same seed.
inline Flash FlashOf(const Storm& storm, double seconds)
{
    if (storm.flashes <= 0) return {};
    const double stretch = 60.0 / storm.flashes, at = seconds / stretch;
    Rolls roll{storm.seed * 0x9E3779B9U ^ static_cast<std::uint32_t>(static_cast<std::int64_t>(at)) * 0x85EBCA6BU};
    Flash flash{roll() * 1.2F - 0.6F, roll() * 1.2F - 0.6F, roll() * 0.6F, 0};
    const float start = roll() * 0.8F * static_cast<float>(stretch);
    flash.strength = Strokes(static_cast<float>((at - std::floor(at)) * stretch) - start, roll);
    return flash;
}

inline constexpr float kBoltSeconds = 1.2F;  // from the strike until its light is gone

struct Stroke {
    float sparks, light;
};
inline Stroke StrokeOf(const Bolt& bolt, float age)
{
    Rolls roll{bolt.seed * 0x9E3779B9U + 1};
    const float light = Strokes(age - bolt.warning, roll) * std::min(bolt.power, 1.0F);
    if (age >= bolt.warning) return {0, light};
    Rolls flicker{bolt.seed ^ static_cast<std::uint32_t>(age * 24) * 0x85EBCA6BU};
    return {age / bolt.warning * flicker(), light};
}

struct Wind {
    float x, y;
};
// The caller's wind, or the weather's: `speed` 0 to 1 blowing toward `angle`, radians from east to north as the game keeps it.
inline Wind WindOf(const Fall& fall, float speed, float angle)
{
    constexpr float kFullWind = 900;
    Wind wind{fall.wind[0], fall.wind[1]};
    if (wind.x == 0 && wind.y == 0) wind = {std::cos(angle) * speed * kFullWind, std::sin(angle) * speed * kFullWind};
    const float length = std::hypot(wind.x, wind.y), least = LookOf(fall.kind).leastWind;
    if (length >= least) return wind;
    if (length < 1) return {std::cos(angle) * least, std::sin(angle) * least};
    return {wind.x * least / length, wind.y * least / length};
}
}
