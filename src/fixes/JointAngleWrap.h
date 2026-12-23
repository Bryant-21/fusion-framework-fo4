#pragma once

namespace fusionfixes::anglewrap {
    void Install();
    // Logs how many non-finite joint angles the guard has stopped, when that changed since the last call.
    void LogCaught();
}
