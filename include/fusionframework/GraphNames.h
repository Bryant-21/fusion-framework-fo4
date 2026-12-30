#pragma once
// Fallout 4 gives a behaviour graph's events, variables and character properties their ids by name from the main graph of
// the actor's project alone; a name that graph lacks is dead. These add the missing names in memory, so no mod has to
// replace the project's main graph file. Converted games list theirs in a catalog instead (docs/graph-names.md).
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace RE {
class Actor;
}

namespace fusionframework::graphnames {
// All three at kGameDataReady: a project takes its names when its first actor loads.

// `project`: the project's folder below Meshes ("actors\\character", "actors\\character\\_1stperson").
void AddEvents(std::string_view project, const std::vector<std::string>& events);

// A graph below a main graph that lists the event `beside` lists `event` too: a clip's event is raised only when the graph
// that plays the clip lists it.
void AddEventBeside(std::string_view beside, std::string_view event);

// Every graph with a variable whose name starts with `marker` gets a value of its own for each variable the main graph
// lacks, set to its default whenever the graph activates. For names other graphs share: added to the main graph, the graphs
// would drive each other.
void AddOwnVariables(std::string_view marker);

// The raw word of such a variable on every graph of `actor`; false while none has it. Game thread.
bool SetWord(RE::Actor& actor, std::string_view name, std::uint32_t word);
bool GetWord(RE::Actor& actor, std::string_view name, std::uint32_t& word);
}
