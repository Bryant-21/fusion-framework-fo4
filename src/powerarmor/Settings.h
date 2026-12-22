#pragma once

namespace fusionframework::powerarmor::settings {

inline constexpr int kMinTracked{ 1 };
inline constexpr int kMaxTracked{ 20 };

struct Values
{
    bool enabled{ false };
    bool recall{ false };
    int  maxTracked{ 5 };
    bool operator==(const Values&) const = default;
};

// FusionFramework.toml [PowerArmor]. Any thread.
Values Load();

// Power Armor under Fusion Settings > Fusion Setup. kGameDataReady.
void RegisterPage(bool pluginMissing);

} // namespace fusionframework::powerarmor::settings
