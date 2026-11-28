#pragma once
// kNVSE-style clip overrides for graph actors (ClipOverrides.cpp); the bridge API table points at these.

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
}
