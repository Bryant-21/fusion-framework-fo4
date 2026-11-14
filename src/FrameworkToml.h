#pragma once
#include "fusionframework/Config.h"

namespace fusionframework {
// FusionFramework.toml: one Store for every reader and writer inside the DLL, so their writes serialise.
config::Store& FrameworkToml();

namespace fixespage {
// The Fusion Settings pages for [Fixes] and [AlternateStart]. The UI host calls it once it starts, so a framework-only install stays dormant.
void Register();
}
}
