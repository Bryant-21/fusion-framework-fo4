#pragma once

namespace fusionfixes::brokenfiles {
    // Plugin load: the first models and materials load long before kGameDataReady.
    void Install();
    // kGameDataReady: names the weathers whose thunder the fix keeps silent.
    void LogSilentThunder();
}
