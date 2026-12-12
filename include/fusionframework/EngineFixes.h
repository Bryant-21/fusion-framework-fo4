#pragma once
// Engine fixes that are off by default and a mod can turn on for the player's game.
#include <string_view>

namespace fusionframework::enginefixes {
// `mod` (its name as players know it) piles up loose objects, which makes the 1.11 physics freeze likely
// (docs/fixes/contact-search.md): the fix installs whatever `[Fixes] bContactSearch` says, and the Engine Fixes page names
// the mod. Call from F4SEPlugin_Load, after require::Check; later calls come too late to install it.
void RequireContactSearch(std::string_view mod);
}
