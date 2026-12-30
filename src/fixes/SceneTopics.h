#pragma once

namespace fusionfixes::scenetopics {
void Install();

// False when the scene says a topic of another quest and none of that topic's lines passes for this speaker and listener.
bool HasLineToSay(const RE::BGSScene* scene, RE::TESObjectREFR* speaker, RE::TESObjectREFR* listener);
}
