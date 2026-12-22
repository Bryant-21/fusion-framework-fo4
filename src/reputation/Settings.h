#pragma once

namespace fusionframework::reputation::settings {

struct Values
{
    bool karma{ true };
    bool reputation{ true };
    bool hostility{};
    float scale{ 1.0F };
};

// FusionFramework.toml [Reputation]. Cached; the page refreshes it on each change. Any thread.
const Values& Get();

// Karma and Reputation under Fusion settings. Called when the module wakes, so a dormant one shows no page.
void RegisterPage();

} // namespace fusionframework::reputation::settings
