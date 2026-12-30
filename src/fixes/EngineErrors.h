#pragma once

namespace fusionfixes {
    struct Settings;
}

namespace fusionfixes::engineerrors {
    // [Fixes] bSeeThroughShine. At plugin load, before anything is drawn.
    void InstallShine(bool a_on);
    // [Fixes] bLayerOrder and bLineResets.
    void Install();
    // All three act at once.
    void Apply(const Settings& a_settings);
}
