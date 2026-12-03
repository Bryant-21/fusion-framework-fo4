#pragma once
// FusionFramework.dll's semantic version; consumer mods version themselves independently.
// A plugin built against these headers requires an installed DLL with the same major version and at least
// this minor.patch (fusionframework/Require.h). Minor = additions only (every new export bumps it, or an old DLL
// crashes at the delay-loaded call); major = removed/changed exports or shared struct layouts.
#define FUSIONFRAMEWORK_VERSION_MAJOR 1
#define FUSIONFRAMEWORK_VERSION_MINOR 2
#define FUSIONFRAMEWORK_VERSION_PATCH 0
