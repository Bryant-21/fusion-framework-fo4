#pragma once
// kNVSE-style clip overrides for graph actors (ClipOverrides.cpp); the bridge API table points at these.

#include <string>
#include <vector>

namespace bridge::clips
{
    // kGameDataReady: reads Data/F4SE/Plugins/FusionFramework/AnimationBridge/kNVSE/*.json of loaded plugins.
    void LoadTables();
    bool SetOverride(void* actor, void* weapon, int firstPerson, const char* path, bool enable);
    bool Play(void* actor, const char* path, int firstPerson);
    int GetTextKeys(const char* path, float* times, const char** values, int capacity);
    bool SetTextKeys(const char* path, const float* times, const char* const* values, int count);
    void* CreateIdle(const char* path, int firstPerson);
    int CopyOverrides(void* from, void* to);
    int GetSources(const char** sources, int capacity);

    // Shared with the clip twins (ClipSwap.cpp). The GetBindingForClipGenerator detour, once; false when it is off.
    bool InstallDetour();
    // hkReferencedObject reference counting; Release never deletes (only for references something else still holds).
    void AddRef(void* object);
    void Release(void* object);
    // The detour's original: the subgraph's own binding for the clip, add-ref'd.
    void* OriginalBinding(void* self, void* context, void* clipGenerator);
    // A data file's bytes (loose or BA2, `path` relative to Data); empty when it is missing. Any thread.
    std::vector<char> ReadFile(const std::string& path);
    // Game thread: an .hkx's first hkaAnimationBinding (kept for the session), or null.
    void* LoadBinding(const std::string& clip, const std::vector<char>& bytes);
    // Wraps a clip's animation binding as GetBindingForDynamicClipImpl does: the game constructor, then
    // BShkbUtils::ConvertAnimationAnnotations turns the clip's annotations into triggers with `eventIds`' ids
    // ("SoundPlay.X" = event SoundPlay with payload X). A root-graph clip takes the project's ids (pProjectDBData + 0xA8), and
    // a subgraph clip takes its subgraph's (SharedBehaviorGraphData + 0x30). Kept for the session (constructor refcount 1).
    void* Wrap(void* binding, void* eventIds, const std::string& clip, const char* project);
}

namespace bridge::clipswap
{
    // The detour's clip-twin stage: the twin's binding (add-ref'd) when the graph plays twins and this clip has one.
    void* Binding(void* self, void* context, void* clipGenerator);
}
