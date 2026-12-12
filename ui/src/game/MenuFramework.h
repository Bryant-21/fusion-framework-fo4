#pragma once

// Mods made for F4SE Menu Framework find it by its DLL name. When it is not installed, that name leads to this DLL, which
// has the same functions and shows the pages in Fusion Settings.
namespace fusionui::game::MenuFramework {
    void Install();  // at plugin load
    bool RealInstalled();
    void Start();  // game thread, game data ready
}
