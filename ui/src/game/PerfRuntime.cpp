#include <F4SE/F4SE.h>
#include <RE/Fallout.h>

#include "game/PerfRuntime.h"
#include "perf/PerfHost.h"

namespace fusionui::game::PerfRuntime {
    void Start() { perf::Host::Get().Start(); }
}
