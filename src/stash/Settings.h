#pragma once

#include <array>

namespace fusionframework::stash::settings {

inline constexpr std::array kLimits{ 100, 400, 800, 1200 };

struct Values
{
    bool enabled{ false };
    bool weightLimit{ true };
    int  limitPounds{ 100 };
};

// FusionFramework.toml [Stash]. Any thread.
Values Load();

// Stash under Fusion Settings > Fusion Setup. kGameDataReady.
void RegisterPage(bool pluginMissing);

} // namespace fusionframework::stash::settings
