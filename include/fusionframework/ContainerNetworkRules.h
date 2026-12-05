#pragma once

#include <cmath>
#include <cstdint>
#include <span>
#include <vector>

namespace fusionframework::networks {

struct Deposit {
    double       unitWeight{};
    std::int64_t count{};
};

// Units of each deposit, taken in order, that fit without carrying `weight` past `limit`.
// Weightless items always fit, even in a network already over a lowered limit.
inline std::vector<std::int64_t> FitDeposits(double weight, double limit, std::span<const Deposit> deposits)
{
    // Item weights are floats; without slack, 4000 items of 0.1 lb do not fit in 400.
    constexpr double kSlack = 1e-3;

    std::vector<std::int64_t> fit;
    fit.reserve(deposits.size());
    for (const auto& [unitWeight, count] : deposits) {
        if (unitWeight <= 0.0) {
            fit.push_back(count);
            continue;
        }
        const double room  = limit + kSlack - weight;
        const double most  = room > 0.0 ? std::floor(room / unitWeight) : 0.0;
        const auto   units = most < static_cast<double>(count) ? static_cast<std::int64_t>(most) : count;
        weight += static_cast<double>(units) * unitWeight;
        fit.push_back(units);
    }
    return fit;
}

}  // namespace fusionframework::networks
