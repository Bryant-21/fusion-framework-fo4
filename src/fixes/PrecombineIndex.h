#pragma once

// Loads `<plugin> - Exterior.cdx` into a second precombine index, one per plugin, that FO4's queries
// for that plugin's exterior CELLs are routed to. The engine's own index keeps every plugin's rows in
// one three-level tree that large exterior sets overflow (docs/re/CDX_SHADOW_INDEX.md). With
// `overflowIndexEnabled`, any other plugin's `<plugin>.cdx` that would overflow it gets one the same way.
namespace fusionfixes::precombineindex {
    // Before the engine registers any CDX: F4SE plugin load time.
    void Install(bool overflowIndexEnabled);
}
