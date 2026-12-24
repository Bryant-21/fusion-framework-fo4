#pragma once
// FusionFramework.dll's semantic version; consumer mods version themselves independently.
// A plugin built against these headers requires an installed DLL with the same major version and at least
// this minor.patch (fusionframework/Require.h). Bump the minor for additions only (every new export bumps it, or an
// old DLL crashes at the delay-loaded call). Bump the major for removed or changed exports or shared struct layouts.
// 2.0.0, 3.0.0 and 4.0.0 were neither: plugins built on older headers still load (kFrameworkOlderLines in Require.h).
#define FUSIONFRAMEWORK_VERSION_MAJOR 4
#define FUSIONFRAMEWORK_VERSION_MINOR 0
#define FUSIONFRAMEWORK_VERSION_PATCH 0
