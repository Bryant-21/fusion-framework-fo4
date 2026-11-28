#pragma once
// Engine-free rules of fusionframework::perksystem (tests/perk_system_tests.cpp).
#include "fusionframework/PerkSystem.h"

#include <cstddef>
#include <optional>
#include <span>
#include <string_view>

namespace fusionframework::perksystem {
constexpr std::optional<Mode> ParseMode(std::string_view value)
{
    if (value == "own") return Mode::kOwn;
    if (value == "beside") return Mode::kBeside;
    if (value == "fo4") return Mode::kFo4;
    return std::nullopt;
}

constexpr std::string_view ModeName(Mode mode)
{
    return mode == Mode::kOwn ? "own" : mode == Mode::kBeside ? "beside" : "fo4";
}

constexpr Mode EffectiveMode(std::optional<Mode> configured, std::uint8_t supported, Mode fallback)
{
    return configured && (supported & Bit(*configured)) ? *configured : fallback;
}

// The first system the character belongs to, else the first fallback system (belongs is null), else none.
struct Candidate {
    bool fallback;
    bool belongs;
};
constexpr std::optional<std::size_t> PickActive(std::span<const Candidate> systems)
{
    for (std::size_t i = 0; i < systems.size(); ++i)
        if (!systems[i].fallback && systems[i].belongs) return i;
    for (std::size_t i = 0; i < systems.size(); ++i)
        if (systems[i].fallback) return i;
    return std::nullopt;
}
}
