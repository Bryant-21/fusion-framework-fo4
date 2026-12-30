#pragma once

namespace fusionfixes {
    struct Settings;
}

namespace fusionfixes::jobthreads {
    // [Fixes] bJobThreadPriority. At plugin load, before the game starts the thread.
    void InstallPriority();
    // [Fixes] bIdleQuests.
    void Install();
    // Both act at once.
    void Apply(const Settings& a_settings);
    // Once a frame, on the thread that calls Apply.
    void Frame();
}
