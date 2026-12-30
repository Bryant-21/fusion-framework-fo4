#pragma once
#include <algorithm>
#include <cstdint>

namespace fusionfixes::survivalfood {
enum class Game { Skyrim, Starfield, Oblivion };
enum class Kind { Food, Soup, Drink, Coffee, Alcohol };

// Hardcore:HC_ManagerScript counts one number for hunger and thirst alike: the item's price. Cram is 25 there and
// Purified Water 20, but these games ask 2 for a bread and over 1000 for a dinner, so the price only ranks the meals.
constexpr int ValueOf(Game game, Kind kind, int price)
{
    switch (kind) {
    case Kind::Drink: return 20;
    case Kind::Coffee:
    case Kind::Alcohol: return 10;
    default: return game == Game::Starfield ? std::clamp(price / 5, 7, 50) : std::clamp(10 + 2 * std::min(price, 100), 10, 50);
    }
}
}
