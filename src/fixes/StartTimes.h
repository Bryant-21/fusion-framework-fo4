#pragma once

namespace fusionfixes::starttimes {
    // Test feature: the log says how long the parts of the start take and how often the game asks an object for its type.
    void Install();
    void LogStart();
    void BeforeLoad();
    void AfterLoad();
}
