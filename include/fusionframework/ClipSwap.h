#pragma once
// Clip twins: in one character graph (a BShkbAnimationGraph, one of BSAnimationGraphManager::graph), every clip whose
// animation file has a twin "<stem><suffix>.hkx" in the same folder (loose or BA2) plays the twin instead, with the
// twin's own length and annotations. Other graphs of the same behavior keep the original. B21_DualWield plays "_l" clips
// on its left-hand graphs and "_r" clips on the actor's own while it holds two weapons.
#include <cstddef>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace fusionframework::clipswap {
// Game thread, kGameDataReady or later, the graph alive. From each clip's next activation (never mid-clip) the graph
// plays its twins. The subgraphs it has now are looked up at once, and ones it loads later on their first clip. A twin
// is skipped, and logged once, when its original has an annotation named in `required` (its event name: "SoundPlay"
// for "SoundPlay.X") and the twin lacks it. An empty suffix ends the swap; call that before the graph goes. False when
// the service is off (unsupported runtime).
bool Set(const void* graph, std::string_view suffix, std::span<const std::string> required = {});
// The graph's twins ready to play: the original clips' stems, lower case.
std::vector<std::string> Twins(const void* graph);

// A clip the graph has activated since Set and still plays.
struct Clip {
    const void* generator{};  // hkbClipGenerator
    std::string stem;         // the original's, lower case
    bool twin{};
    float localTime{};
    float duration{};
};
// Any thread, while the graph is alive (inside its manager's update, or while its owner holds it).
std::vector<Clip> Playing(const void* graph);
// Puts a playing clip at `seconds` into it (a pair locks one hand's clip to the other's). Same contract as Playing.
void SetLocalTime(const void* generator, float seconds);
}
