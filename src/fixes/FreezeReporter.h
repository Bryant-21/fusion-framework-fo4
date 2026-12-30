#pragma once

namespace fusionfixes::freezereporter {
    // [Fixes] bFreezeReports. A thread of its own looks once a second whether the main loop still runs; no hooks.
    void Install();
}
